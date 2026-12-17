"""Pyro SDK command line: build, run, assemble and inspect native Pyro-32 programs.

    pyro.py build SOURCE [-O N] [-o OUT.hex] [--env NAME=value]   C/.s/.S file or directory
    pyro.py run SOURCE|IMAGE.hex [--sdl] [--data-dir DIR] [--iwad WAD] [-- EMULATOR ARGS]
    pyro.py as FILE.s|FILE.S -o OUT.hex       standalone image, no C runtime, entry at 0
    pyro.py disasm IMAGE.hex [--map MAP]      symbolized listing
    pyro.py new DIR [--asm]                   start an application
    pyro.py test                              SDK test suite
    pyro.py SOURCE [-O N] [-o OUT] [--run]    original form: build, optionally run

See docs/SDK_GUIDE.md, docs/SDK_ABI.md and docs/SDK_ASSEMBLY.md.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(ROOT/'pyro32'))
sys.path.insert(0, str(HERE))
from toolchain import clang
from cc import compile_c  # noqa: E402
from opt import DEFAULT_OPT, LEVELS  # noqa: E402
import asm  # noqa: E402

VERSION = '0.2.0'
OUT = ROOT/'build/apps'
SOURCES = ('.c', '.s', '.S')
TOOLCHAIN = ['sdk/pyro.py', 'pyro32/cc.py', 'pyro32/opt.py', 'pyro32/isa.py', 'pyro32/layout.py', 'pyro32/wide.py',
             'pyro32/word_memory.py', 'sdk/asm.py', 'pyro32/toolchain.py']


def c_string(text):
    return '"' + ''.join(f'\\{byte:03o}' for byte in text.encode('utf-8')) + '"'


def build(source, level=DEFAULT_OPT, path=None, env=()):
    """Compile and link C and assembly sources (one file, or every source in a
    directory) into path; returns (path, code bytes, data bytes)."""
    source = Path(source)
    folder = source if source.is_dir() else source.parent
    sources = sorted(f for f in folder.iterdir() if f.suffix in SOURCES) if source.is_dir() else [source]
    if not sources:
        raise ValueError(f'No C or assembly files in {folder}')
    path = path or OUT/f'O{level}'/((source.name if source.is_dir() else source.stem)+'.hex')
    if path.suffix != '.hex':
        raise ValueError('Output must end in .hex')
    names = [s.name for s in sources]
    with TemporaryDirectory() as tmp:
        if env:
            entries = {}
            for pair in env:
                key, sep, _ = pair.partition('=')
                if not key or not sep or chr(0) in pair:
                    raise ValueError('Expected NAME=value')
                entries[key] = pair
            # Encode every byte so even quotes and newlines remain literal data.
            strings = [c_string(entry) for entry in entries.values()]
            table = Path(tmp)/'environment.c'
            table.write_text('char *pyro_environment[] = {' + ','.join(strings) + ',0};')
            sources.append(table)
        image = compile_c(sources, [folder, HERE/'include'], full=True, opt=level, assemble=asm.assemble_file)
    save(image, path, {'optimization': level, 'sources': names})
    return path, len(image.words)*4, len(image.data)


def toolchain():
    """Fingerprint of everything that determines the output bytes."""
    h = hashlib.sha256()
    files = TOOLCHAIN + sorted(p.relative_to(ROOT).as_posix() for p in (ROOT/'pyro32').glob('*.c')) + \
        sorted(p.relative_to(ROOT).as_posix() for root in (ROOT/'pyro32/include', HERE/'include')
               for p in root.rglob('*.h'))
    for name in files:
        h.update(name.encode() + b'\0' + (ROOT/name).read_bytes().replace(b'\r\n', b'\n'))
    try:
        version = subprocess.run([clang(), '--version'], capture_output=True, text=True).stdout.splitlines()[0]
    except (OSError, ValueError, IndexError):
        version = 'unknown'
    return {'clang': version, 'sources_sha256': h.hexdigest()}


def save(image, path, info=None):
    """Write IMAGE.hex, IMAGE.data.hex, IMAGE.map and IMAGE.manifest.json."""
    path.parent.mkdir(parents=True, exist_ok=True)
    image.save(path)
    symbols = [('code', i*4, name) for name,i in image.labels.items()
               if ':' not in name and not name.startswith('.')]
    symbols.extend(('data', i, name) for name,i in image.globals.items())
    path.with_suffix('.map').write_bytes(''.join(
        f'{bus} {addr:08x} {name}\n' for bus,addr,name in sorted(symbols)).encode('utf-8'))
    data = path.with_suffix('.data.hex')
    manifest = {
        'format': 'pyro-image-1', 'sdk': VERSION, 'abi': 'pyro32-platform-v1', 'isa': 'pyro32',
        'entry': 0, 'code_bytes': len(image.words)*4, 'data_bytes': len(image.data),
        'code_sha256': hashlib.sha256(path.read_bytes()).hexdigest(),
        'data_sha256': hashlib.sha256(data.read_bytes()).hexdigest(),
        'extensions': [], **(info or {}), 'toolchain': toolchain(),
    }
    path.with_suffix('.manifest.json').write_bytes((json.dumps(manifest, indent=1) + '\n').encode('utf-8'))


def read_map(path):
    symbols = {}
    if path and Path(path).is_file():
        for line in Path(path).read_text().splitlines():
            bus, addr, name = line.split(maxsplit=2)
            if bus == 'code':
                symbols.setdefault(int(addr, 16), name)
    return symbols


def find_runner(sdl=False):
    name = 'pyro32-sdl' if sdl else 'pyro32-run'
    name += '.exe' if os.name == 'nt' else ''
    override = os.environ.get('PYRO_SDL' if sdl else 'PYRO_RUNNER')
    if override:
        from toolchain import tool
        return Path(tool(name, 'PYRO_SDL' if sdl else 'PYRO_RUNNER'))
    build_dir = Path(os.environ.get('PYRO_EMU_BUILD', ROOT/'build/emu'))
    for folder in (build_dir, ROOT/'bin', ROOT/'build', ROOT/'emu/build', ROOT/'emu'):
        for config in ('', 'Release', 'Debug'):
            for child in ('', 'emu'):
                candidate = folder/config/child/name
                if candidate.is_file():
                    return candidate.resolve()
    from shutil import which
    if executable := which(name):
        return Path(executable)
    variant = 'PYRO_SDL' if sdl else 'PYRO_RUNNER'
    raise ValueError(f'Cannot find {name}. Build the emulator and set {variant} or PYRO_EMU_BUILD.')


def emulator(image, sdl=False, data_dir=None, iwad=None, extra=()):
    tool = find_runner(sdl)
    args = [tool, *(['--data-dir', data_dir] if data_dir else []), *(['--iwad', iwad] if iwad else []),
            *extra, image]
    return subprocess.run([str(a) for a in args]).returncode


def new_app(folder, with_asm):
    folder.mkdir(parents=True, exist_ok=False)
    name = c_string(folder.name)
    if with_asm:
        (folder/'main.c').write_text(f'''#include <stdio.h>

int add3(int a, int b, int c);   /* add3.s */

int main(void)
{{
    printf("%s: add3(1, 2, 3) = %d\\n", {name}, add3(1, 2, 3));
    return 0;
}}
''')
        (folder/'add3.s').write_text('''; int add3(int a, int b, int c): arguments in r1-r3, result in r1
        .global add3
add3:   add  r1, r1, r2
        add  r1, r1, r3
        ret
''')
    else:
        (folder/'main.c').write_text(f'''#include <stdio.h>

int main(void)
{{
    printf("hello from %s\\n", {name});
    return 0;
}}
''')
    print(f'created {folder}; build and run with: python3 sdk/pyro.py run {folder}', file=sys.stderr)


def command_line(argv):
    commands = {'build', 'run', 'as', 'disasm', 'new', 'test', 'version', 'doctor'}
    if not argv or argv[0] not in commands:
        return legacy(argv)
    extra = []
    if '--' in argv:                                  # emulator options for run
        cut = argv.index('--')
        argv, extra = argv[:cut], argv[cut + 1:]
    parser = argparse.ArgumentParser(prog='pyro.py', description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='command', required=True)
    for name in ('build', 'run'):
        c = sub.add_parser(name)
        c.add_argument('source', type=Path)
        c.add_argument('-O', type=int, choices=range(len(LEVELS)), default=DEFAULT_OPT)
        c.add_argument('-o', type=Path)
        c.add_argument('--env', action='append', default=[], metavar='NAME=value')
        if name == 'run':
            c.add_argument('--sdl', action='store_true', help='window, keyboard and real time')
            c.add_argument('--data-dir', type=Path)
            c.add_argument('--iwad', type=Path)
    c = sub.add_parser('as')
    c.add_argument('source', type=Path)
    c.add_argument('-o', type=Path, required=True)
    c.add_argument('-I', action='append', default=[])
    c.add_argument('-D', action='append', default=[])
    c = sub.add_parser('disasm')
    c.add_argument('image', type=Path)
    c.add_argument('--map', type=Path)
    c = sub.add_parser('new')
    c.add_argument('folder', type=Path)
    c.add_argument('--asm', action='store_true', help='include an assembly function')
    sub.add_parser('test')
    sub.add_parser('version')
    sub.add_parser('doctor')
    args = parser.parse_args(argv)
    if extra and args.command != 'run':
        parser.error('emulator options after -- apply to run only')
    try:
        if args.command == 'version':
            print(f'Pyro SDK {VERSION}')
            print(json.dumps(toolchain()))
            return 0
        if args.command == 'doctor':
            frontend = clang()
            subprocess.run([frontend, '-target','wasm32','-ffreestanding','-x','c',
                            '-fsyntax-only','-'],
                           input='#include <stdint.h>\n#include <stdarg.h>\n',
                           text=True, capture_output=True, check=True)
            print(f'Clang with wasm32 target: {frontend}')
            for window in (False, True):
                try:
                    print(f'Runner: {find_runner(window)}')
                except ValueError as exc:
                    print(exc)
            return 0
        if args.command == 'test':
            suite = HERE/'tests/run_all.py'
            if not suite.is_file():
                raise ValueError('The SDK test suite is available in the Pyro source checkout.')
            return subprocess.run([sys.executable, suite]).returncode
        if args.command == 'new':
            new_app(args.folder, args.asm)
            return 0
        if args.command == 'as':
            image = asm.assemble_raw(args.source, args.I, args.D)
            save(image, args.o, {'sources': [args.source.name], 'standalone': True})
            print(f'{args.o} ({len(image.words)*4} code bytes, {len(image.data)} data bytes)', file=sys.stderr)
            return 0
        if args.command == 'disasm':
            words = [int(w, 16) for w in args.image.read_text().split()]
            symbols = read_map(args.map or args.image.with_suffix('.map'))
            sys.stdout.write(asm.listing(words, symbols))
            return 0
        if args.command == 'run' and args.source.suffix == '.hex':
            image = args.source
        else:
            image, code, data = build(args.source.resolve(), args.O, args.o, args.env)
            print(f'{image} ({code} code bytes, {data} data bytes)', file=sys.stderr)
        if args.command == 'run':
            return emulator(image, args.sdl, args.data_dir, args.iwad, extra)
        return 0
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        # a build failure is not a usage error: report it without the usage line
        print(f'pyro: error: {getattr(exc, "stderr", None) or exc}'.rstrip(), file=sys.stderr)
        return 2


def legacy(argv):
    """The original interface: pyro.py SOURCE [-O N] [-o OUT] [--env] [--run] [--data-dir]."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('source', type=Path)
    parser.add_argument('-O', type=int, choices=range(len(LEVELS)), default=DEFAULT_OPT)
    parser.add_argument('-o', type=Path)
    parser.add_argument('--env', action='append', default=[], metavar='NAME=value')
    parser.add_argument('--run', action='store_true')
    parser.add_argument('--data-dir', type=Path)
    args = parser.parse_args(argv)
    try:
        image, code, data = build(args.source.resolve(), args.O, args.o, args.env)
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        parser.error(str(getattr(exc, 'stderr', None) or exc))
    print(f'{image} ({code} code bytes, {data} data bytes)', file=sys.stderr)
    if args.run:
        try:
            return emulator(image, data_dir=args.data_dir, extra=['--strict-uninit'])
        except (ValueError, OSError) as exc:
            parser.error(str(exc))
    return 0


if __name__ == '__main__':
    sys.exit(command_line(sys.argv[1:]))
