"""Build and run every SDK example at O0 and O9 and compare with its expected output.

    scripts/offline.sh run python3 sdk/tests/examples_check.py
"""
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
SDK = HERE.parent
sys.path.insert(0, str(SDK))
import pyro  # noqa: E402

EXAMPLES = {
    'search': ([], 'sorted 11 records and verified every search\n'),
    'hello': ([], 'Hello, Pyro-32!\n'),
    'asm_hello': ([], 'Hello from Pyro-32 assembly!\ntriangle(10) = 55\n'),
    'mixed': ([], 'crc32("The quick brown fox jumps over the lazy dog")\n  C   414fa339\n  asm 414fa339\n'
                  '4096-byte buffer: match (e45c1550)\n'),
    'graphics': (['--frame-hash'], '3 frames presented, last frame checksum 3c459c00, slept at least 1500 ms\n'),
    'input': (['--key', '0:a', '--key', '0:+up', '--key', '2:-up', '--key', '3:space', '--key', '5:escape'],
              "'a' down\nup down\n'a' up\nup up\nspace down\nspace up\nescape down\nescape up\n"),
    'files': (['--data-dir', '{data}'], 'notes.txt: 69 bytes, first 63 bytes hold 2 lines\n'
                                       'line 1: 1 squared is 1\nrenamed and removed\n'),
}
failures = []


def main():
    with TemporaryDirectory() as tmp:
        work = Path(tmp)
        for name, (args, expect) in EXAMPLES.items():
            hashes = {}
            for level in (0, pyro.DEFAULT_OPT):
                data = work/f'{name}-{level}-data'
                data.mkdir()
                image = pyro.build(SDK/'examples'/name, level, work/f'{name}-O{level}.hex')[0]
                r = subprocess.run([pyro.find_runner(), '--strict-uninit', *[a.format(data=data) for a in args], image],
                                   capture_output=True, text=True, timeout=300)
                hashes[level] = re.findall(r'^frame \d+ (\w+)$', r.stderr, re.M)
                ok = r.returncode == 0 and r.stdout == expect and not any(data.iterdir())
                print(f'{"ok  " if ok else "FAIL"} {name} O{level}', flush=True)
                if not ok:
                    print(f'     {r.stdout!r}\n     {r.stderr[-300:]}')
                    failures.append(f'{name} O{level}')
            if name == 'graphics':
                same = hashes[0] == hashes[pyro.DEFAULT_OPT] and len(hashes[0]) == 3
                print(f'{"ok  " if same else "FAIL"} graphics: identical frame hashes at O0 and O9')
                if not same:
                    failures.append('graphics hashes')
    print(f'{len(failures)} failed' if failures else 'all examples passed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
