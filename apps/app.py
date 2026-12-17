"""Build a directory of C sources or compare the supplied examples with host C."""
import argparse
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(ROOT/'pyro32'))
from cc import compile_c
from opt import DEFAULT_OPT, LEVELS

OUT = ROOT/'build/apps'
RUN = ROOT/'emu/pyro32-run'


def build(folder, level):
    sources = sorted(folder.glob('*.c'))
    if not sources:
        raise ValueError(f'No C files in {folder}')
    image = compile_c(sources, [folder], full=True, opt=level)
    path = OUT/f'O{level}'/(folder.name+'.hex')
    save(image, path)
    return path, len(image.words)*4, len(image.data)


def save(image, path):
    path.parent.mkdir(parents=True, exist_ok=True)
    image.save(path)
    symbols = [('code', i*4, name) for name,i in image.labels.items()
               if ':' not in name and not name.startswith('.')]
    symbols.extend(('data', i, name) for name,i in image.globals.items())
    path.with_suffix('.map').write_text(''.join(
        f'{bus} {addr:08x} {name}\n' for bus,addr,name in sorted(symbols)))


def execute(command, work):
    work.mkdir()
    r = subprocess.run(command, cwd=work, capture_output=True, timeout=30)
    if r.returncode:
        raise RuntimeError(f'{command} exited {r.returncode}: {r.stderr.decode()}')
    files = {p.relative_to(work):p.read_bytes() for p in work.rglob('*') if p.is_file()}
    return (r.stdout, files), r.stderr.decode()


def test(folder):
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        host = root/'host'
        subprocess.run(['clang','-std=c11','-O2','-Wall','-Werror','-I',folder,
                        *sorted(folder.glob('*.c')), '-o',host], check=True)
        expected, _ = execute([host], root/'reference')
        for level in (0, DEFAULT_OPT):
            path, code, data = build(folder, level)
            actual, log = execute([RUN,'--debug','--strict-uninit','--max-cycles','50000000',
                                   '--data-dir','.',path], root/f'O{level}')
            done = re.search(r'pyro: halted with status 0 after (\d+) cycles', log)
            if not done or actual != expected:
                raise RuntimeError(f'{path}: output or halt mismatch {actual[0]!r} vs {expected[0]!r}\n{log}')
            print(f'{folder.name:9} O{level} {code:6} {data:6} {int(done[1]):10}  {actual[0].decode().strip()}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--test', action='store_true')
    action.add_argument('--build', type=Path, metavar='DIR')
    parser.add_argument('-O', type=int, choices=range(len(LEVELS)), default=DEFAULT_OPT)
    args = parser.parse_args()
    if args.test:
        subprocess.run(['make','-s','-C',ROOT/'emu','pyro32-run'], check=True)
        print('app       opt   code   data     cycles  output')
        for name in ('records','text','heap','matrix','files'):
            test(HERE/name)
    else:
        print(build(args.build.resolve(), args.O)[0])
