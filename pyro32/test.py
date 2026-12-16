from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
from isa import Program
from cc import compile_c

ROOT = Path(__file__).resolve().parents[1]


def simulate(p, expected, fault=False):
    image = work/'image.hex'
    p.save(image)
    args = ['vvp', 'sim', f'+words={len(p.words)}', f'+expect={expected & 0xffffffff:x}']
    run(args + (['+fault'] if fault else []), cwd=work, check=True)


def instructions():
    p = Program()
    def check(reg, n):
        p.const(5, n)
        p.jump('BNE', 'fail', reg, 5)

    p.const(0, 42)
    check(0, 0)
    p.const(1, -13)
    p.const(2, 3)
    for op, n in dict(ADD=-10, SUB=-16, MUL=-39, DIV=1431655761, AND=3,
                      OR=-13, XOR=-16, SHL=-104, SHR=536870910, SAR=-2,
                      SLT=1, SLTU=0, SDIV=-4, REM=0, SREM=-1, MULH=-1).items():
        p.emit(op, 3, 1, 2)
        check(3, n)
    p.const(1, 4096)
    p.const(2, 0x12345678)
    p.emit('STORE', 2, 1)
    p.const(3, -1)
    p.emit('SB', 3, 1, imm=1)
    p.const(3, -32767)
    p.emit('SH', 3, 1, imm=2)
    for op, offset, n in [('LOAD',0,0x8001ff78), ('LB',1,-1), ('LBU',1,255),
                          ('LH',2,-32767), ('LHU',2,32769)]:
        p.emit(op, 4, 1, imm=offset)
        check(4, n)
    p.emit('ADDI', 2, 0, imm=1)
    p.jump('BEQ', 'ok', 2, 2)
    p.label('fail')
    p.emit('HALT', 0)
    p.label('ok')
    p.jump('CALL', 'inc')
    # CALLR targets the same function through a byte pointer.
    p.const(3, (len(p.words) + 3) * 4)
    p.emit('CALLR', a=3)
    p.emit('HALT', 2)
    p.label('inc')
    p.emit('ADDI', 2, 2, imm=1)
    p.emit('JR', a=7)
    simulate(p, 3)
    for op in ['LOAD', 'SH', 'DIV', 'JR', 'illegal']:
        p = Program()
        p.const(1, 1)
        if op == 'illegal':
            p.words.append(0xffffffff)
        else:
            p.emit(op, 2, 1)
        p.emit('HALT')
        simulate(p, 0, True)


with TemporaryDirectory() as directory:
    work = Path(directory)
    run(['iverilog','-g2012','-s','tb32','-o',work/'sim','rtl/alu.sv',
         'rtl/register_file.sv','pyro32/pyro32.sv','pyro32/tb.sv'], cwd=ROOT, check=True)
    instructions()
    tests = ROOT/'pyro32/tests'
    doom = ROOT/'external/doomgeneric/doomgeneric'
    simulate(compile_c([tests/'math.c']), -370010)
    simulate(compile_c([tests/'bytes.c']), -47)
    simulate(compile_c([tests/'calls.c']), 873)
    if not (doom/'m_bbox.c').is_file():
        raise SystemExit('Missing DoomGeneric checkout. See PROJECT_STATE.md for setup.')
    simulate(compile_c([tests/'box.c', doom/'m_bbox.c'], [doom]), 42)
