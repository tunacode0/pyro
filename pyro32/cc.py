"""Freestanding C subset -> LLVM text IR -> native Pyro-32 hex."""
import argparse
from pathlib import Path
import re
import subprocess
from isa import Program
from toolchain import clang, source_prefix
import wide
from opt import Buffer, LEVELS
from word_memory import emit_memory
from layout import Layout, split, align, fpbits

HERE = Path(__file__).resolve().parent

SP, LR = 6, 7
BINARY = dict(add='ADD', sub='SUB', mul='MUL', udiv='DIV', sdiv='SDIV',
              urem='REM', srem='SREM', shl='SHL', lshr='SHR', ashr='SAR',
              **{'and':'AND', 'or':'OR', 'xor':'XOR'})

def args(text):
    parsed = []
    for part in split(text):
        if part == '...':
            break
        m = re.fullmatch(r'(i1|i8|i16|i32|i64|float|double|ptr) (?:(?:noundef|signext|zeroext|dead_on_unwind|noalias|writable|readonly|nonnull|sret\([^)]+\)|byval\([^)]+\)|align \d+) )*'
                         r'([%@][\w.]+|-?\d+(?:\.\d+e[+-]\d+)?|0x[0-9A-F]+|null|true|false|getelementptr .+|inttoptr .+|ptrtoint \(ptr .+ to i32\))', part)
        if not m:
            raise ValueError(f'unsupported argument: {part}')
        parsed.append((m[2], m[1] in ('i64','double')))
    return parsed


def locations(params, fixed):
    """Fixed words use R1..R5 then the stack. Variadic words live on stack."""
    reg, offset, places = 1, 0, []
    for i, (val, pair) in enumerate(params):
        if i < fixed and reg + pair <= 5:
            places.append((val, pair, reg, None))
            reg += 1 + pair
        else:
            reg = 6
            offset = align(offset, 8 if pair else 4)
            places.append((val, pair, None, offset))
            offset += 8 if pair else 4
    return places, offset


