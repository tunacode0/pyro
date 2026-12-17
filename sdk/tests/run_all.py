"""The SDK test gate (pyro.py test): assembler and ABI, examples, and the
existing host-differential libc checks.

    scripts/offline.sh run python3 sdk/pyro.py test
"""
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
SUITES = ['asm_check.py', 'examples_check.py', 'check.py', 'compiler_check.py']


def main():
    failed = []
    for suite in SUITES:
        print(f'== sdk/tests/{suite}', flush=True)
        if subprocess.run([sys.executable, HERE/suite]).returncode:
            failed.append(suite)
    print('SDK tests: ' + (f'FAILED in {", ".join(failed)}' if failed else 'all passed'))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
