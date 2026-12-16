"""Freestanding C subset -> LLVM text IR -> native Pyro-32 hex."""
import argparse
from pathlib import Path
import re
import subprocess
from isa import Program
import wide

HERE = Path(__file__).resolve().parent

SP, LR = 6, 7
BINARY = dict(add='ADD', sub='SUB', mul='MUL', udiv='DIV', sdiv='SDIV',
              urem='REM', srem='SREM', shl='SHL', lshr='SHR', ashr='SAR',
              **{'and':'AND', 'or':'OR', 'xor':'XOR'})
SIZE = {'i8':1, 'i16':2, 'i32':4, 'i64':8, 'ptr':4}


def args(text):
    parts = text.split(', ') if text else []
    parsed = []
    for part in parts:
        m = re.fullmatch(r'(i32|i64|ptr) (?:noundef )?(%\d+|-?\d+|null)', part)
        if not m:
            raise ValueError(f'unsupported argument: {part}')
        parsed.append((m[2], m[1] == 'i64'))
    if sum(1 + pair for _, pair in parsed) > 5:
        raise ValueError(f'arguments exceed R1..R5: {text}')
    return parsed


class Function:
    """Keep SSA temporaries in stack slots so calls can clobber R1..R5."""
    def __init__(self, p, name, params, lines):
        self.p, self.name = p, name
        self.emit = p.emit
        self.slots, self.objects = {}, {}
        size = 4  # saved LR
        for key in [name for name, _ in params] + [s.split()[0] for s in lines if s.startswith('%')]:
            self.slots[key] = size
            size += 8  # room for a register pair
        for line in lines:
            if ' = alloca ' in line:
                m = re.fullmatch(r'(%\d+) = alloca (?:\[(\d+) x (i8|i16|i32|i64|ptr)\]|(i8|i16|i32|i64|ptr)), align (\d+)', line)
                if not m or int(m[5]) > 16:
                    raise ValueError(line)
                size = (size + 15) & -16
                self.objects[m[1]] = size
                size += int(m[2] or 1) * SIZE[m[3] or m[4]]
        self.frame = (size + 15) & -16
        p.label(name)
        self.emit('ADDI', SP, SP, imm=-self.frame)
        self.emit('STORE', LR, SP)
        reg = 1
        for param, pair in params:
            self.emit('STORE', reg, SP, imm=self.slots[param])
            if pair:
                self.emit('STORE', reg+1, SP, imm=self.slots[param]+4)
            reg += 1 + pair
        for line in lines:
            dest, _, expr = line.rpartition(' = ')
            pair = self.lower(dest, expr)
            if dest:
                self.emit('STORE', 1, SP, imm=self.slots[dest])
                if pair:
                    self.emit('STORE', 2, SP, imm=self.slots[dest]+4)

    def get(self, val, reg=1, pair=False):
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

    def lower(self, dest, s):
        emit, get = self.emit, self.get
        def block(n):
            return self.name + ':' + n
        if s.endswith(':'):
            self.p.label(block(s[:-1]))
        elif dest in self.objects:
            emit('ADDI', 1, SP, imm=self.objects[dest])
        elif m := re.fullmatch(r'store (i8|i16|i32|i64|ptr) (\S+), ptr (%\d+), align \d+', s):
            if m[1] == 'i64':
                get(m[2], pair=True)
                get(m[3], 3)
                emit('STORE', 1, 3)
                emit('STORE', 2, 3, imm=4)
                return
            get(m[2])
            get(m[3], 2)
            emit({'i8':'SB','i16':'SH'}.get(m[1],'STORE'), 1, 2)
        elif m := re.fullmatch(r'load (i8|i16|i32|i64|ptr), ptr (%\d+), align \d+', s):
            get(m[2])
            if m[1] == 'i64':
                emit('LOAD', 2, 1, imm=4)
                emit('LOAD', 1, 1)
                return True
            emit({'i8':'LBU','i16':'LHU'}.get(m[1],'LOAD'), 1, 1)
        elif m := re.fullmatch(r'getelementptr (?:inbounds )?(?:\[\d+ x (i8|i16|i32|i64|ptr)\], ptr (%\d+), i32 0|(i8|i16|i32|i64|ptr), ptr (%\d+)), i32 (\S+)', s):
            get(m[2] or m[4])
            get(m[5], 2)
            self.p.const(3, SIZE[m[1] or m[3]])
            emit('MUL', 2, 2, 3)
            emit('ADD', 1, 1, 2)
        elif m := re.fullmatch(r'(sext|zext) (i1|i8|i16|i32) (\S+) to (i32|i64)|trunc (i32|i64) (\S+) to (i8|i16|i32)', s):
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
        elif m := re.fullmatch(r'select i1 (%\d+), (i32|i64) (\S+), \2 (\S+)', s):
            pair = m[2] == 'i64'
            get(m[1], 3)
            get(m[3], pair=pair)
            done = block(dest + '.selected')
            self.p.jump('BNE', done, 3)
            get(m[4], pair=pair)
            self.p.label(done)
            return pair
        elif m := re.fullmatch(r'icmp (eq|ne|[su](?:lt|le|gt|ge)) (i32|i64) (\S+), (\S+)', s):
            pair = m[2] == 'i64'
            get(m[3], 1, pair)
            get(m[4], 2 + pair, pair)
            if pair:
                wide.compare(self.p, m[1])
            else:
                self.compare(m[1])
        elif m := re.fullmatch(r'(\w+) (?:(?:nsw|nuw|exact) )*(i32|i64) (\S+), (\S+)', s):
            pair = m[2] == 'i64'
            get(m[3], 1, pair)
            get(m[4], 2 + pair, pair)
            if pair:
                wide.binary(self.p, BINARY[m[1]])
                return True
            emit(BINARY[m[1]], 1, 1, 2)
        elif m := re.fullmatch(r'br i1 (%\d+), label %(\d+), label %(\d+)', s):
            get(m[1])
            self.p.jump('BNE', block(m[2]), 1)
            self.p.jump('JMP', block(m[3]))
        elif m := re.fullmatch(r'br label %(\d+)', s):
            self.p.jump('JMP', block(m[1]))
        elif m := re.fullmatch(r'call (?:void|i32|i64|ptr) @(\w+)\((.*?)\)(?: #\d+)?', s):
            reg = 1
            for val, pair in args(m[2]):
                get(val, reg, pair)
                reg += 1 + pair
            self.p.jump('CALL', m[1])
            return s.startswith('call i64 ')
        elif m := re.fullmatch(r'ret (?:void|(?:i32|i64|ptr) (\S+))', s):
            if m[1]:
                get(m[1], pair=s.startswith('ret i64 '))
            emit('LOAD', LR, SP)
            emit('ADDI', SP, SP, imm=self.frame)
            emit('JR', a=LR)
        else:
            raise ValueError(f'{self.name}: unsupported IR: {s}')