class Function:
    """Keep SSA temporaries in stack slots so calls can clobber R1..R5."""
    def __init__(self, p, name, params, lines, layout, byval=()):
        out = p
        if getattr(out, 'opt', 0):
            p = Buffer()
        self.layout = layout
        self.p, self.name = p, name
        self.emit = p.emit
        self.slots, self.objects = {}, {}
        size = 4  # saved LR
        for key in [name for name, _ in params] + [s.split()[0] for s in lines if s.startswith('%')]:
            self.slots[key] = size
            size += 8  # room for a register pair
        for line in lines:
            if ' = alloca ' in line:
                m = re.fullmatch(r'(%\d+) = alloca (.+), align (\d+)', line)
                if not m or int(m[3]) > 16:
                    raise ValueError(line)
                size = (size + 15) & -16
                self.objects[m[1]] = size
                size += layout.lookup(m[2]).size
        copies = []
        for param, kind, alignment in byval:
            n = layout.lookup(kind).size
            if alignment > 16:
                raise ValueError(f'{name}: unsupported byval alignment {alignment}')
            size = align(size, alignment)
            copies.append((param, size, n))
            size += n
        # LLVM phi values are parallel copies on incoming control-flow edges.
        self.edges = {}
        target = None
        for line in lines:
            if line.endswith(':'):
                target = line[:-1]
            elif ' = phi ' in line:
                dest, spec = line.split(' = phi ')
                kind, values = spec.split(' ', 1)
                if kind not in ('ptr','i1','i8','i16','i32','i64','float','double'):
                    raise ValueError('unsupported phi: '+kind)
                for item in split(values):
                    m = re.fullmatch(r'\[ (.+), %(\d+) \]', item)
                    if not m:
                        raise ValueError(item)
                    self.edges.setdefault((m[2],target), []).append((dest,m[1],kind in ('i64','double')))
        scratch = align(size, 8)
        size = scratch + max(map(len, self.edges.values()), default=0)*8
        self.frame = align(size, 16)
        p.label(name)
        self.emit('ADDI', SP, SP, imm=-self.frame)
        self.emit('STORE', LR, SP)
        incoming, self.va_offset = locations(params, len(params))
        for param, pair, reg, offset in incoming:
            for word in range(1 + pair):
                if reg is None:
                    self.emit('LOAD', LR, SP, imm=self.frame+offset+4*word)
                self.emit('STORE', LR if reg is None else reg+word, SP,
                          imm=self.slots[param]+4*word)
        for param, offset, size in copies:
            self.emit('ADDI', 1, SP, imm=offset)
            self.get(param, 2)
            p.const(3, size)
            p.jump('CALL', 'memcpy')
            self.emit('STORE', 1, SP, imm=self.slots[param])
        self.current = str(len(params))  # implicit unnamed entry block
        for line in lines:
            if ' = phi ' in line or (p is not out and ' = alloca ' in line):
                continue
            if line.endswith(':'):
                self.current = line[:-1]
            dest, _, expr = line.rpartition(' = ')
            pair = self.lower(dest, expr)
            if dest:
                self.emit('STORE', 1, SP, imm=self.slots[dest])
                if pair:
                    self.emit('STORE', 2, SP, imm=self.slots[dest]+4)

        for (pred, target), copies in self.edges.items():
            p.label(f'{name}:{pred}>{target}')
            for i, (_, val, pair) in enumerate(copies):
                self.get(val, pair=pair)
                for w in range(1+pair):
                    self.emit('STORE', 1+w, SP, imm=scratch+i*8+w*4)
            for i, (dest, _, pair) in enumerate(copies):
                for w in range(1+pair):
                    self.emit('LOAD', 1, SP, imm=scratch+i*8+w*4)
                    self.emit('STORE', 1, SP, imm=self.slots[dest]+w*4)
            p.jump('JMP', f'{name}:{target}')

        if p is not out:
            p.finish(out, self, lines, scratch)

    def edge(self, target):
        if (self.current, target) in self.edges:
            return f'{self.name}:{self.current}>{target}'
        return f'{self.name}:{target}'

    def get(self, val, reg=1, pair=False):
        if re.fullmatch(r'-?\d+\.\d+(?:e[+-]\d+)?|0x[0-9A-F]+', val):
            val = str(int.from_bytes(fpbits(val, 8 if pair else 4), 'little'))
        if m := re.fullmatch(r'ptrtoint \(ptr (.+) to i32\)', val):
            val = m[1]
        if val in ('true', 'false'):
            val = '1' if val == 'true' else '0'
        if m := re.fullmatch(r'inttoptr \(i32 (-?\d+) to ptr\)', val):
            val = m[1]
        if val.startswith('getelementptr '):
            base, off, terms = self.layout.indexed(val[val.index('(')+1:-1])
            if terms or not base.startswith('@'):
                raise ValueError(val)
            self.p.address(reg, base[1:], off)
            return
        if isinstance(self.p, Buffer) and val in self.objects:
            self.emit('ADDI', reg, SP, imm=self.objects[val])
            return
        if val.startswith('@'):
            self.p.address(reg, val[1:])
            return
        if pair:
            if val.startswith('%'):
                self.emit('LOAD', reg+1, SP, imm=self.slots[val]+4)
            else:
                self.p.const(reg+1, (int(val) >> 32) & 0xffffffff)
                val = str(int(val) & 0xffffffff)
        if val.startswith('%'):
            self.emit('LOAD', reg, SP, imm=self.slots[val])
        else:
            self.p.const(reg, 0 if val == 'null' else int(val))

    def normalize(self, reg, typ, signed=False):
        if typ in ('i1', 'i8', 'i16'):
            self.p.const(5, 32-int(typ[1:]))
            self.emit('SHL', reg, reg, 5)
            self.emit('SAR' if signed else 'SHR', reg, reg, 5)

    def compare(self, pred):
        if pred in ('eq', 'ne'):
            self.emit('XOR', 1, 1, 2)
            self.emit('SLTU', 1, 0, 1)
        else:
            a, b = (2, 1) if pred[1:] in ('gt','le') else (1, 2)
            self.emit('SLT' if pred[0] == 's' else 'SLTU', 1, a, b)
        if pred == 'eq' or pred.endswith(('ge','le')):
            self.p.const(2, 1)
            self.emit('XOR', 1, 1, 2)

    def call(self, target, params, fixed):
        if target == '@llvm.ptrmask.p0.i32':
            self.get(params[0][0])
            self.get(params[1][0], 2)
            self.emit('AND', 1, 1, 2)
            return
        # Older Clang releases omit the pointer overload suffix.
        if target in ('@llvm.va_end', '@llvm.va_end.p0'):
            return
        if target in ('@llvm.va_start', '@llvm.va_start.p0'):
            self.get(params[0][0])
            self.emit('ADDI', 2, SP, imm=self.frame+self.va_offset)
            self.emit('STORE', 2, 1)
            return
        if target.startswith(('@llvm.memcpy.', '@llvm.memmove.', '@llvm.memset.')):
            if params[-1][0] != 'false':
                raise ValueError('volatile memory intrinsic')
            target = '@' + target.split('.')[1]
            params = params[:-1]
        if target.startswith('@llvm.'):
            raise ValueError('unsupported intrinsic: '+target)
        places, size = locations(params, fixed)
        size = align(size, 16)
        # Stage stack arguments first while the current frame is addressable.
        for val, pair, reg, offset in places:
            if reg is None:
                self.get(val, 1, pair)
                self.emit('STORE', 1, SP, imm=offset-size)
                if pair:
                    self.emit('STORE', 2, SP, imm=offset-size+4)
        for val, pair, reg, offset in places:
            if reg is not None:
                self.get(val, reg, pair)
        if target.startswith('%'):
            self.get(target, LR)
        if size:
            self.emit('ADDI', SP, SP, imm=-size)
        if target.startswith('%'):
            self.emit('CALLR', a=LR)
        else:
            self.p.jump('CALL', target[1:])
        if size:
            self.emit('ADDI', SP, SP, imm=size)

    def lower(self, dest, s):
        emit, get = self.emit, self.get
        def block(n):
            return self.name + ':' + n
        if s.endswith(':'):
            self.p.label(block(s[:-1]))
        elif dest in self.objects:
            emit('ADDI', 1, SP, imm=self.objects[dest])
        elif m := re.fullmatch(r'store (?:volatile )?(i8|i16|i32|i64|float|double|ptr) (.+?), ptr ((?:getelementptr .+|inttoptr .+|[%@][\w.]+)), align \d+', s):
            if m[1] in ('i64','double'):
                get(m[2], pair=True)
                get(m[3], 3)
                emit('STORE', 1, 3)
                emit('STORE', 2, 3, imm=4)
                return
            get(m[2])
            get(m[3], 2)
            emit({'i8':'SB','i16':'SH'}.get(m[1],'STORE'), 1, 2)
        elif m := re.fullmatch(r'load (?:volatile )?(i8|i16|i32|i64|float|double|ptr), ptr (getelementptr .+|inttoptr .+|[%@][\w.]+), align \d+', s):
            get(m[2])
            if m[1] in ('i64','double'):
                emit('LOAD', 2, 1, imm=4)
                emit('LOAD', 1, 1)
                return True
            emit({'i8':'LBU','i16':'LHU'}.get(m[1],'LOAD'), 1, 1)
        elif m := re.fullmatch(r'getelementptr (?:(?:inbounds|nuw) )*(.+)', s):
            base, off, terms = self.layout.indexed(m[1])
            get(base)
            if off:
                self.p.const(2, off)
                emit('ADD', 1, 1, 2)
            for index, stride in terms:
                get(index, 2)
                self.p.const(3, stride)
                emit('MUL', 2, 2, 3)
                emit('ADD', 1, 1, 2)
        elif m := re.fullmatch(r'(sitofp i32|uitofp i32|fptosi (?:float|double)|fptoui (?:float|double)|fpext float|fptrunc double) (\S+) to (\w+)', s):
            helpers = {('sitofp i32','float'): '__floatsisf',
                       ('sitofp i32','double'): '__floatsidf',
                       ('uitofp i32','float'): '__floatunsisf',
                       ('uitofp i32','double'): '__floatunsidf',
                       ('fptosi float','i32'): '__fixsfsi',
                       ('fptosi double','i32'): '__fixdfsi',
                       ('fptoui float','i32'): '__fixunssfsi',
                       ('fptoui double','i32'): '__fixunsdfsi',
                       ('fpext float','double'): '__extendsfdf2',
                       ('fptrunc double','float'): '__truncdfsf2'}
            helper = helpers.get((m[1],m[3]))
            if not helper:
                raise ValueError(f'{self.name}: unsupported conversion: {s}')
            get(m[2], pair=m[1].endswith('double'))
            self.p.jump('CALL', helper)
            return m[3] == 'double'
        elif m := re.fullmatch(r'(fadd|fmul|fdiv|fsub|fneg) (float|double) (\S+?)(?:, (\S+))?', s):
            pair = m[2] == 'double'
            get(m[3], pair=pair)
            if m[1] == 'fneg':
                self.p.const(3, 0x80000000)
                emit('XOR', 1+pair, 1+pair, 3)
            else:
                if m[4] is None:
                    raise ValueError(s)
                get(m[4], 2+pair, pair)
                self.p.jump('CALL', '__'+m[1][1:]+('df3' if pair else 'sf3'))
            return pair
        elif m := re.fullmatch(r'fcmp (\w+) (float|double) (\S+), (\S+)', s):
            masks = dict(false=0, oeq=2, ogt=4, oge=6, olt=1, ole=3, one=5, ord=7,
                         ueq=10, ugt=12, uge=14, ult=9, ule=11, une=13, uno=8, true=15)
            if m[1] not in masks:
                raise ValueError(s)
            pair = m[2] == 'double'
            get(m[3], pair=pair)
            get(m[4], 2+pair, pair)
            self.p.jump('CALL', '__pyro_fcmp64' if pair else '__pyro_fcmp32')
            self.p.const(2, masks[m[1]])
            emit('AND', 1, 1, 2)
            emit('SLTU', 1, 0, 1)
        elif m := re.fullmatch(r'(sext|zext) (i1|i8|i16|i32) (\S+) to (i16|i32|i64)|trunc (i16|i32|i64) (\S+) to (i8|i16|i32)', s):
            val = m[3] or m[6]
            get(val, pair=m[5] == 'i64')
            bits = int((m[2] or m[7])[1:])
            if bits < 32:
                self.p.const(2, 32-bits)
                emit('SHL', 1, 1, 2)
                emit('SAR' if m[1] == 'sext' else 'SHR', 1, 1, 2)
            if m[4] == 'i64':
                if m[1] == 'sext':
                    self.p.const(2, 31)
                    emit('SAR', 2, 1, 2)
                else:
                    emit('LI', 2)
                return True
        elif m := re.fullmatch(r'select i1 (%\d+), (i32|i64|ptr|float|double) (\S+), \2 (\S+)', s):
            pair = m[2] in ('i64','double')
            get(m[1], 3)
            get(m[3], pair=pair)
            done = block(dest + '.selected')
            self.p.jump('BNE', done, 3)
            get(m[4], pair=pair)
            self.p.label(done)
            return pair
        elif m := re.fullmatch(r'icmp (eq|ne|[su](?:lt|le|gt|ge)) (ptr|i1|i8|i16|i32|i64) (\S+), (.+)', s):
            pair = m[2] == 'i64'
            get(m[3], 1, pair)
            get(m[4], 2 + pair, pair)
            if pair:
                wide.compare(self.p, m[1])
            else:
                for reg in (1, 2):
                    self.normalize(reg, m[2], m[1].startswith('s'))
                self.compare(m[1])
        elif s.split()[0] in BINARY and (m := re.fullmatch(r'(\w+) (?:(?:nsw|nuw|exact) )*(i1|i8|i16|i32|i64) (\S+), (.+)', s)):
            pair = m[2] == 'i64'
            get(m[3], 1, pair)
            get(m[4], 2 + pair, pair)
            if pair:
                wide.binary(self.p, BINARY[m[1]])
                return True
            for reg in (1, 2):
                self.normalize(reg, m[2], m[1] in ('ashr','sdiv','srem'))
            emit(BINARY[m[1]], 1, 1, 2)
            self.normalize(1, m[2])
        elif s.startswith('switch '):
            header, *cases = s.splitlines()
            m = re.fullmatch(r'switch (i8|i16|i32) (\S+), label %(\d+) \[', header)
            if not m or cases.pop() != ']':
                raise ValueError(header)
            get(m[2])
            self.normalize(1, m[1])
            for case in cases:
                c = re.fullmatch(m[1]+r' (-?\d+), label %(\d+)', case)
                if not c:
                    raise ValueError(case)
                get(c[1], 2)
                self.normalize(2, m[1])
                self.p.jump('BEQ', self.edge(c[2]), 1, 2)
            self.p.jump('JMP', self.edge(m[3]))
        elif m := re.fullmatch(r'br i1 (%\d+), label %(\d+), label %(\d+)', s):
            get(m[1])
            self.p.jump('BNE', self.edge(m[2]), 1)
            self.p.jump('JMP', self.edge(m[3]))
        elif m := re.fullmatch(r'br label %(\d+)', s):
            self.p.jump('JMP', self.edge(m[1]))
        elif m := re.fullmatch(r'(?:ptrtoint ptr|inttoptr i32) (\S+) to (?:ptr|i32)', s):
            get(m[1])
        elif m := re.fullmatch(r'call (?:signext |zeroext )?(void|i1|i8|i16|i32|i64|float|double|ptr) '
                               r'(?:\(([^)]*)\) )?([@%][\w.]+)\((.*)\)(?: #\d+)?', s):
            params = args(m[4])
            fixed = m[2].count(',') if m[2] and '...' in m[2] else len(params)
            self.call(m[3], params, fixed)
            return m[1] in ('i64','double')
        elif m := re.fullmatch(r'ret (?:void|(?:i1|i8|i16|i32|i64|float|double|ptr) (.+))', s):
            if m[1]:
                get(m[1], pair=s.startswith(('ret i64 ', 'ret double ')))
            emit('LOAD', LR, SP)
            emit('ADDI', SP, SP, imm=self.frame)
            emit('JR', a=LR)
        else:
            raise ValueError(f'{self.name}: unsupported IR: {s}')


