"""pyro-as and C/assembly ABI checks.

    scripts/offline.sh run python3 sdk/tests/asm_check.py

1. encodings of every instruction and pseudo-instruction against isa.encode
2. the Python disassembler against the emulator's own (emu/debug.c), 20,000 words
3. disassemble -> assemble round trip of 20,000 canonical words
4. error reporting with file:line
5. selftest.s: all 34 instructions and every directive, on the emulator and
   cycle by cycle against the RTL (emu/difftest.py's benches)
6. C <-> assembly interop at O0 and O9 with --strict-uninit --debug
7. symbol scoping across units, .S preprocessing, SDK header constants
8. reproducible builds, the CLI and the original pyro.py interface
"""
import json
import os
from pathlib import Path
import random
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
SDK = HERE.parent
ROOT = SDK.parent
sys.path.insert(0, str(SDK))
sys.path.insert(0, str(ROOT/'pyro32'))
sys.path.insert(0, str(ROOT/'emu'))
import asm  # noqa: E402
from isa import OPS, Program, encode  # noqa: E402
import pyro  # noqa: E402

failures = []


def check(name, ok, detail=''):
    print(f'{"ok  " if ok else "FAIL"} {name}', flush=True)
    if not ok:
        print(f'     {str(detail)[:600]}')
        failures.append(name)
    return ok


def assemble(text, raw=True):
    p = Program()
    asm.Unit(p, text, 'test.s', raw).assemble()
    return p


def words(text):
    p = assemble(text)
    p.link()
    return p.words


def encodings():
    cases = [
        ('li r1, -5', [encode('LI', 1, imm=-5)]),
        ('li r2, 524287', [encode('LI', 2, imm=524287)]),
        ('li r2, -524288', [encode('LI', 2, imm=-524288)]),
        ('li r3, 0x12345678', [encode('LUI', 3, imm=0x12345), encode('ADDI', 3, 3, imm=0x678)]),
        ('li r3, 0xfffff800', [encode('LI', 3, imm=-2048)]),
        ('li r3, 0x80000000', [encode('LUI', 3, imm=-0x80000), encode('ADDI', 3, 3, imm=0)]),
        ('lui r4, 0xfffff', [encode('LUI', 4, imm=-1)]),
        ('addi sp, sp, -16', [encode('ADDI', 6, 6, imm=-16)]),
        ('load r1, 8(sp)', [encode('LOAD', 1, 6, imm=8)]),
        ('store lr, 0(sp)', [encode('STORE', 7, 6)]),
        ('sb r2, -1(r3)', [encode('SB', 2, 3, imm=-1)]),
        ('lhu r2, (r3)', [encode('LHU', 2, 3)]),
        ('jr lr', [encode('JR', a=7)]),
        ('callr r3', [encode('CALLR', a=3)]),
        ('halt r1', [encode('HALT', 1)]),
        ('mov r1, r2', [encode('ADDI', 1, 2)]),
        ('neg r1, r2', [encode('SUB', 1, 0, 2)]),
        ('nop', [encode('ADD')]),
        ('ret', [encode('JR', a=7)]),
        ('enter 32', [encode('ADDI', 6, 6, imm=-32), encode('STORE', 7, 6)]),
        ('leave 32', [encode('LOAD', 7, 6), encode('ADDI', 6, 6, imm=32), encode('JR', a=7)]),
        ('x: beq r1, r2, x', [encode('BEQ', 1, 2, imm=-1)]),
        ('beqz r5, y\ny: nop', [encode('BEQ', 5, 0, imm=0), encode('ADD')]),
        ('jmp 0x40', [encode('JMP') | 0x10]),
        ('call 00000040', [encode('CALL') | 0x10]),
        ('.equ N, 3 * 4 + 1\nli r1, N << 2', [encode('LI', 1, imm=52)]),
        ("li r1, 'A'", [encode('LI', 1, imm=65)]),
        ('li r1, -7 / 2  // C division truncates', [encode('LI', 1, imm=-3)]),
        ('li r1, -7 % 2', [encode('LI', 1, imm=-1)]),
        ('li r1, 0xf0000000u', [encode('LUI', 1, imm=-0x10000), encode('ADDI', 1, 1, imm=0)]),
    ]
    for op in sorted(asm.R3):
        cases.append((f'{op.lower()} r1, r2, r3', [encode(op, 1, 2, 3)]))
    bad = [(src, want, words(src)) for src, want in cases if words(src) != want]
    check(f'encodings: {len(cases)} instructions and pseudo-instructions match isa.encode', not bad, bad[:3])


