"""Differential test: pyro32emu against the unmodified RTL in Icarus.

Every program runs in the emulator and in emu/trace_tb.sv. The two per-cycle
traces (PC, instruction, R1-R7 before each instruction, every bus read and
write, final status) must be identical. Programs that halt are also run on
pyro32/tb.sv, whose result and cycle count must match the emulator's.

    python3 emu/difftest.py [--fuzz N] [--seed S]
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import random
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'pyro32'))
from isa import OPS, Program, encode  # noqa: E402
from cc import compile_c  # noqa: E402

M32 = 0xffffffff
EDGES = [0, 1, 2, 3, 31, 32, 33, 0x7fffffff, 0x80000000, 0x80000001, M32, M32-1,
         -13 & M32, 0x12345678, 0xdeadbeef, 0xffff, 0x10000, 0xffff0000]
RTYPE = 'ADD SUB MUL DIV AND OR XOR SHL SHR SAR SLT SLTU SDIV REM SREM MULH'.split()
DIVS = {'DIV', 'SDIV', 'REM', 'SREM'}
LOADS = ['LOAD', 'LB', 'LBU', 'LH', 'LHU']
STORES = ['STORE', 'SB', 'SH']


def const(p, reg, n):
    n &= M32
    p.const(reg, n - (1 << 32) if n >> 31 else n)


def raw(op, d=0, a=0, b=0, low=0):
    """Encode without isa.encode's assembler checks, to reach every bit pattern."""
    return op << 26 | d << 23 | a << 20 | b << 17 | (low & 0x1ffff)


# ---- directed programs ----

def alu_matrix():
    p = Program()
    for x in EDGES:
        const(p, 1, x)
        for y in EDGES:
            const(p, 2, y)
            for op in RTYPE:
                if not (op in DIVS and y == 0):
                    p.emit(op, 3, 1, 2)
    p.emit('HALT', 3)
    return p


def immediates():
    p = Program()
    imms = [0, 1, -1, 2047, 4095, 4096, (1 << 19) - 1, -(1 << 19), 12345, -12345]
    for n in imms:
        p.emit('LI', 1, imm=n)
        p.emit('LUI', 2, imm=n)
        for base in [0, 0x7fffffff, 0x80000000, M32]:
            const(p, 3, base)
            p.emit('ADDI', 4, 3, imm=n)
    for n in EDGES:  # const() exercises LUI+ADDI pairs at the sign boundary
        const(p, 5, n)
    p.emit('LI', 0, imm=7)  # writes to R0 are discarded
    p.emit('ADD', 1, 0, 0)
    p.emit('HALT', 1)
    return p


def memory():
    p = Program()
    const(p, 1, 0x1000)
    const(p, 2, 0x89abcdef)
    for off in (0, 4, 8, 12):
        p.emit('STORE', 2, 1, imm=off)
    for lane in range(4):  # every byte lane
        p.emit('LI', 3, imm=0x80 + lane)
        p.emit('SB', 3, 1, imm=4 + lane)
    for off in (8, 10):  # both halfword lanes
        p.emit('LI', 3, imm=-0x7ffe + off)
        p.emit('SH', 3, 1, imm=off)
    for off in range(16):
        for op in LOADS:
            if not (op == 'LOAD' and off % 4) and not (op in ('LH', 'LHU') and off % 2):
                p.emit(op, 4, 1, imm=off)
    const(p, 5, 0x2000)
    p.emit('STORE', 2, 5, imm=-4)  # negative offsets
    p.emit('LB', 4, 5, imm=-1)
    const(p, 5, 0xfffc)  # top word of RAM
    p.emit('STORE', 2, 5)
    p.emit('LHU', 4, 5, imm=2)
    p.emit('LOAD', 4, 1, imm=4)
    p.emit('HALT', 4)
    return p


