"""Check standalone archives and optionally execute them on the current host."""

import argparse
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


def check(archive, archive_only):
    windows = archive.suffix == '.zip'
    suffix = '.exe' if windows else ''
    required = {
        'PACKAGES.md', 'LICENSING.md', 'CREDITS.md', 'SOURCE.txt', 'LICENSES/MIT.txt',
        'docs/THIRD_PARTY.md',
        'LICENSES/GPL-3.0-only.txt', 'LICENSES/SDL3/LICENSE.txt',
        'LICENSES/SDL3/COMPONENTS.txt',
        'sdk/pyro.py', 'sdk/asm.py', 'pyro32/cc.py', 'pyro32/include/stdio.h',
        *(f'bin/{name}{suffix}' for name in ('pyro32emu', 'pyro32-run', 'pyro32-sdl')),
    }
    listing = subprocess.check_output(['cmake', '-E', 'tar', 'tf', str(archive)], text=True)
    entries = [name.rstrip('/').split('/', 1) for name in listing.splitlines()]
    roots = {entry[0] for entry in entries}
    files = {entry[1] for entry in entries if len(entry) == 2}
    if len(roots) != 1 or required - files:
        raise ValueError(f'{archive}: unexpected roots {roots} or missing {required - files}')
    for name in files:
        if (set(name.lower().split('/')) & {'..', 'offline', 'external', 'guest.c'} or
                name.lower().endswith(('.wad', '.hex', '.dll')) or 'doom' in name.lower()):
            raise ValueError(f'{archive}: unexpected entry {name}')
    if archive_only:
        return
    env = os.environ.copy()
    for key in ('PYRO_RUNNER', 'PYRO_SDL', 'PYRO_EMU_BUILD'):
        env.pop(key, None)
    env.update(SDL_VIDEO_DRIVER='dummy', SDL_AUDIO_DRIVER='dummy', PYRO32_NO_DIALOGS='1')
    with TemporaryDirectory(prefix='pyro package ') as tmp:
        subprocess.run(['cmake', '-E', 'tar', 'xf', str(archive)], cwd=tmp, check=True)
        root = (Path(tmp) / roots.pop()).resolve()
        env['PYRO32_HOME'] = str(Path(tmp) / 'settings')
        sdk = [sys.executable, str(root / 'sdk/pyro.py')]

        def run(*args):
            return subprocess.check_output([*sdk, *args], cwd=tmp, env=env, text=True)

        doctor = run('doctor')
        discovered = [Path(line.removeprefix('Runner: ')) for line in doctor.splitlines()
                      if line.startswith('Runner: ')]
        for runner in ('pyro32-run', 'pyro32-sdl'):
            expected = root / 'bin' / (runner + suffix)
            if not any(found.samefile(expected) for found in discovered):
                raise ValueError(f'{archive}: expected {expected}; doctor output was {doctor!r}')
        run('new', 'sample', '--asm')
        for options in ([], ['--sdl']):
            output = run('run', 'sample', '-o', 'sample.hex', *options, '--', '--strict-uninit')
            if output.strip() != 'sample: add3(1, 2, 3) = 6':
                raise ValueError(f'{archive}: unexpected sample output {output!r}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('path', type=Path, help='archive or directory containing archives')
    parser.add_argument('--archive-only', action='store_true', help='skip execution for cross-builds')
    args = parser.parse_args()
    path = args.path.resolve()
    archives = sorted([*path.glob('*.zip'), *path.glob('*.tar.gz')]) if path.is_dir() else [path]
    if not archives:
        parser.error(f'no packages at {path}')
    for archive in archives:
        check(archive, args.archive_only)
        print(f'Verified {archive.name}')


if __name__ == '__main__':
    main()