def compile_c(sources, includes=()):
    p = Program()
    p.const(SP, 65536)
    p.jump('CALL', 'main')
    p.emit('HALT', 1)
    compile_units(p, sources, includes)
    needed = {name for op, name, _, _ in p.refs.values() if op == 'CALL'} - p.labels.keys()
    if any(name.startswith('__pyro_') for name in needed):
        compile_units(p, [HERE/'runtime.c'], [])
        p.label('__pyro_divzero')
        p.emit('DIV', 1, 1, 0)  # same fault as native 32-bit division
    if 'abs' in needed:
        p.label('abs')
        p.const(2, 31)
        p.emit('SAR', 2, 1, 2)
        p.emit('XOR', 1, 1, 2)
        p.emit('SUB', 1, 1, 2)
        p.emit('JR', a=LR)
    return p


def compile_units(p, sources, includes):
    for src in sources:
        # Select an ILP32 little-endian C layout only. Clang stops at LLVM IR.
        cmd = ['clang','-target','wasm32','-ffreestanding','-O0','-S','-emit-llvm',
               *['-I'+str(i) for i in includes], '-I'+str(HERE/'include'), str(src), '-o', '-']
        ir = subprocess.check_output(cmd, text=True, stderr=subprocess.PIPE)
        body = None
        for raw in ir.splitlines():
            line = raw.split(';')[0].split(', !')[0].strip()
            if line.startswith('define '):
                m = re.fullmatch(r'define .*?\b(?:void|i32|i64|ptr) @(\w+)\((.*?)\).*?\{', line)
                if not m:
                    raise ValueError(line)
                name, params, body = m[1], args(m[2]), []
            elif line == '}':
                Function(p, name, params, body)
                body = None
            elif body is not None and line:
                body.append(line)
            elif line.startswith('@') and line != '@__main_void = hidden alias i32 (), ptr @main':
                raise ValueError(f'globals unsupported: {line[:80]}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('sources', nargs='+')
    parser.add_argument('-I', action='append', default=[])
    parser.add_argument('-o', type=Path, required=True)
    options = parser.parse_args()
    try:
        compile_c(options.sources, options.I).save(options.o)
    except subprocess.CalledProcessError as exc:
        parser.exit(1, exc.stderr)
