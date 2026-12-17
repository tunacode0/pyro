"""Replay a fixed-time E1M1 segment. Pass one or more engine hex paths."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
KEYS = ['3:enter','5:enter','7:enter','9:enter','25:+up','32:-up','33:+fire','38:-fire']


def measure(image, runner, realtime=False):
    with tempfile.TemporaryDirectory() as saves:
        args = [ROOT/'emu'/runner, '--iwad', ROOT/'offline/iwads/doom1.wad',
                '--data-dir', saves, '--bench-after','24','--max-frames','44',
                '--max-cycles','15000000000']
        args += ['--realtime'] if realtime else ['--frame-ms','100']
        for key in KEYS:
            args += ['--key', key]
        r = subprocess.run([*args, image], capture_output=True, text=True, timeout=300)
        stats = [s for s in r.stderr.splitlines() if s.startswith('bench ')]
        if r.returncode or not stats:
            raise SystemExit(r.stdout[-400:] + r.stderr[-900:])
        print(image, *stats, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('images', nargs='+')
    parser.add_argument('--sdl', action='store_true')
    parser.add_argument('--realtime', action='store_true')
    args = parser.parse_args()
    for path in args.images:
        measure(path, 'pyro32-sdl' if args.sdl else 'pyro32-run', args.realtime)
