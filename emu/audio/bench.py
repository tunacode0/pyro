"""Doom audio cost on Pyro-32: no audio, effects only, music only, both.

Each image runs headless with virtual time at 28 ms per presented frame
(about 35 FPS, so each frame mixes what real-time play would) through a
fixed key script: new game, walk, fire, turn. Reports guest cycles per
frame over the gameplay frames, host emulator speed, underruns and image
sizes.

    scripts/offline.sh run make -C emu all
    scripts/offline.sh run python3 emu/audio/bench.py [--frames 400]
"""
import argparse
from pathlib import Path
import re
import subprocess
import sys

AUDIO = Path(__file__).resolve().parent
ROOT = AUDIO.parents[1]
WORK = ROOT/'build/audio-bench'
IWAD = ROOT/'offline/iwads/doom1.wad'
sys.path.insert(0, str(ROOT/'pyro32'))
sys.path.insert(0, str(AUDIO))
from build_engine import build as build_silent  # noqa: E402
from build_doom import build as build_audio  # noqa: E402

KEYS = ['3:enter', '5:enter', '7:enter', '9:enter', '100:+up', '200:-up', '150:+fire', '250:-fire',
        '200:+right', '300:-right', '300:+up', '380:-up']


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--frames', type=int, default=400)
    parser.add_argument('--after', type=int, default=100, help='first measured frame')
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    configs = [('no audio', lambda o: build_silent(o)),
               ('effects only (-nomusic)', lambda o: build_audio(o, music=False)),
               ('music only (-nosfx)', lambda o: build_audio(o, sfx=False)),
               ('effects and music', lambda o: build_audio(o))]
    rows = []
    for i, (name, make) in enumerate(configs):
        img = WORK/f'doom-{i}.hex'
        p = make(img)
        r = subprocess.run([str(ROOT/'emu/pyro32-run'), '--virtual', '--frame-ms', '28', '--iwad', str(IWAD),
                            '--data-dir', str(WORK/f'data-{i}'), '--max-frames', str(args.frames),
                            '--bench-after', str(args.after), '--audio-hash',
                            *[a for k in KEYS for a in ('--key', k)], str(img)],
                           capture_output=True, text=True, timeout=1200)
        bench = re.search(r'bench \d+ frames [\d.]+ seconds ([\d.]+) FPS ([\d.]+) cycles/frame', r.stderr)
        mips = re.search(r'\(([\d.]+) MIPS\)', r.stderr)
        audio = re.search(r'audio (\d+) frames at \d+ Hz, (\d+) underrun frames', r.stderr)
        if r.returncode != 0 or not bench:
            raise SystemExit(f'{name}: run failed\n{r.stderr[-600:]}')
        rows.append((name, float(bench[2]), float(bench[1]), float(mips[1]),
                     audio and int(audio[2]), len(p.words) * 4, len(p.data)))
    base = rows[0][1]
    print(f'{args.frames} frames at 28 ms virtual time, measured from frame {args.after}')
    print(f'{"configuration":26} {"cycles/frame":>12} {"vs none":>8} {"host FPS":>9} {"MIPS":>5} '
          f'{"underrun":>8} {"code":>7} {"data":>7}')
    for name, cycles, fps, mips, under, code, data in rows:
        print(f'{name:26} {cycles:12.0f} {100 * (cycles / base - 1):+7.1f}% {fps:9.1f} {mips:5.0f} '
              f'{"-" if under is None else under:>8} {code:7} {data:7}')


if __name__ == '__main__':
    main()