def control():
    p = Program()
    p.emit('LI', 1, imm=3)
    p.emit('LI', 2, imm=0)
    p.label('loop')  # backward taken BNE, then fallthrough
    p.emit('ADDI', 2, 2, imm=5)
    p.emit('ADDI', 1, 1, imm=-1)
    p.jump('BNE', 'loop', 1, 0)
    p.jump('BEQ', 'skip', 1, 2)  # not taken
    p.jump('BEQ', 'skip', 1, 0)  # taken forward
    p.emit('HALT', 0)
    p.label('skip')
    p.jump('CALL', 'f')
    p.jump('JMP', 'past')
    p.label('f')
    p.emit('ADDI', 2, 2, imm=100)
    p.emit('JR', a=7)
    p.label('past')
    p.emit('LI', 3, imm=(len(p.words) + 5) * 4)  # address of the ADDI below
    p.emit('CALLR', a=3)  # indirect call
    p.emit('ADD', 7, 0, 3)
    p.emit('CALLR', a=7)  # target read before R7 is overwritten
    p.emit('HALT', 2)
    p.emit('ADDI', 2, 2, imm=1000)
    p.emit('JR', a=7)
    return p


def stop_cases():
    """Programs that end in each fault, bus error, fetch error and timeout."""
    def prog(*words, setup=()):
        p = Program()
        for reg, n in setup:
            const(p, reg, n)
        p.words += words
        p.emit('HALT', 1)
        return p
    o = OPS.index
    cases = {f'illegal_{n}': prog(raw(n, 1, 2, 3, 0x1234)) for n in (34, 47, 63)}
    for off in (1, 2, 3):
        cases[f'jr_align_{off}'] = prog(encode('JR', a=1), setup=[(1, 0x40 + off)])
        cases[f'callr_align_{off}'] = prog(encode('CALLR', a=1), setup=[(1, 0x40 + off)])
        cases[f'load_align_{off}'] = prog(encode('LOAD', 2, 1, imm=off), setup=[(1, 0x100)])
        cases[f'store_align_{off}'] = prog(encode('STORE', 2, 1, imm=off), setup=[(1, 0x100)])
    for op in ('LH', 'LHU', 'SH'):
        cases[f'{op}_align'] = prog(encode(op, 2, 1, imm=3), setup=[(1, 0x100)])
    for op in sorted(DIVS):
        cases[f'{op}_zero_r0'] = prog(encode(op, 2, 1, 0), setup=[(1, 5)])
        cases[f'{op}_zero_reg'] = prog(encode(op, 2, 1, 3), setup=[(1, 5)])
    for op, addr in [('LOAD', 0x10000), ('STORE', M32 - 3), ('SB', 0x10000),
                     ('LB', M32), ('LHU', 0x7ffffffe)]:
        cases[f'bus_{op}'] = prog(encode(op, 2, 1), setup=[(1, addr)])
    cases['fetch_jmp'] = prog(o('JMP') << 26 | 1000)
    cases['fetch_jr'] = prog(encode('JR', a=1), setup=[(1, 0x40000)])
    cases['fetch_end'] = Program()
    cases['fetch_end'].emit('LI', 1, imm=1)
    loop = Program()
    loop.label('l')
    loop.jump('JMP', 'l')
    cases['timeout'] = loop
    return cases


# ---- random programs ----

