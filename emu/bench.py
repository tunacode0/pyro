"""Time an E1M1 replay in one or more Pyro engine images with their .map files."""
import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def measure(image, runner, realtime=False):
    # The real-time wipe can last more than 40 frames. Give it time to finish.
    if realtime:
        first, last = 100, 150
        keys = ['3:enter','6:enter','9:enter','12:enter','101:+up','118:-up','120:+fire','140:-fire']
    else:
        first, last = 24, 44
        keys = ['3:enter','5:enter','7:enter','9:enter','25:+up','32:-up','33:+fire','38:-fire']
    with tempfile.TemporaryDirectory() as saves:
        args = [ROOT/'emu'/runner, '--iwad', ROOT/'offline/iwads/doom1.wad',
                '--data-dir', saves, '--bench-after', str(first), '--max-frames', str(last),
                '--max-cycles','15000000000', '--watch', 'leveltime', '--watch', 'usergame']
        args += ['--realtime'] if realtime else ['--virtual','--frame-ms','100']
        for key in keys:
            args += ['--key', key]
        r = subprocess.run([*args, image], capture_output=True, text=True, timeout=300)
        stats = [s for s in r.stderr.splitlines() if s.startswith('bench ')]
        if r.returncode or not stats:
            raise SystemExit(r.stdout[-400:] + r.stderr[-900:])
        state = {(int(f), n): int(v) for f, n, v in
                 re.findall(r'^watch (\d+) (\w+) (\d+)$', r.stderr, re.M)}
        for f in range(first+1, last+1):
            if state[f, 'usergame'] != 1 or state[f, 'leveltime'] <= state[f-1, 'leveltime']:
                raise SystemExit(f'{image}: no gameplay progress at frame {f}')
        print(image, *stats, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('images', nargs='*')
    parser.add_argument('--matrix', action='store_true', help='build and time six variants')
    parser.add_argument('--sdl', action='store_true')
    parser.add_argument('--realtime', action='store_true')
    args = parser.parse_args()
    if bool(args.images) == args.matrix:
        parser.error('supply either --matrix or one or more images')
    runner = 'pyro32-sdl' if args.sdl else 'pyro32-run'
    if args.matrix:
        sys.path.insert(0, str(ROOT/'pyro32'))
        from build_engine import build, MEMORY
        variants = [(mem, '640') for mem in MEMORY] + [('word', '320'), ('word', 'indexed')]
        with tempfile.TemporaryDirectory() as tmp:
            for mem, video in variants:
                path = Path(tmp)/f'{mem}-{video}.hex'
                build(path, mem, video)
                measure(path, runner, args.realtime)
    else:
        for path in args.images:
            measure(path, runner, args.realtime)
