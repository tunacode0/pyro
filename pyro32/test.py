from functools import partial
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
from isa import Program
from cc import compile_c
from opt import DEFAULT_OPT, LEVELS, hoist

ROOT = Path(__file__).resolve().parents[1]


def simulate(p, expected, fault=False):
    image = work/'image.hex'
    p.save(image)
    args = ['vvp', 'sim', f'+data={(len(p.data)+3)//4}', f'+words={len(p.words)}', f'+expect={expected & 0xffffffff:x}']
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


def wide_arithmetic(compile_c):
    # Generate expected values independently with Python integers. Locals keep
    # Clang from folding the expressions before they reach the Pyro backend.
    src = work/'wide.c'
    mask = (1 << 64) - 1
    a, b = 0xfedcba98ffffffff, 0x1234567887654321
    signed = a - (1 << 64)
    checks = [
        ('a+b', a+b), ('b-a', b-a), ('a*b', a*b),
        ('a&b', a&b), ('a|b', a|b), ('a^b', a^b),
        ('a/b', a//b), ('a%b', a%b), ('b/a', 0),
        ('x/y', -(abs(signed)//13)), ('x%y', -(abs(signed)%13)),
        ('x < y', 1), ('a > b', 1), ('a <= b', 0), ('a == b', 0),
        ('a > a-1', 1), ('(unsigned int)a', 0xffffffff),
        ('mix(a, b, 1)', a+b+1), ('min/y', -((1 << 63)//13)),
        ('a >> count', a >> 33), ('a << count', a << 33),
    ]
    for n in (0, 1, 31, 32, 33, 63):
        checks += [(f'a << {n}', a << n), (f'a >> {n}', a >> n),
                   (f'x >> {n}', signed >> n)]
    lines = ['typedef unsigned long long U;',
             'U mix(U a, U b, int c) { U t[2]; t[1] = a+b+c; return t[1]; }',
             'int main(void) {', f'U a = {a}ULL, b = {b}ULL;',
             'long long x = (long long)a, y = 13, min = -9223372036854775807LL-1;',
             'int count = 33;']
    for i, (expr, expected) in enumerate(checks, 1):
        lines.append(f'if ((U)({expr}) != {expected & mask}ULL) return {i};')
    src.write_text('\n'.join(lines + ['return 0; }']))
    simulate(compile_c([src]), 0)
    src.write_text('int main(void) { long long a=1, b=0; return (int)(a/b); }')
    simulate(compile_c([src]), 0, fault=True)


def optimizer_cases():
    # An invariant constant can move into a spare register. The potentially
    # faulting load through the induction variable must stay inside the loop.
    label = ('LABEL',0,0,0,'loop')
    load = ('LBU',3,2,0,0)
    loop = [label, ('LI',1,0,0,4), load, ('ADD',2,2,1,0), ('BNE',2,4,0,'loop')]
    result = hoist(loop)
    assert result[0][0] == 'LI' and result.index(load) > result.index(label)
    for level in range(len(LEVELS)):
        image = compile_c([tests/'opt.c'], opt=level)
        called = any(name == 'twice' for _,name,_,_ in image.refs.values())
        assert called == (level < LEVELS.index('inline'))
        simulate(image, 42)


def c_tests(compile_c):
    for case in ('phi_align', 'volatile', 'literal'):
        simulate(compile_c([tests/(case+'.c')]), 42)
    simulate(compile_c([tests/'math.c']), -370010)
    simulate(compile_c([tests/'bytes.c']), -47)
    simulate(compile_c([tests/'calls.c']), 873)
    if not (doom/'m_bbox.c').is_file():
        raise SystemExit('Missing DoomGeneric checkout. See PROJECT_STATE.md for setup.')
    simulate(compile_c([tests/'box.c', doom/'m_bbox.c'], [doom]), 42)
    simulate(compile_c([tests/'fixed.c', doom/'m_fixed.c'], [doom]), 0)
    wide_arithmetic(compile_c)
    simulate(compile_c([tests/'link.c', tests/'link_other.c']), 42)
    simulate(compile_c([tests/'random.c', doom/'m_random.c'], [doom]), 0)
    for files, error in [(['link.c'], 'undefined symbols'),
                         (['link_other.c']*2, 'duplicate definition')]:
        try:
            compile_c([tests/f for f in files]).link()
        except ValueError as exc:
            if error not in str(exc):
                raise
        else:
            raise AssertionError(error)
    simulate(compile_c([tests/'abi.c']), 42)
    simulate(compile_c([tests/'event.c', doom/'d_event.c'], [doom]), 42)
    simulate(compile_c([tests/'flow.c', doom/'d_mode.c'], [doom]), 42)
    simulate(compile_c([tests/'float.c']), 42)
    simulate(compile_c([tests/'fp_lower.c']), 24)
    simulate(compile_c([tests/'args.c', doom/'m_argv.c'], [doom]), 42)


with TemporaryDirectory() as directory:
    work = Path(directory)
    run(['iverilog','-g2012','-s','tb32','-o',work/'sim','rtl/alu.sv',
         'rtl/register_file.sv','pyro32/pyro32.sv','pyro32/tb.sv'], cwd=ROOT, check=True)
    instructions()
    tests = ROOT/'pyro32/tests'
    doom = ROOT/'external/doomgeneric/doomgeneric'
    optimizer_cases()
    for level in (0, DEFAULT_OPT, len(LEVELS)-1):
        print('C regression level', level, flush=True)
        c_tests(partial(compile_c, opt=level))
    run(['clang', '-O2', tests/'fp_vectors.c', '-o', work/'fp_vectors'], check=True)
    run([work/'fp_vectors'], check=True)
