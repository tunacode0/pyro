"""pyro-as: assembler and disassembler for the Pyro-32 ISA (34 instructions).

Syntax (docs/SDK_ASSEMBLY.md) is the emulator's disassembly syntax plus labels,
directives and a few pseudo-instructions. Assembly units emit into the same
isa.Program as C units, so C and assembly link into one image and call each
other under docs/SDK_ABI.md. The legacy top-level assembler.py is for Pyro-16
and is unrelated.
"""
import ast
from pathlib import Path
import re
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent/'pyro32'))
from isa import OPS, Program, encode  # noqa: E402

REGS = {f'r{i}': i for i in range(8)} | {'zero': 0, 'sp': 6, 'lr': 7}
R3 = {'ADD', 'SUB', 'MUL', 'DIV', 'AND', 'OR', 'XOR', 'SHL', 'SHR', 'SAR', 'SLT', 'SLTU',
      'SDIV', 'REM', 'SREM', 'MULH'}
MEMORY = {'LOAD', 'STORE', 'LB', 'LBU', 'LH', 'LHU', 'SB', 'SH'}
IMM20 = (-(1 << 19), (1 << 19) - 1)
LABEL = re.compile(r'([A-Za-z_.$][\w.$]*)\s*:\s*')


class AsmError(ValueError):
    pass


def fits20(n):
    return IMM20[0] <= n <= IMM20[1]


def c_div(a, b):
    """C division: truncates toward zero."""
    if b == 0:
        raise ValueError('division by zero in expression')
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


def c_rem(a, b):
    return a - b * c_div(a, b)


def split_operands(text):
    """Split on commas outside quotes and parentheses."""
    parts, depth, quote, start = [], 0, None, 0
    for i, c in enumerate(text):
        if quote:
            if c == '\\':
                continue
            if c == quote and text[i - 1] != '\\':
                quote = None
        elif c in '"\'':
            quote = c
        elif c == '(':
            depth += 1
        elif c == ')':
            depth -= 1
        elif c == ',' and depth == 0:
            parts.append(text[start:i].strip())
            start = i + 1
    if text[start:].strip():
        parts.append(text[start:].strip())
    return parts


def strip_comment(line):
    quote = None
    for i, c in enumerate(line):
        if quote:
            if c == quote and line[i - 1] != '\\':
                quote = None
        elif c in '"\'':
            quote = c
        elif c == ';' or line.startswith('//', i):
            return line[:i]
    return line


