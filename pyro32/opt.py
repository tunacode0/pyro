"""Optimize symbolic Pyro instructions before branch and address relocation."""
from isa import Program

LEVELS = ('none', 'address', 'branch')
INVERT = {'BEQ': 'BNE', 'BNE': 'BEQ'}
STORES = {'STORE', 'SB', 'SH'}
LOADS = {'LOAD', 'LB', 'LBU', 'LH', 'LHU'}


class Buffer(Program):
    """Keep the encoder interface used by the scalar and wide lowerers."""
    def emit(self, op, d=0, a=0, b=0, imm=0):
        self.words.append((op, d, a, b, imm))

    def label(self, name):
        self.emit('LABEL', imm=name)

    def jump(self, op, label, d=0, a=0):
        self.emit(op, d, a, imm=label)

    def address(self, reg, name, offset=0):
        self.emit('ADDR', reg, imm=(name, offset))

    def finish(self, out, fn):
        code = addresses(self.words, out.globals)
        if out.opt >= 2:
            code = branches(code)
        for op, d, a, b, k in code:
            # wide.shift uses local labels based on the current instruction count.
            if op in ('LABEL', 'BEQ', 'BNE', 'JMP') and k.startswith('.shift'):
                k = fn.name + ':' + k
            if op == 'LABEL':
                out.label(k)
            elif op in ('CALL','JMP','BEQ','BNE'):
                out.jump(op, k, d, a)
            elif op == 'ADDR':
                out.address(d, *k)
            else:
                out.emit(op, d, a, b, k)


def addresses(code, symbols):
    """Fold known data addresses and frame offsets into memory operands."""
    result = []
    for op, d, a, b, k in code:
        if op == 'ADDR' and k[0] in symbols:
            n = symbols[k[0]] + k[1]
            if -524288 <= n < 524288:
                op, k = 'LI', n
        if (op in LOADS and d == a) or (op in STORES and a == 2 and d == 1):
            prev, dst, base, _, offset = result[-1]
            # Stores are issued with an expendable address scratch register.
            if prev in ('ADDI','LI') and dst == a and a != 6 and -524288 <= offset+k < 524288:
                result.pop()
                a, k = base, k+offset
        result.append((op, d, a, b, k))
    return result


def branches(code):
    result = []
    for ins in code:
        if ins[0] == 'LABEL' and result and result[-1][0] == 'JMP':
            target = result[-1][4]
            if target == ins[4]:
                result.pop()
            elif len(result) >= 2 and result[-2][0] in INVERT and result[-2][4] == ins[4]:
                result.pop()
                op, d, a, _, _ = result.pop()
                result.append((INVERT[op], d, a, 0, target))
        result.append(ins)
    return result