def disassembler(work):
    ref = work/'disasm_ref.exe'
    subprocess.run([pyro.clang(), '-std=c11', '-O1', '-I', ROOT/'emu', '-o', ref, HERE/'asm/disasm_ref.c',
                    ROOT/'emu/debug.c', ROOT/'emu/pyro32.c'], check=True)
    rng = random.Random(7)
    sample = [(4 * rng.randrange(1 << 18), rng.getrandbits(32)) for _ in range(20000)]
    sample += [(0x100, op << 26 | rng.getrandbits(26)) for op in range(64)]
    c = subprocess.run([ref], input=''.join(f'{pc:x} {w:x}\n' for pc, w in sample),
                       capture_output=True, text=True, check=True).stdout.splitlines()
    py = [asm.disasm(w, pc) for pc, w in sample]
    diff = [(s, a, b) for s, a, b in zip(sample, c, py) if a != b]
    check(f'disassembler: identical to emu/debug.c pyro_disasm on {len(sample)} words', not diff and len(c) == len(py),
          diff[:3])

    canon = []
    while len(canon) < 20000:
        w = rng.randrange(len(OPS)) << 26 | rng.getrandbits(26)
        if not asm.canonical(w):
            # clear the fields the instruction does not use
            name = OPS[w >> 26]
            keep = {'LI': 7 << 23 | 0xfffff, 'LUI': 7 << 23 | 0xfffff, 'JR': 7 << 20, 'CALLR': 7 << 20,
                    'HALT': 7 << 23}.get(name, 0x1ff << 17 if name in asm.R3 else 0x03ffffff)
            w = w & ~0x03ffffff | w & keep
        if OPS[w >> 26] in ('BEQ', 'BNE'):
            # keep targets inside the 32-bit address space for the text form
            pass
        canon.append(w)
    text = '\n'.join(asm.disasm(w, 4 * i) for i, w in enumerate(canon))
    try:
        got = words(text)
    except asm.AsmError as e:
        got = str(e)
    bad = [(i, f'{a:08x}', f'{b:08x}', asm.disasm(a, 4 * i)) for i, (a, b) in enumerate(zip(canon, got))
           if a != b] if isinstance(got, list) else got
    check(f'round trip: assembling the disassembly of {len(canon)} canonical words gives them back',
          isinstance(got, list) and not bad and len(got) == len(canon), bad[:3] if isinstance(bad, list) else bad)


def errors():
    cases = [
        ('nop\nadd r1, r2', 'test.s:2: add takes 3 operands'),
        ('li r9, 1', 'test.s:1: expected a register'),
        ('addi r1, r1, 600000', 'test.s:1: immediate 600000 outside'),
        ('frob r1', 'test.s:1: unknown instruction frob'),
        ('a: nop\na: nop', 'test.s:2: duplicate symbol a'),
        ('.data\n.byte 1\n.word 2', 'test.s:3: misaligned .word'),
        ('.data\nadd r1, r2, r3', 'test.s:2: instruction outside .text'),
        ('enter 20', 'test.s:1: frame size 20 must be a positive multiple of 16'),
        ('li r1, nosuch', 'test.s:1: not a constant expression'),
        ('.data\n.ascii abc', 'test.s:2: expected a string'),
        ('.bogus 1', 'test.s:1: unknown directive .bogus'),
        ('li r1, 1 / 0', 'test.s:1: division by zero'),
    ]
    bad = []
    for src, want in cases:
        try:
            assemble(src)
            bad.append((src, 'no error'))
        except asm.AsmError as e:
            if not str(e).startswith(want):
                bad.append((src, str(e)))
    try:
        p = assemble('call missing')
        p.link()
        bad.append(('undefined', 'no error'))
    except ValueError as e:
        if 'undefined symbols: missing' not in str(e):
            bad.append(('undefined', str(e)))
    check(f'errors: {len(cases) + 1} malformed sources rejected with file:line and a reason', not bad, bad)