class Unit:
    """One assembly source assembled into a Program."""

    def __init__(self, p, text, name='<asm>', raw=False):
        self.p, self.name, self.raw = p, name, raw
        self.lines = text.splitlines()
        self.consts = {}
        self.section = 'text'
        self.prefix = f'asm{p.units}.'
        p.units += 1
        self.line_no = 0
        # Pass 1: names defined here, and which are exported.
        self.defined, self.exported = set(), set()
        for line in self.lines:
            body = strip_comment(line).strip()
            while m := LABEL.match(body):
                self.defined.add(m[1])
                body = body[m.end():]
            m = re.match(r'\.(?:global|globl)\s+(.+)', body)
            if m:
                self.exported.update(s.strip() for s in m[1].split(','))

    # ---- names and values ----

    def error(self, msg):
        return AsmError(f'{self.name}:{self.line_no}: {msg}')

    def symbol(self, name):
        if name in self.defined and name not in self.exported and not self.raw:
            return self.prefix + name
        return name

    def value(self, text):
        """Integer expression over numbers, characters and .equ constants."""
        text = re.sub(r'\b(0[xX][0-9a-fA-F]+|\d+)[uUlL]+\b', r'\1', text.strip())   # C suffixes
        if re.fullmatch(r"'(\\.|[^\\'])'", text):
            return ord(ast.literal_eval(text))
        try:
            tree = ast.parse(text, mode='eval')
        except SyntaxError:
            raise self.error(f'bad expression: {text}') from None

        def ev(node):
            if isinstance(node, ast.Constant) and isinstance(node.value, int):
                return node.value
            if isinstance(node, ast.Name) and node.id in self.consts:
                return self.consts[node.id]
            if isinstance(node, ast.UnaryOp) and isinstance(node.op, (ast.USub, ast.UAdd, ast.Invert)):
                v = ev(node.operand)
                return -v if isinstance(node.op, ast.USub) else ~v if isinstance(node.op, ast.Invert) else v
            if isinstance(node, ast.BinOp):
                ops = {ast.Add: int.__add__, ast.Sub: int.__sub__, ast.Mult: int.__mul__,
                       ast.Div: c_div, ast.Mod: c_rem, ast.LShift: int.__lshift__,
                       ast.RShift: int.__rshift__, ast.BitOr: int.__or__, ast.BitAnd: int.__and__,
                       ast.BitXor: int.__xor__}
                if type(node.op) in ops:
                    return ops[type(node.op)](ev(node.left), ev(node.right))
            raise self.error(f'not a constant expression: {text}')
        return ev(tree.body)

    def reference(self, text):
        """symbol, symbol+expr or symbol-expr -> (name, offset); None if a plain constant."""
        m = re.fullmatch(r'([A-Za-z_.$][\w.$]*)\s*(?:([+-])\s*(.+))?', text.strip())
        if not m or m[1] in self.consts:
            return None
        off = self.value(m[3]) if m[3] else 0
        return self.symbol(m[1]), -off if m[2] == '-' else off

    def reg(self, text):
        r = REGS.get(text.strip().lower())
        if r is None:
            raise self.error(f'expected a register r0-r7, sp, lr or zero: {text}')
        return r

    def imm(self, text, lo=IMM20[0], hi=IMM20[1]):
        v = self.value(text)
        if not lo <= v <= hi:
            raise self.error(f'immediate {v} outside {lo}..{hi}')
        return v

    # ---- emission ----

    def emit(self, op, d=0, a=0, b=0, imm=0):
        if self.section != 'text':
            raise self.error('instruction outside .text')
        self.p.emit(op, d, a, b, imm)

    def target(self, op, text, d=0, a=0):
        """Branch or jump to a label, or to an absolute byte address."""
        if self.section != 'text':
            raise self.error('instruction outside .text')
        if re.fullmatch(r'[0-9a-fA-F]{8}', text.strip()):    # disassembly form: hex byte address
            text = '0x' + text.strip()
        ref = self.reference(text)
        if ref is not None:
            name, off = ref
            if off:
                raise self.error('branch targets take no offset')
            self.p.jump(op, name, d, a)
            return
        addr = self.value(text)
        if addr % 4:
            raise self.error(f'misaligned target {addr:#x}')
        here = len(self.p.words)
        if op in ('BEQ', 'BNE'):
            delta = (addr - 4 * (here + 1)) & 0xffffffff    # PC arithmetic wraps
            delta -= (delta >> 31) << 32
            if not fits20(delta // 4):
                raise self.error(f'branch target {addr:#x} out of range')
            self.p.emit(op, d, a, imm=delta // 4)
        elif 0 <= addr >> 2 < 1 << 26:
            self.p.words.append(encode(op) | addr >> 2)
        else:
            raise self.error(f'target {addr:#x} out of range')

    def instruction(self, mnemonic, ops):
        m = mnemonic.upper()
        n = len(ops)

        def want(k):
            if n != k:
                raise self.error(f'{mnemonic} takes {k} operand{"s" * (k != 1)}, got {n}')
        if m in R3:
            want(3)
            self.emit(m, self.reg(ops[0]), self.reg(ops[1]), self.reg(ops[2]))
        elif m == 'ADDI':
            want(3)
            self.emit(m, self.reg(ops[0]), self.reg(ops[1]), imm=self.imm(ops[2]))
        elif m == 'LI':
            want(2)
            rd, v = self.reg(ops[0]), self.value(ops[1])
            if self.section != 'text':
                raise self.error('instruction outside .text')
            if (1 << 31) <= v < 1 << 32:
                v -= 1 << 32                          # same 32 bits, signed
            if fits20(v):
                self.emit('LI', rd, imm=v)
            elif -(1 << 31) <= v < 1 << 31:
                self.p.const(rd, v)                   # pseudo: LUI + ADDI
            else:
                raise self.error(f'{v} does not fit 32 bits')
        elif m == 'LUI':
            want(2)
            v = self.imm(ops[1], IMM20[0], 0xfffff)
            self.emit(m, self.reg(ops[0]), imm=v - (1 << 20) if v > IMM20[1] else v)
        elif m in MEMORY:
            want(2)
            am = re.fullmatch(r'(.*)\(\s*(\w+)\s*\)', ops[1].strip())
            if not am:
                raise self.error(f'expected offset(register): {ops[1]}')
            self.emit(m, self.reg(ops[0]), self.reg(am[2]), imm=self.imm(am[1] or '0'))
        elif m in ('BEQ', 'BNE'):
            want(3)
            self.target(m, ops[2], self.reg(ops[0]), self.reg(ops[1]))
        elif m in ('JMP', 'CALL'):
            want(1)
            self.target(m, ops[0])
        elif m in ('JR', 'CALLR'):
            want(1)
            self.emit(m, a=self.reg(ops[0]))
        elif m == 'HALT':
            want(1)
            self.emit(m, self.reg(ops[0]))
        # ---- pseudo-instructions ----
        elif m == 'LA':
            want(2)
            ref = self.reference(ops[1])
            if ref is None:
                raise self.error(f'la needs a symbol: {ops[1]}')
            if self.section != 'text':
                raise self.error('instruction outside .text')
            self.p.address(self.reg(ops[0]), *ref)
        elif m == 'MOV':
            want(2)
            self.emit('ADDI', self.reg(ops[0]), self.reg(ops[1]))
        elif m == 'NEG':
            want(2)
            self.emit('SUB', self.reg(ops[0]), 0, self.reg(ops[1]))
        elif m == 'NOP':
            want(0)
            self.emit('ADD')
        elif m == 'RET':
            want(0)
            self.emit('JR', a=7)
        elif m in ('J', 'B'):
            want(1)
            self.target('JMP', ops[0])
        elif m in ('BEQZ', 'BNEZ'):
            want(2)
            self.target('BEQ' if m == 'BEQZ' else 'BNE', ops[1], self.reg(ops[0]), 0)
        elif m == 'ENTER':                               # frame like the C compiler's
            want(1)
            size = self.frame(ops[0])
            self.emit('ADDI', 6, 6, imm=-size)
            self.emit('STORE', 7, 6)
        elif m == 'LEAVE':
            want(1)
            size = self.frame(ops[0])
            self.emit('LOAD', 7, 6)
            self.emit('ADDI', 6, 6, imm=size)
            self.emit('JR', a=7)
        else:
            raise self.error(f'unknown instruction {mnemonic}')

    def frame(self, text):
        size = self.value(text)
        if size < 16 or size % 16 or not fits20(size):
            raise self.error(f'frame size {size} must be a positive multiple of 16')
        return size

    # ---- data ----

    def data_align(self, n):
        if n <= 0 or n & (n - 1):
            raise self.error(f'.align {n} is not a power of two')
        if self.section == 'text':
            if n > 4 and len(self.p.words) * 4 % n:
                raise self.error('.align in .text above 4 is unsupported')
            return
        self.p.data.extend(bytes(-len(self.p.data) % n))

    def data_bytes(self, b):
        if self.section != 'data':
            raise self.error('data outside .data')
        self.p.data.extend(b)

    def directive(self, name, args):
        d = name.lower()
        ops = split_operands(args)
        if d == '.text':
            self.section = 'text'
        elif d == '.data' or d == '.bss' or d == '.rodata':
            self.section = 'data'
            self.data_align(4)
        elif d in ('.global', '.globl'):
            pass                                          # handled in pass 1
        elif d in ('.equ', '.set'):
            if len(ops) != 2 or not re.fullmatch(r'[A-Za-z_][\w]*', ops[0]):
                raise self.error(f'{d} NAME, VALUE')
            self.consts[ops[0]] = self.value(ops[1])
        elif d == '.align':
            self.data_align(self.value(args))
        elif d == '.word':
            for op in ops:
                if self.section == 'text':
                    self.p.words.append(self.value(op) & 0xffffffff)
                    continue
                if len(self.p.data) % 4:
                    raise self.error('misaligned .word; add .align 4')
                ref = self.reference(op)
                if ref is not None:
                    self.p.pointers[len(self.p.data)] = ref
                    self.data_bytes(bytes(4))
                else:
                    self.data_bytes((self.value(op) & 0xffffffff).to_bytes(4, 'little'))
        elif d in ('.half', '.short'):
            for op in ops:
                if len(self.p.data) % 2:
                    raise self.error('misaligned .half; add .align 2')
                self.data_bytes((self.value(op) & 0xffff).to_bytes(2, 'little'))
        elif d == '.byte':
            self.data_bytes(bytes(self.value(op) & 0xff for op in ops))
        elif d in ('.ascii', '.asciz', '.string'):
            for op in ops:
                if not re.fullmatch(r'"(\\.|[^\\"])*"', op):
                    raise self.error(f'expected a string: {op}')
                b = ast.literal_eval('b' + op)
                self.data_bytes(b + (b'\0' if d != '.ascii' else b''))
        elif d in ('.space', '.zero', '.skip'):
            count = self.value(ops[0])
            fill = self.value(ops[1]) & 0xff if len(ops) > 1 else 0
            self.data_bytes(bytes([fill]) * count)
        else:
            raise self.error(f'unknown directive {name}')

    def label(self, name):
        sym = self.symbol(name)
        if self.section == 'text':
            if sym in self.p.labels or sym in self.p.globals:
                raise self.error(f'duplicate symbol {name}')
            self.p.label(sym)
        else:
            if sym in self.p.labels or sym in self.p.globals:
                raise self.error(f'duplicate symbol {name}')
            self.p.globals[sym] = len(self.p.data)

    def assemble(self):
        for self.line_no, line in enumerate(self.lines, 1):
            if line.lstrip().startswith('#'):             # preprocessor line markers
                continue
            body = strip_comment(line).strip()
            while m := LABEL.match(body):
                self.label(m[1])
                body = body[m.end():]
            if not body:
                continue
            head, rest = re.match(r'(\S+)\s*(.*)', body).groups()
            try:
                if head.startswith('.'):
                    self.directive(head, rest)
                else:
                    self.instruction(head, split_operands(rest))
            except AsmError:
                raise
            except ValueError as e:
                raise self.error(str(e)) from None
        return self.p


def preprocess(path, includes=(), defines=()):
    """Run .S files through the C preprocessor (clang), as C sources are."""
    cmd = ['clang', '-E', '-P', '-x', 'assembler-with-cpp', *[f'-D{d}' for d in defines],
           *[f'-I{i}' for i in includes], '-I', str(HERE/'include'), '-I', str(HERE.parent/'pyro32/include'),
           str(path)]
    return subprocess.run(cmd, check=True, capture_output=True, text=True).stdout


def assemble_file(p, path, includes=(), defines=(), raw=False):
    path = Path(path)
    text = preprocess(path, includes, defines) if path.suffix == '.S' else path.read_text()
    return Unit(p, text, str(path), raw).assemble()


def assemble_raw(path, includes=(), defines=()):
    """A standalone image: the source is the whole ROM, entry at address 0."""
    p = Program()
    assemble_file(p, path, includes, defines, raw=True)
    return p


def install():
    """Let cc.compile_c accept .s/.S units next to C units (SDK integration hook;
    cc.py itself is unchanged)."""
    import cc
    if getattr(cc.compile_units, 'pyro_asm', False):
        return
    original = cc.compile_units

    def compile_units(p, sources, includes, defines=()):
        batch = []
        for src in sources:
            if Path(src).suffix in ('.s', '.S'):
                if batch:
                    original(p, batch, includes, defines)
                    batch = []
                assemble_file(p, src, includes, defines)
            else:
                batch.append(src)
        if batch:
            original(p, batch, includes, defines)
    compile_units.pyro_asm = True
    cc.compile_units = compile_units


# ---- disassembler ----------------------------------------------------------

def disasm(word, pc):
    """One instruction in the emulator's syntax (emu/debug.c pyro_disasm)."""
    op = word >> 26
    rd, ra, rb = word >> 23 & 7, word >> 20 & 7, word >> 17 & 7
    imm = (word & 0xfffff) - (1 << 20) if word & 0x80000 else word & 0xfffff
    if op >= len(OPS):
        return f'.word {word:08x} (illegal)'
    name = OPS[op]
    if name == 'LI':
        return f'{name} r{rd}, {imm}'
    if name == 'LUI':
        return f'{name} r{rd}, 0x{word & 0xfffff:05x}'
    if name == 'ADDI':
        return f'{name} r{rd}, r{ra}, {imm}'
    if name in MEMORY:
        return f'{name} r{rd}, {imm}(r{ra})'
    if name in ('BEQ', 'BNE'):
        return f'{name} r{rd}, r{ra}, {(pc + 4 + imm * 4) & 0xffffffff:08x}'
    if name in ('JMP', 'CALL'):
        return f'{name} {(word & 0x3ffffff) << 2:08x}'
    if name in ('JR', 'CALLR'):
        return f'{name} r{ra}'
    if name == 'HALT':
        return f'{name} r{rd}'
    return f'{name} r{rd}, r{ra}, r{rb}'


def canonical(word):
    """True if assembling disasm(word) gives the same word back: fields an
    instruction does not use (they overlap others in the encoding) are zero."""
    op = word >> 26
    if op >= len(OPS):
        return False
    name = OPS[op]
    if name in ('LI', 'LUI'):
        used = 7 << 23 | 0xfffff
    elif name in R3:
        used = 0x1ff << 17
    elif name in ('JR', 'CALLR'):
        used = 7 << 20
    elif name == 'HALT':
        used = 7 << 23
    else:
        used = 0x03ffffff
    return word & 0x03ffffff & ~used == 0


def listing(words, symbols=None):
    """Disassembly with labels from an image map ({byte address: name})."""
    symbols = symbols or {}
    out = []
    for i, w in enumerate(words):
        pc = 4 * i
        if pc in symbols:
            out.append(f'{symbols[pc]}:')
        text = disasm(w, pc)
        m = re.search(r'([0-9a-f]{8})$', text)
        if m and int(m[1], 16) in symbols and OPS[w >> 26] in ('BEQ', 'BNE', 'JMP', 'CALL'):
            text += f'  <{symbols[int(m[1], 16)]}>'
        out.append(f'  {pc:08x}: {w:08x}  {text}')
    return '\n'.join(out) + '\n'
