"""Lower i64 operations on R2:R1 and R4:R3. R5 and saved LR are scratch."""
from isa import Program


def binary(p: Program, op):
    e = p.emit
    if op in ('DIV', 'SDIV', 'REM', 'SREM'):
        p.jump('CALL', '__pyro_' + op.lower())
    elif op in ('AND', 'OR', 'XOR'):
        e(op, 1, 1, 3)
        e(op, 2, 2, 4)
    elif op == 'ADD':
        e('ADD', 1, 1, 3)
        e('SLTU', 5, 1, 3)
        e('ADD', 2, 2, 4)
        e('ADD', 2, 2, 5)
    elif op == 'SUB':
        e('SLTU', 5, 1, 3)
        e('SUB', 1, 1, 3)
        e('SUB', 2, 2, 4)
        e('SUB', 2, 2, 5)
    elif op == 'MUL':
        # Convert signed MULH to unsigned high product by correcting each sign.
        e('MULH', 5, 1, 3)
        e('SLT', 7, 1, 0)
        e('ADD', 2, 2, 7)
        e('SLT', 7, 3, 0)
        e('ADD', 4, 4, 7)
        e('MUL', 2, 2, 3)
        e('MUL', 4, 4, 1)
        e('ADD', 2, 2, 4)
        e('ADD', 2, 2, 5)
        e('MUL', 1, 1, 3)
    elif op in ('SHL', 'SHR', 'SAR'):
        shift(p, op)
    else:
        raise ValueError(op)


def shift(p, op):
    # Pyro masks counts to five bits. Handle zero and 32..63 separately.
    e = p.emit
    small, done = (f'.shift{len(p.words)}.{suffix}' for suffix in ('small', 'done'))
    dst, src = (2, 1) if op == 'SHL' else (1, 2)
    p.jump('BEQ', done, 3)
    p.const(4, 32)
    e('SLTU', 5, 3, 4)
    p.jump('BNE', small, 5)
    e(op, dst, src, 3)
    if op == 'SAR':
        p.const(5, 31)
        e('SAR', src, src, 5)
    else:
        e('LI', src)
    p.jump('JMP', done)
    p.label(small)
    e('SUB', 4, 4, 3)
    e('SHR' if op == 'SHL' else 'SHL', 5, src, 4)
    e('SHL' if op == 'SHL' else 'SHR', dst, dst, 3)
    e('OR', dst, dst, 5)
    e(op, src, src, 3)
    p.label(done)


def compare(p, pred):
    e = p.emit
    if pred in ('eq', 'ne'):
        e('XOR', 1, 1, 3)
        e('XOR', 2, 2, 4)
        e('OR', 1, 1, 2)
        e('SLTU', 1, 0, 1)
    else:
        a, b = (3, 1) if pred[1:] in ('gt', 'le') else (1, 3)
        e('SLTU', 5, a, b)
        e('SLT' if pred[0] == 's' else 'SLTU', 1, a+1, b+1)
        e('XOR', 2, 2, 4)
        p.const(3, 1)
        e('SLTU', 2, 2, 3)
        e('AND', 5, 5, 2)
        e('OR', 1, 1, 5)
    if pred == 'eq' or pred.endswith(('ge','le')):
        p.const(2, 1)
        e('XOR', 1, 1, 2)