def rtl_tools(work):
    import difftest
    tool = {k: work/k for k in ('emu', 'trace_tb', 'tb')}
    subprocess.run([pyro.clang(), '-std=c11', '-O2', '-o', tool['emu'], ROOT/'emu/pyro32.c', ROOT/'emu/main.c'], check=True)
    rtl = ['rtl/alu.sv', 'rtl/register_file.sv', 'pyro32/pyro32.sv']
    for top, bench in [('trace_tb', 'emu/trace_tb.sv'), ('tb32', 'pyro32/tb.sv')]:
        subprocess.run(['iverilog', '-g2012', '-s', top, '-o', tool[top.replace('32', '')], *rtl, bench],
                       cwd=ROOT, check=True)
    return difftest, tool


def selftest(work):
    p = asm.assemble_raw(HERE/'asm/selftest.s')
    image = work/'selftest.hex'
    pyro.save(p, image)
    r = subprocess.run([pyro.find_runner(), '--strict-uninit', image], capture_output=True, text=True)
    check('selftest.s: every instruction and directive checks out on the emulator (status 0)',
          r.returncode == 0 and 'halted with status 0' in r.stderr, r.stderr[-400:])
    if not all(shutil.which(tool) for tool in ('iverilog','vvp')):
        if os.environ.get('PYRO_REQUIRE_RTL') == '1':
            check('selftest.s on the RTL: requires iverilog and vvp on PATH', False)
        else:
            print('skip selftest.s RTL comparison (iverilog/vvp unavailable)')
        return
    difftest, tool = rtl_tools(work)
    result = difftest.check(tool, work, 'selftest_rtl', asm.assemble_raw(HERE/'asm/selftest.s'), expect=0)
    ok = isinstance(result, tuple) and result[0] is None
    check(f'selftest.s: identical to the RTL cycle by cycle, and tb.sv agrees '
          f'({result[2] if ok else "?"} cycles)', ok, result)


EXPECT_INTEROP = '''add3 60
sum 15
apply 45
mul64 fe4eceeb0400ac7b
add64 0000000400000000
sum7 28
asm: counter 8, c_value 42
table 300 6
get_c 201
live 235
aggregate 5 12 3 5
'''


def interop(work):
    assert (-123456789 * 987654321) & (2**64 - 1) == 0xfe4eceeb0400ac7b
    for level in (0, pyro.DEFAULT_OPT):
        image = pyro.build(HERE/'interop', level, work/f'interop{level}.hex')[0]
        r = subprocess.run([pyro.find_runner(), '--strict-uninit', '--debug', image], capture_output=True, text=True)
        check(f'interop O{level}: C calls assembly and back (callbacks, globals, 64-bit, stack and '
              f'variadic arguments, relocated data, clobbered registers)',
              r.stdout == EXPECT_INTEROP and r.returncode == 8, (r.stdout, r.stderr[-300:]))


def scoping_and_headers(work):
    d = work/'scope'
    d.mkdir()
    (d/'a.s').write_text('        .global one\none:    j .x\n.x:     li r1, 1\n        ret\n'
                         'helper: li r1, 100\n        ret\n')
    (d/'b.s').write_text('        .global two\ntwo:    j .x\n.x:     li r1, 2\n        ret\n'
                         'helper: li r1, 200\n        ret\n')
    (d/'main.c').write_text('int one(void); int two(void);\nint main(void) { return one() * 10 + two(); }\n')
    image = pyro.build(d, pyro.DEFAULT_OPT, work/'scope.hex')[0]
    r = subprocess.run([pyro.find_runner(), image], capture_output=True, text=True)
    check('scoping: local labels in two units do not collide; .global exports', r.returncode == 12, r.stderr)

    (d/'c.s').write_text('        .global one\none: ret\n')
    try:
        pyro.build(d, pyro.DEFAULT_OPT, work/'dup.hex')
        dup = 'no error'
    except ValueError as e:
        dup = str(e)
    check('scoping: a second global definition is an error', 'duplicate symbol one' in dup, dup)

    s = work/'pre'
    s.mkdir()
    (s/'tx.S').write_text('#include <pyro/platform.h>\n#define CHAR(c) li r2, c\n        .global put_x\n'
                          'put_x:  li r3, PYRO_MMIO\n        CHAR(\'x\')\n        store r2, PYRO_TX(r3)\n'
                          '        ret\n')
    (s/'main.c').write_text('void put_x(void);\nint main(void) { put_x(); put_x(); return 0; }\n')
    image = pyro.build(s, pyro.DEFAULT_OPT, work/'pre.hex')[0]
    r = subprocess.run([pyro.find_runner(), image], capture_output=True, text=True)
    check('.S: C preprocessor macros and <pyro/platform.h> constants in assembly', r.stdout == 'xx', r)

    c = dict(re.findall(r'#define (PYRO_\w+)\s+(0x[0-9a-f]+)u?', (ROOT/'pyro32/include/pyro_platform.h').read_text()))
    a = dict(re.findall(r'#define (PYRO_\w+)\s+(0x[0-9a-f]+)', (SDK/'include/pyro/platform.h').read_text()))
    diff = {k: (c.get(k), v) for k, v in a.items() if int(c.get(k, '-1'), 0) != int(v, 0)}
    check(f'<pyro/platform.h>: the {len(a)} assembly constants equal pyro_platform.h', not diff and a, diff)


