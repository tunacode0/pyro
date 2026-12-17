"""Compile a C file or directory into a native Pyro-32 application."""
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


def build(source, level=DEFAULT_OPT, path=None, env=()):
    folder = source if source.is_dir() else source.parent
    sources = sorted(folder.glob('*.c')) if source.is_dir() else [source]
    if not sources:
        raise ValueError(f'No C files in {folder}')
    path = path or OUT/f'O{level}'/((source.name if source.is_dir() else source.stem)+'.hex')
    if path.suffix != '.hex':
        raise ValueError('Output must end in .hex')
    with TemporaryDirectory() as tmp:
        if env:
            entries = {}
            for pair in env:
                key, sep, value = pair.partition('=')
                if not key or not sep or chr(0) in pair:
                    raise ValueError('Expected NAME=value')
                entries[key] = pair
            # Encode every byte so even quotes and newlines remain literal data.
            strings = ['"' + ''.join(f'\\{b:03o}' for b in entry.encode()) + '"'
                       for entry in entries.values()]
            table = Path(tmp)/'environment.c'
            table.write_text('char *pyro_environment[] = {' + ','.join(strings) + ',0};')
            sources.append(table)
        image = compile_c(sources, [folder], full=True, opt=level)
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


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('-O', type=int, choices=range(len(LEVELS)), default=DEFAULT_OPT)
    parser.add_argument('-o', type=Path)
    parser.add_argument('--env', action='append', default=[], metavar='NAME=value')
    parser.add_argument('--run', action='store_true')
    parser.add_argument('--data-dir', type=Path)
    args = parser.parse_args()
    try:
        image, code, data = build(args.source.resolve(), args.O, args.o, args.env)
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        parser.error(str(getattr(exc, 'stderr', None) or exc))
    print(f'{image} ({code} code bytes, {data} data bytes)', file=sys.stderr)
    if args.run:
        subprocess.run(['make','-s','-C',ROOT/'emu','pyro32-run'], check=True)
        storage = ['--data-dir', args.data_dir] if args.data_dir else []
        sys.exit(subprocess.run([RUN, '--strict-uninit', *storage, image]).returncode)