def random_program(rng):
    p = Program()
    for reg in range(1, 8):
        const(p, reg, rng.choice(EDGES) if rng.random() < 0.5 else rng.getrandbits(32))
    const(p, 6, rng.randrange(0x100, 0xff00, 4))  # R6: RAM base for loads/stores
    for off in range(-64, 64, 4):  # random data where most loads land
        p.emit('STORE', (off // 4) % 5 + 1 if off % 3 else 7, 6, imm=off)
    start, n = len(p.words), rng.randrange(20, 200)
    o = OPS.index
    for i in range(n):
        d = rng.randrange(8)
        if d == 6 and rng.random() < 0.9:
            d = 5
        a, b = rng.randrange(8), rng.randrange(1, 8)
        k = rng.random()
        if k < 0.45:
            op = rng.choice(RTYPE)
            # Low immediate bits are don't-cares for register ops.
            w = raw(o(op), d, a, b, rng.getrandbits(17) if rng.random() < 0.2 else 0)
        elif k < 0.60:
            op = rng.choice(['LI', 'ADDI', 'LUI'])
            imm = rng.choice([rng.randrange(-64, 64), rng.getrandbits(20)])
            w = raw(o(op), d, a, imm >> 17 & 7, imm)
        elif k < 0.80:
            op = rng.choice(LOADS + STORES)
            imm = rng.randrange(-64, 64) if rng.random() < 0.95 else rng.getrandbits(20)
            if rng.random() < 0.9:  # mostly aligned, so programs run past their first access
                imm &= -4 if op in ('LOAD', 'STORE') else -2 if op in ('LH', 'LHU', 'SH') else -1
            base = 6 if rng.random() < 0.9 else a
            w = raw(o(op), d, base, imm >> 17 & 7, imm)
        elif k < 0.92:
            op = rng.choice(['BEQ', 'BNE'])
            imm = rng.randrange(-8, 12)
            w = raw(o(op), d, a, imm >> 17 & 7, imm)
        elif k < 0.97:
            op = rng.choice(['JMP', 'CALL'])
            w = o(op) << 26 | (start + rng.randrange(n + 2))
        elif k < 0.985:
            w = raw(o(rng.choice(['JR', 'CALLR'])), d, rng.choice([7, a]))
        elif k < 0.995:
            w = raw(o('HALT'), d)
        else:
            w = rng.getrandbits(32)
        p.words.append(w)
    p.emit('HALT', rng.randrange(8))
    return p


# ---- running and comparing ----

def disasm(w):
    op = w >> 26
    name = OPS[op] if op < len(OPS) else f'op{op}'
    imm = (w & 0xfffff) - ((w & 0x80000) << 1)
    return f'{name} rd={w >> 23 & 7} ra={w >> 20 & 7} rb={w >> 17 & 7} imm={imm}'


def check(tool, work, name, p, limit=100000, zero=False, expect=None):
    image = work/f'{name}.hex'
    p.save(image)
    data = image.with_suffix('.data.hex')
    count = (len(p.data)+3)//4
    emu_trace, rtl_trace = work/f'{name}.emu', work/f'{name}.rtl'
    emu = subprocess.run([tool['emu'], '--max-cycles', str(limit), '--trace', emu_trace, '--data', f'{data}@0', image],
                         capture_output=True, text=True)
    subprocess.run(['vvp', '-n', tool['trace_tb'], f'+image={image}', f'+trace={rtl_trace}',
                    f'+words={len(p.words)}', f'+limit={limit}', f'+data={count}', f'+init={data}'] + ['+zero'] * zero,
                   capture_output=True, check=True)
    a, b = emu_trace.read_text().splitlines(), rtl_trace.read_text().splitlines()
    for i, (x, y) in enumerate(zip(a + [''], b + [''])):
        if x != y:
            ctx = f'\n  prev {a[i-1]}' if i else ''
            words = x.split() or y.split()
            info = disasm(int(words[1], 16)) if len(words) > 8 else ''
            return f'{name}: traces differ at cycle {i} ({info}){ctx}\n  emu  {x}\n  rtl  {y}'
    status = a[-1].split()[0]
    if expect is not None and a[-1].split()[:2] != ['HALT', f'{expect & M32:08x}']:
        return f'{name}: expected HALT {expect & M32:08x}, got {a[-1]}'
    if status == 'HALT' and not zero:  # cross-check against the official bench
        result = int(a[-1].split()[1], 16)
        (work/name).mkdir()
        p.save(work/name/'image.hex')
        tb = subprocess.run(['vvp', '-n', tool['tb'], f'+words={len(p.words)}',
                             f'+data={count}', f'+expect={result:x}'], cwd=work/name, capture_output=True, text=True)
        line = next((s for s in tb.stdout.splitlines() if s.startswith('result=')), tb.stdout)
        if line != emu.stdout.strip():
            return f'{name}: pyro32/tb.sv says {line!r}, emulator says {emu.stdout.strip()!r}'
    return None, status, len(a) - 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--fuzz', type=int, default=400, help='random programs (default 400)')
    ap.add_argument('--seed', type=int, default=1)
    args = ap.parse_args()
    doom = ROOT/'external/doomgeneric/doomgeneric'
    if not (doom/'m_bbox.c').is_file():
        raise SystemExit('Missing DoomGeneric checkout. See PROJECT_STATE.md for setup.')

    with TemporaryDirectory() as directory:
        work = Path(directory)
        tool = {k: work/k for k in ('emu', 'device_test', 'trace_tb', 'tb')}
        cflags = ['clang', '-std=c11', '-O2', '-Wall', '-Wextra', '-Wpedantic', '-Werror']
        emu_dir, rtl = ROOT/'emu', ['rtl/alu.sv', 'rtl/register_file.sv', 'pyro32/pyro32.sv']
        subprocess.run(cflags + ['-o', tool['emu'], emu_dir/'pyro32.c', emu_dir/'main.c'], check=True)
        subprocess.run(cflags + ['-o', tool['device_test'], emu_dir/'pyro32.c',
                                 emu_dir/'device_test.c'], check=True)
        for top, bench in [('trace_tb', 'emu/trace_tb.sv'), ('tb32', 'pyro32/tb.sv')]:
            subprocess.run(['iverilog', '-g2012', '-s', top, '-o', tool[top.replace('32', '')],
                            *rtl, bench], cwd=ROOT, check=True)
        device = subprocess.run([tool['device_test']], capture_output=True, text=True)
        print((device.stdout + device.stderr).strip())

        tests = ROOT/'pyro32/tests'
        jobs = [('c_math', compile_c([tests/'math.c']), {'expect': -370010}),
                ('c_bytes', compile_c([tests/'bytes.c']), {'expect': -47}),
                ('c_calls', compile_c([tests/'calls.c']), {'expect': 873}),
                ('c_box', compile_c([tests/'box.c', doom/'m_bbox.c'], [doom]), {'expect': 42}),
                ('c_link', compile_c([tests/'link.c', tests/'link_other.c']), {'expect': 42}),
                ('c_phi', compile_c([tests/'phi_align.c']), {'expect': 42}),
                ('c_volatile', compile_c([tests/'volatile.c']), {'expect': 42}),
                ('c_literal', compile_c([tests/'literal.c']), {'expect': 42}),
                ('c_abi', compile_c([tests/'abi.c']), {'expect': 42}),
                ('alu_matrix', alu_matrix(), {}), ('immediates', immediates(), {}),
                ('memory', memory(), {}), ('control', control(), {'expect': 2115})]
        jobs += [(k, p, {'limit': 1000}) for k, p in stop_cases().items()]
        rng = random.Random(args.seed)
        jobs += [(f'fuzz{i}', random_program(rng), {'limit': 2000, 'zero': True})
                 for i in range(args.fuzz)]

        with ThreadPoolExecutor(os.cpu_count()) as pool:
            results = list(pool.map(lambda j: (j[0], check(tool, work, j[0], j[1], **j[2])), jobs))
        failures = [r for _, r in results if isinstance(r, str)]
        if device.returncode:
            failures.append('device_test')
        stats, cycles = {}, 0
        for name, r in results:
            if not isinstance(r, str):
                stats[r[1]] = stats.get(r[1], 0) + 1
                cycles += r[2]
        for f in failures:
            print('FAIL', f)
        print(f'{len(jobs) - len(failures)}/{len(jobs)} programs match RTL, '
              f'{cycles} cycles compared; endings: {dict(sorted(stats.items()))}')
        sys.exit(1 if failures else 0)


if __name__ == '__main__':
    main()