def tools(work):
    a, b = work/'r1/interop.hex', work/'r2/interop.hex'
    for folder, image in [('copy one', a), ('copy two', b)]:
        local = work/folder
        shutil.copytree(HERE/'interop', local)
        (local/'location.c').write_text('const char build_file[] = __FILE__;\n')
        (local/'location.S').write_text('.data\n.global asm_file\nasm_file: .asciz __FILE__\n')
        pyro.build(local, pyro.DEFAULT_OPT, image)
    same = all((a.with_suffix(s).read_bytes() == b.with_suffix(s).read_bytes())
               for s in ('.hex', '.data.hex', '.map', '.manifest.json'))
    m = json.loads(a.with_suffix('.manifest.json').read_text())
    check('reproducible: two builds give identical image, data, map and manifest', same)
    import hashlib
    check('manifest: sizes and SHA-256 of both images, sources, toolchain fingerprint',
          m['code_sha256'] == hashlib.sha256(a.read_bytes()).hexdigest() and
          m['data_sha256'] == hashlib.sha256(a.with_suffix('.data.hex').read_bytes()).hexdigest() and
          m['sources'] == ['interop.s', 'location.S', 'location.c', 'main.c'] and m['toolchain']['sources_sha256'], m)

    cli = [sys.executable, SDK/'pyro.py']
    app = work/'newapp'
    r1 = subprocess.run([*cli, 'new', app, '--asm'], capture_output=True, text=True)
    r2 = subprocess.run([*cli, 'run', app, '-o', work/'newapp.hex'], capture_output=True, text=True)
    check('CLI: new --asm, then run', r1.returncode == 0 and r2.stdout == 'newapp: add3(1, 2, 3) = 6\n',
          (r1.stderr, r2.stdout, r2.stderr[-300:]))
    runner = pyro.find_runner()
    staged = work/'CMake with spaces'/'Release'/runner.name
    staged.parent.mkdir(parents=True)
    shutil.copy2(runner, staged)
    for library in runner.parent.glob('*.dll'):
        shutil.copy2(library, staged.parent/library.name)
    env = dict(os.environ, PYRO_EMU_BUILD=str(staged.parent.parent))
    env.pop('PYRO_RUNNER', None)
    r = subprocess.run([*cli, 'run', work/'newapp.hex', '--', '--strict-uninit'],
                       env=env, capture_output=True, text=True)
    check('CLI: discovers a runner in the CMake Release directory', r.returncode == 0
          and r.stdout == 'newapp: add3(1, 2, 3) = 6\n', (r.stdout,r.stderr[-300:]))
    r = subprocess.run([*cli, 'disasm', work/'newapp.hex'], capture_output=True, text=True)
    check('CLI: disasm lists labels and resolves call targets',
          'add3:' in r.stdout and '<add3>' in r.stdout and 'main:' in r.stdout, r.stdout[:300])
    r = subprocess.run([*cli, 'as', HERE/'asm/selftest.s', '-o', work/'st.hex'], capture_output=True, text=True)
    r2 = subprocess.run([pyro.find_runner(), work/'st.hex'], capture_output=True, text=True)
    check('CLI: as builds a standalone image', r.returncode == 0 and r2.returncode == 0, (r.stderr, r2.stderr))
    r = subprocess.run([*cli, ROOT/'apps/records', '-o', work/'legacy.hex', '--run'], capture_output=True, text=True)
    check('CLI: the original "pyro.py SOURCE --run" form still works', r.returncode == 0 and r.stdout, r.stderr[-300:])


def main():
    with TemporaryDirectory() as tmp:
        work = Path(tmp)
        encodings()
        disassembler(work)
        errors()
        selftest(work)
        interop(work)
        scoping_and_headers(work)
        tools(work)
    print(f'{len(failures)} failed' if failures else 'all assembler and ABI checks passed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