MAP = {name: int(value,16) for name,value in re.findall(
    r'#define PYRO_(\w+)\s+(0x[0-9a-f]+)u', (HERE/'include/pyro_platform.h').read_text())}


def compile_c(sources, includes=(), full=False, *, words=('memcpy','memset'), defines=(), opt=0, assemble=None):
    p = Program()
    p.opt = opt
    p.leaves = {}
    p.const(SP, MAP['STACK_TOP'] if full else 65536)
    p.jump('CALL', 'main')
    p.emit('HALT', 1)
    for source in sources:
        if Path(source).suffix in ('.s', '.S'):
            if assemble is None:
                raise ValueError(f'{source}: use the SDK to link assembly units')
            assemble(p, source, includes, defines)
        else:
            compile_units(p, [source], includes, defines)
    if p.unresolved() & {'qsort', 'bsearch'}:
        compile_units(p, [HERE/'search.c'], [])
    if 'getenv' in p.unresolved():
        compile_units(p, [HERE/'env.c'], [])
        if 'pyro_environment' in p.unresolved():
            compile_units(p, [HERE/'empty_env.c'], [])
    if p.unresolved() & {'abort','__pyro_assert_fail'}:
        compile_units(p, [HERE/'abort.c'], [])
    if 'fscanf' in p.unresolved():
        compile_units(p, [HERE/'scan.c'], [])
    if p.unresolved() & {'printf','fprintf','vfprintf','snprintf','vsnprintf'}:
        compile_units(p, [HERE/'format.c'], [])
    if p.unresolved() & {'sscanf','atof'}:
        compile_units(p, [HERE/'parse.c'], [])
    if p.unresolved() & {'feof','fileno','stdin','isatty','fflush','fclose','fopen','fseek','ftell','fread','fwrite',
                         'stdout','stderr','putchar','puts','remove','rename','mkdir','system'}:
        compile_units(p, [HERE/'io.c'], [])
    if 'exit' in p.unresolved():
        p.label('exit')
        p.emit('HALT', 1)
    for symbol, op in [('pyro_read','LOAD'), ('pyro_write','STORE')]:
        if symbol in p.unresolved():
            p.label(symbol)
            p.const(3, MAP['MMIO'])
            p.emit('ADD', 3, 1, 3)
            p.emit(op, 1 if op == 'LOAD' else 2, 3)
            p.emit('JR', a=LR)
    if p.unresolved() & {'malloc','free','calloc','realloc','strdup'}:
        if not full:
            raise ValueError('heap requires --full')
        compile_units(p, [HERE/'heap.c'], [])
    if p.unresolved() & {'sin','atan'}:
        compile_units(p, [HERE/'trig.c'], [])
    needed = p.unresolved()
    if needed & {'fabs','__extendsfdf2','__floatsisf','__fixsfsi','__truncdfsf2',
                 '__ltdf2','__mulsf3','__divsf3','__subsf3','__addsf3',
                 '__floatsidf','__floatunsidf','__floatunsisf','__fixdfsi','__fixunsdfsi','__fixunssfsi',
                 '__adddf3','__subdf3','__muldf3','__divdf3','__pyro_fcmp32','__pyro_fcmp64'}:
        compile_units(p, [HERE/'fp.c'], [])
    if p.unresolved() & {'__pyro_div','__pyro_sdiv','__pyro_rem','__pyro_srem'}:
        compile_units(p, [HERE/'runtime.c'], [])
        p.label('__pyro_divzero')
        p.emit('DIV', 1, 1, 0)  # same fault as native 32-bit division
    if needed & {'memcpy','memmove','memset','strlen'}:
        compile_units(p, [HERE/'memory.c'], [], ['WORD_'+s.upper() for s in words])
        for symbol in words:
            emit_memory(p, symbol)
    if needed & {'tolower','isprint','memcmp','toupper','isspace','atoi','strcmp','strncmp','strcasecmp',
                 'strncasecmp','strchr','strrchr','strncpy','strstr'}:
        compile_units(p, [HERE/'strings.c'], [])
    if 'abs' in needed:
        p.label('abs')
        p.const(2, 31)
        p.emit('SAR', 2, 1, 2)
        p.emit('XOR', 1, 1, 2)
        p.emit('SUB', 1, 1, 2)
        p.emit('JR', a=LR)
    if 'errno' in p.unresolved():
        compile_units(p, [HERE/'error.c'], [])
    if full and (len(p.words)*4 > MAP['ROM_SIZE'] or len(p.data) > MAP['HEAP_BASE']):
        raise ValueError('full image exceeds ROM or static RAM')
    return p


