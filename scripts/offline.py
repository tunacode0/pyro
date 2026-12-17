"""Invoked by offline.sh. No package manager, downloads or global configuration."""
import errno
import hashlib
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import tempfile

ROOT = Path.cwd()
CACHE = ROOT / 'offline'
TOOLS = CACHE / 'tools'
SDL = TOOLS / 'sdl3'
DOOM = ROOT / 'external/doomgeneric'


def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def network_guard():
    # A denied local bind tests the sandbox without reaching an external host.
    try:
        with socket.socket() as sock:
            sock.bind(('127.0.0.1', 0))
    except OSError as exc:
        if exc.errno in (errno.EPERM, errno.EACCES):
            print('Process network access denied', flush=True)
            return
        raise
    raise SystemExit('Network denial not enforced, refusing to build')


def verify():
    pinned = (ROOT/'scripts/offline.sha256').read_text().split()[0]
    if hashlib.sha256((CACHE/'SHA256SUMS').read_bytes()).hexdigest() != pinned:
        raise SystemExit('Wrong or damaged offline cache manifest')
    count = 0
    for line in (CACHE/'SHA256SUMS').read_text().splitlines():
        expected, name = line.split('  ', 1)
        path = CACHE/name
        h = hashlib.sha256()
        if path.is_symlink():
            h.update(b'link:' + os.fsencode(os.readlink(path)))
        else:
            with path.open('rb') as f:
                for chunk in iter(lambda: f.read(1024*1024), b''):
                    h.update(chunk)
        if h.hexdigest() != expected:
            raise SystemExit(f'Cache mismatch: {name}')
        count += 1
    if not count:
        raise SystemExit('Empty checksum manifest')
    print(f'Cache OK: {count} files and links', flush=True)
    wad = (CACHE/'iwads/doom1.wad').read_bytes()
    tag, n, offset = struct.unpack_from('<4sII', wad)
    if tag != b'IWAD' or n == 0 or offset+16*n > len(wad):
        raise SystemExit('Invalid shareware IWAD directory')
    for tool in ('clang','make','git','python3','iverilog','vvp'):
        exe = shutil.which(tool)
        if not exe or not os.access(exe, os.X_OK):
            raise SystemExit(f'Missing {tool}')
    run('clang','--version')
    run('python3','--version')


def restore_doom(temp):
    # Compare the actual engine input with the frozen tree, even without .git.
    run('tar','-xzf',CACHE/'sources/doomgeneric-e257a09.tar.gz','-C',temp)
    tree = temp/'doomgeneric'
    if not DOOM.exists():
        DOOM.parent.mkdir(exist_ok=True)
        shutil.copytree(tree, DOOM, symlinks=True)
        print('Restored pinned DoomGeneric sources')
    for f in tree.rglob('*'):
        if f.is_file():
            dst = DOOM/f.relative_to(tree)
            if not dst.is_file() or f.read_bytes() != dst.read_bytes():
                raise SystemExit(f'Local engine differs from pinned archive: {dst}')


def sdl_build(out, sources):
    # Rewrite the executable's Homebrew reference, leaving the cached dylib intact.
    lib = SDL/'lib/libSDL3.0.dylib'
    old = subprocess.check_output(['otool','-D',lib], text=True).splitlines()[1].strip()
    run('clang','-std=c11','-O2','-I',SDL/'include',*sources,lib,
        '-Wl,-headerpad_max_install_names','-o',out)
    run('install_name_tool','-change',old,str(lib),out)
    run('codesign','--force','--sign','-',out)
    linked = subprocess.check_output(['otool','-L',out], text=True)
    if str(lib) not in linked or '/opt/homebrew/' in linked:
        raise SystemExit('Unexpected SDL library path')


def setup(temp):
    # Icarus invokes a shell internally and cannot quote spaces in -B.
    iv = temp/'iv'
    iv.symlink_to(TOOLS/'iverilog', target_is_directory=True)
    for name, options in [('iverilog','-B'+str(iv/'lib/ivl')),
                          ('vvp','-M- -M'+str(iv/'lib/ivl'))]:
        script = temp/name
        script.write_text(f'#!/bin/sh\nexec "{iv}/bin/{name}" {options} "$@"\n')
        script.chmod(0o755)
    # DoomGeneric diagnostics use __FILE__. Keep the image independent of checkout paths.
    clang = temp/'clang'
    clang.write_text('#!/bin/sh\nexec "$DEVELOPER_DIR/usr/bin/clang" '
                     '"-fmacro-prefix-map=$PYRO_ROOT=." "$@"\n')
    clang.chmod(0o755)
    os.environ.update(PYRO_ROOT=str(ROOT), PATH=str(temp)+':'+os.environ['PATH'], HOME=str(temp),
                      TMPDIR=str(temp), CLANG_MODULE_CACHE_PATH=str(temp/'modules'))


def main(temp, args):
    setup(temp)
    mode = args[0] if args else 'test'
    if mode == 'run' and len(args) > 1:
        run(*args[1:])
        return
    if mode == 'sdl' and len(args) >= 3:
        sdl_build(Path(args[1]), args[2:])
        return
    if mode not in ('check','test'):
        raise SystemExit('usage: scripts/offline.sh [check|test|run COMMAND ...|sdl OUT SOURCE ...]')
    verify()
    restore_doom(temp)
    sdl_build(temp/'probe', ['scripts/sdl_probe.c'])
    run(temp/'probe')
    if mode == 'check':
        return
    run('make','-B','-C','emu','all','platform_devices_test')
    shutil.copyfile('program.pyro', temp/'program.pyro')
    run('python3', ROOT/'assembler.py', cwd=temp)
    if (temp/'program.hex').read_bytes() != (ROOT/'program.hex').read_bytes():
        raise SystemExit('Legacy assembler output differs from program.hex')
    run('sh','pyro32/test16.sh')
    for script in ('pyro32/test.py','pyro32/survey.py','pyro32/build_engine.py',
                   'pyro32/full_test.py','emu/difftest.py'):
        print('Running', script, flush=True)
        run('python3',script)
    reference = temp/'reference.hex'
    run('python3','pyro32/build_engine.py','-O0','-o',reference)
    os.environ.update(PYRO_REFERENCE=str(reference),
                      PYRO_ENGINE='build/doom.hex', PYRO_IWAD='offline/iwads/doom1.wad')
    run('python3','emu/platform_check.py')
    run('python3','apps/app.py','--test')
    run('python3','apps/probe.py')
    os.environ['PYRO_REQUIRE_RTL'] = '1'
    run('python3','sdk/pyro.py','test')
    run('python3','emu/validation/validate.py','runtime')
    print('Offline build and regression suite passed')


if __name__ == '__main__':
    network_guard()
    with tempfile.TemporaryDirectory(prefix='pyro-', dir='/private/tmp') as work:
        main(Path(work), sys.argv[1:])
