"""Emit native Pyro leaf functions. R1 stays the return pointer, R7 the link."""
def emit_memory(p, name):
    copy = name == 'memcpy'
    e = p.emit

    def label(s):
        p.label(name+':'+s)

    def jump(op, s, reg=0):
        p.jump(op, name+':'+s, reg)

    def step(width):
        if copy:
            e('LOAD' if width == 4 else 'LBU', 5, 2)
            e('ADDI', 2, 2, imm=width)
        e('STORE' if width == 4 else 'SB', 5 if copy else 2, 4)
        e('ADDI', 4, 4, imm=width)
        e('ADDI', 3, 3, imm=-width)

    p.label(name)
    e('ADD', 4, 1, 0)
    if copy:
        # Different byte lanes never align together. Never read outside the span.
        e('XOR', 5, 1, 2)
        p.const(1, 3)
        e('AND', 5, 5, 1)
        e('ADD', 1, 4, 0)
        jump('BNE', 'tail', 5)
    else:
        p.const(5, 255)
        e('AND', 2, 2, 5)
        p.const(5, 0x01010101)
        e('MUL', 2, 2, 5)
    label('peel')
    jump('BEQ', 'done', 3)
    p.const(5, 3)
    e('AND', 5, 4, 5)
    jump('BEQ', 'words', 5)
    step(1)
    jump('JMP', 'peel')
    label('words')
    p.const(5, 4)
    e('SLTU', 5, 3, 5)
    jump('BNE', 'tail', 5)
    step(4)
    jump('JMP', 'words')
    label('tail')
    jump('BEQ', 'done', 3)
    step(1)
    jump('JMP', 'tail')
    label('done')
    e('JR', a=7)
