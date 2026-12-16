"""Freestanding C subset -> LLVM text IR -> native Pyro-32 hex."""
import argparse
from pathlib import Path
import re
import subprocess
from isa import Program

SP, LR = 6, 7
BINARY = dict(add='ADD', sub='SUB', mul='MUL', udiv='DIV', sdiv='SDIV',
              urem='REM', srem='SREM', shl='SHL', lshr='SHR', ashr='SAR',
              **{'and':'AND', 'or':'OR', 'xor':'XOR'})
SIZE = {'i8':1, 'i16':2, 'i32':4, 'ptr':4}


def args(text):
    parts = text.split(', ') if text else []
    if len(parts) > 3 or any(not re.fullmatch(r'(i32|ptr) (?:noundef )?(%\d+|-?\d+|null)', x)
                             for x in parts):
        raise ValueError(f'unsupported arguments: {text}')
    return [x.split()[-1] for x in parts]


class Function:
    """Keep SSA temporaries in stack slots so calls can clobber R1..R5."""
    def __init__(self, p, name, params, lines):
        self.p, self.name = p, name
        self.emit = p.emit
        self.slots, self.objects = {}, {}
        size = 4  # saved LR
        for key in params + [s.split()[0] for s in lines if s.startswith('%')]:
            self.slots[key] = size
            size += 4
        for line in lines:
            if ' = alloca ' in line:
                m = re.fullmatch(r'(%\d+) = alloca (?:\[(\d+) x (i8|i16|i32|ptr)\]|(i8|i16|i32|ptr)), align (\d+)', line)
                if not m or int(m[5]) > 16:
                    raise ValueError(line)
                size = (size + 15) & -16
                self.objects[m[1]] = size
                size += int(m[2] or 1) * SIZE[m[3] or m[4]]
        self.frame = (size + 15) & -16
        p.label(name)
        self.emit('ADDI', SP, SP, imm=-self.frame)
        self.emit('STORE', LR, SP)
        for reg, param in enumerate(params, 1):
            self.emit('STORE', reg, SP, imm=self.slots[param])
        for line in lines:
            dest, _, expr = line.rpartition(' = ')
            self.lower(dest, expr)
            if dest:
                self.emit('STORE', 1, SP, imm=self.slots[dest])

    def get(self, val, reg=1):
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
        elif m := re.fullmatch(r'store (i8|i16|i32|ptr) (\S+), ptr (%\d+), align \d+', s):
            get(m[2])
            get(m[3], 2)
            emit({'i8':'SB','i16':'SH'}.get(m[1],'STORE'), 1, 2)
        elif m := re.fullmatch(r'load (i8|i16|i32|ptr), ptr (%\d+), align \d+', s):
            get(m[2])
            emit({'i8':'LBU','i16':'LHU'}.get(m[1],'LOAD'), 1, 1)
        elif m := re.fullmatch(r'getelementptr (?:inbounds )?(?:\[\d+ x (i8|i16|i32|ptr)\], ptr (%\d+), i32 0|(i8|i16|i32|ptr), ptr (%\d+)), i32 (\S+)', s):
            get(m[2] or m[4])
            get(m[5], 2)
            self.p.const(3, SIZE[m[1] or m[3]])
            emit('MUL', 2, 2, 3)
            emit('ADD', 1, 1, 2)
        elif m := re.fullmatch(r'(sext|zext) (i8|i16) (\S+) to i32|trunc i32 (\S+) to (i8|i16)', s):
            get(m[3] or m[4])
            self.p.const(2, 32 - 8*SIZE[m[2] or m[5]])
            emit('SHL', 1, 1, 2)
            emit('SAR' if m[1] == 'sext' else 'SHR', 1, 1, 2)
        elif m := re.fullmatch(r'icmp (eq|ne|[su](?:lt|le|gt|ge)) i32 (\S+), (\S+)', s):
            get(m[2])
            get(m[3], 2)
            self.compare(m[1])
        elif m := re.fullmatch(r'(\w+) (?:(?:nsw|nuw|exact) )*i32 (\S+), (\S+)', s):
            get(m[2])
            get(m[3], 2)
            emit(BINARY[m[1]], 1, 1, 2)
        elif m := re.fullmatch(r'br i1 (%\d+), label %(\d+), label %(\d+)', s):
            get(m[1])
            self.p.jump('BNE', block(m[2]), 1)
            self.p.jump('JMP', block(m[3]))
        elif m := re.fullmatch(r'br label %(\d+)', s):
            self.p.jump('JMP', block(m[1]))
        elif m := re.fullmatch(r'call (?:void|i32|ptr) @(\w+)\((.*?)\)(?: #\d+)?', s):
            for reg, val in enumerate(args(m[2]), 1):
                get(val, reg)
            self.p.jump('CALL', m[1])
        elif m := re.fullmatch(r'ret (?:void|(?:i32|ptr) (\S+))', s):
            if m[1]:
                get(m[1])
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
    for src in sources:
        # Select an ILP32 little-endian C layout only. Clang stops at LLVM IR.
        cmd = ['clang','-target','wasm32','-ffreestanding','-O0','-S','-emit-llvm',
               *['-I'+str(i) for i in includes], str(src), '-o', '-']
        ir = subprocess.check_output(cmd, text=True)
        body = None
        for raw in ir.splitlines():
            line = raw.split(';')[0].split(', !')[0].strip()
            if line.startswith('define '):
                m = re.fullmatch(r'define .*?\b(?:void|i32|ptr) @(\w+)\((.*?)\).*?\{', line)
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
    return p


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('sources', nargs='+')
    parser.add_argument('-I', action='append', default=[])
    parser.add_argument('-o', type=Path, required=True)
    options = parser.parse_args()
    compile_c(options.sources, options.I).save(options.o)
