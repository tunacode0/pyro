"""Shared helpers for the Pyro validation scripts."""
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
EMU = ROOT/'emu'
BUILD = ROOT/'build/validation'
IWAD = Path(os.environ.get('PYRO_IWAD', ROOT/'offline/iwads/doom1.wad'))
sys.path.insert(0, str(ROOT/'pyro32'))


def run(args, **kw):
    return subprocess.run([str(a) for a in args], capture_output=True, text=True, **kw)


def host_doom():
    """Build the host-native reference (same defines as the default engine image)."""
    from build_engine import sources, DOOM
    out = BUILD/'host_doom'
    srcs = [*sources(), EMU/'validation/host_doom.c', EMU/'platform.c', EMU/'host_posix.c', EMU/'pyro32.c']
    if not out.exists() or any(s.stat().st_mtime > out.stat().st_mtime for s in srcs):
        BUILD.mkdir(parents=True, exist_ok=True)
        r = run(['clang', '-O1', '-fwrapv', '-fno-strict-aliasing', '-w', '-DCMAP256',
                 '-DDOOMGENERIC_RESX=320', '-DDOOMGENERIC_RESY=200', '-I', DOOM, '-I', EMU,
                 *srcs, '-o', out])
        if r.returncode:
            raise SystemExit(r.stderr[-2000:])
    return out


def engine():
    """Prebuilt image from PYRO_ENGINE, else build/doom.hex (built when missing)."""
    path = Path(os.environ.get('PYRO_ENGINE', ROOT/'build/doom.hex'))
    if not path.exists():
        from build_engine import build
        build(path)
    return path


def hashes(text):
    return re.findall(r'^frame \d+ ([0-9a-f]{16})$', text, re.M)


def watches(text):
    return {(int(f), n): int(v) for f, n, v in re.findall(r'^watch (\d+) (\S+) (\d+)$', text, re.M)}


def keyargs(keys):
    return [a for k in keys for a in ('--key', k)]


# Game state compared with the host reference each frame. players[0]: health +40,
# killcount +212; players[0].mo: x +12, y +16, angle +32 (wasm32 layout, checked in offsets()).
STATE = ['gametic', 'leveltime', 'prndindex', 'rndindex', 'gameepisode', 'gamemap', 'gamestate',
         'usergame', 'players+40', 'players+212', 'players>12', 'players>16', 'players>32']


def state_args():
    return [a for n in STATE for a in ('--watch', n)]


def pyro(data_dir, frames, keys=(), extra=(), image=None, frame_ms=100, timeout=900):
    Path(data_dir).mkdir(parents=True, exist_ok=True)
    return run([EMU/'pyro32-run', '--virtual', '--frame-ms', frame_ms, '--iwad', IWAD,
                '--data-dir', data_dir, '--max-frames', frames, '--frame-hash',
                '--max-cycles', 200_000_000*frames + 2_000_000_000, *extra, *keyargs(keys),
                image or engine()], timeout=timeout)


def host(data_dir, frames, keys=(), frame_ms=100, dump=None):
    data_dir = Path(data_dir)
    data_dir.mkdir(parents=True, exist_ok=True)
    wad = data_dir/'doom1.wad'
    if not wad.exists():
        wad.symlink_to(IWAD.resolve())
    env = dict(os.environ, **({'HOST_DOOM_DUMP': str(dump)} if dump else {}))
    return run([host_doom(), data_dir, frame_ms, frames, *keys], env=env, timeout=300)


# Menu: Enter (title) -> New Game -> Knee-Deep -> skill. Starts E1M1 at frame 9.
START = [f'{f}:enter' for f in (3, 5, 7, 9)]


def typed(frame, text, step=1):
    """Tap each character on consecutive frames."""
    return [f'{frame + i*step}:{c}' for i, c in enumerate(text)]


HEAP_BASE, HEAP_END, STACK_TOP = 0x100000, 0xe00000, 0xf00000


def heap_walk(ram):
    """Walk pyro32/heap.c blocks {capacity, requested, next, prev}; return stats or raise on damage."""
    import struct
    addr, prev, stats = HEAP_BASE, 0, dict(blocks=0, used=0, free=0, largest_free=0, top=HEAP_BASE)
    if struct.unpack_from('<I', ram, addr)[0] == 0:
        return stats
    while addr:
        size, used, nxt, back = struct.unpack_from('<4I', ram, addr)
        end = addr + 16 + size
        if back != prev or used > size or not size or size % 16 or end > HEAP_END or \
                (nxt and nxt != end) or (not nxt and end != HEAP_END):
            raise ValueError(f'heap block {addr:08x} damaged: size {size} used {used} '
                             f'next {nxt:08x} prev {back:08x} (expected prev {prev:08x})')
        if not used and prev and not stats['prev_used']:
            raise ValueError(f'adjacent free blocks not merged at {addr:08x}')
        stats['blocks'] += 1
        stats['used' if used else 'free'] += size
        if used:
            stats['top'] = end
        else:
            stats['largest_free'] = max(stats['largest_free'], size)
        stats['prev_used'] = used
        prev, addr = addr, nxt
    del stats['prev_used']
    return stats


def guest_image(source, out):
    """Compile a native C test program for Pyro with the full runtime and a symbol map."""
    from cc import compile_c
    out = Path(out)
    out.parent.mkdir(parents=True, exist_ok=True)
    p = compile_c([Path(source)], full=True)
    p.save(out)
    names = [('code', i*4, k) for k, i in p.labels.items() if ':' not in k and not k.startswith('.')]
    names += [('data', i, k) for k, i in p.globals.items()]
    out.with_suffix('.map').write_text(''.join(f'{k} {a:08x} {n}\n' for k, a, n in sorted(names)))
    return out


def host_program(source, out):
    out = Path(out)
    out.parent.mkdir(parents=True, exist_ok=True)
    r = run(['clang', '-std=c11', '-O1', '-fwrapv', '-w', source, '-o', out])
    if r.returncode:
        raise SystemExit(r.stderr[-2000:])
    return out


def differential(source, data_dir=None, max_cycles=4_000_000_000):
    """Run one C program natively and on Pyro; return (host stdout, pyro result)."""
    name = Path(source).stem
    exe = host_program(source, BUILD/f'{name}-host')
    img = guest_image(source, BUILD/f'{name}.hex')
    args, cwd = [], None
    if data_dir:
        cwd, pdir = Path(data_dir)/'host', Path(data_dir)/'pyro'
        for d in (cwd, pdir):
            d.mkdir(parents=True, exist_ok=True)
        args = ['--data-dir', pdir]
    h = run([exe], cwd=cwd)
    p = run([EMU/'pyro32-run', '--max-cycles', max_cycles, *args, img])
    return h, p