def compile_units(p, sources, includes, defines=()):
    for src in sources:
        # Select an ILP32 little-endian C layout only. Clang stops at LLVM IR.
        path = Path(src).resolve()
        cmd = [clang(),source_prefix(path),'-target','wasm32','-ffreestanding','-ffp-contract=off','-O0','-S','-emit-llvm',
               *(['-ftrivial-auto-var-init=zero'] if getattr(p, 'opt', 0) else []),
               *['-D'+d for d in defines], *['-I'+str(i) for i in includes], '-I'+str(HERE/'include'), str(path), '-o', '-']
        ir = subprocess.check_output(cmd, text=True, stderr=subprocess.PIPE)
        # Scope local symbols per translation unit, leaving quoted data intact.
        locals_ = set(re.findall(r'^@([\w.]+) = (?:private|internal) ', ir, re.M))
        locals_.update(re.findall(r'^define internal .*?@([\w.]+)\(', ir, re.M))
        def scope(m):
            return f'@unit{p.units}.{m[1]}' if m[1] in locals_ else m[0]
        ir = re.sub(r'"[^"\n]*"|@([\w.]+)', scope, ir)
        p.units += 1
        layout = Layout(ir)
        body = None
        for raw in ir.splitlines():
            if raw.startswith('@'):
                layout.define(p, raw)
                continue
            line = raw.split(';')[0].split(', !')[0].strip()
            if line.startswith('define '):
                m = re.fullmatch(r'define .*?\b(?:void|i1|i8|i16|i32|i64|float|double|ptr) @([\w.]+)\((.*)\)[^()]*\{', line)
                if not m:
                    raise ValueError(line)
                name, params, body = m[1], args(m[2]), []
                byval = []
                for arg in split(m[2]):
                    if 'byval(' not in arg:
                        continue
                    hit = re.search(r'byval\(([^)]+)\) align (\d+) (%\d+)$', arg)
                    if not hit:
                        raise ValueError(f'{path}: unsupported byval parameter: {arg}')
                    byval.append((hit[3], hit[1], int(hit[2])))
            elif line == '}':
                try:
                    Function(p, name, params, body, layout, byval)
                except (ValueError, KeyError) as exc:
                    raise ValueError(f'{path}: {name}: {exc}') from exc
                body = None
            elif body is not None and line:
                if body and body[-1].startswith('switch ') and not body[-1].endswith(']'):
                    body[-1] += '\n'+line
                else:
                    body.append(line)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('sources', nargs='+')
    parser.add_argument('-O', type=int, choices=range(len(LEVELS)), default=0)
    parser.add_argument('--full', action='store_true')
    parser.add_argument('-I', action='append', default=[])
    parser.add_argument('-o', type=Path, required=True)
    options = parser.parse_args()
    try:
        compile_c(options.sources, options.I, options.full, opt=options.O).save(options.o)
    except subprocess.CalledProcessError as exc:
        parser.exit(1, exc.stderr)
    except (ValueError, OSError) as exc:
        parser.exit(1, f'pyro-cc: {exc}\n')
