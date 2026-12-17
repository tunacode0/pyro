"""Stability and correctness validation of the Pyro virtual computer.

    scripts/offline.sh run python3 emu/validation/validate.py            # everything (~10 min)
    scripts/offline.sh run python3 emu/validation/validate.py quick      # regressions only (~1 min)
    scripts/offline.sh run python3 emu/validation/validate.py levels saveload

Each engine scenario runs the same key script on Pyro (--debug: null page, stack region,
uninitialized reads; RAM dump for a heap walk) and on a host-native DoomGeneric reference
with the same virtual clock. Game state (common.STATE) must match on every frame. Frame
hashes may differ only where the engine reads past a sprite post into zone memory, whose
layout differs between the 64-bit host and the 32-bit guest (see README.md).
"""
from concurrent.futures import ThreadPoolExecutor
import os
import random
import re
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import (BUILD, EMU, IWAD, START, STATE, differential, engine, hashes, heap_walk,  # noqa: E402
                    host, host_doom, pyro, run, state_args, typed, watches, HEAP_END)

WORK = BUILD/'runs'
failures, notes = [], []
MAX_HASH_DIFF = 0.02     # tolerated fraction of frames with layout-dependent pixels


def check(name, ok, detail=''):
    print(('ok   ' if ok else 'FAIL ') + name + ('' if ok else f'\n     {detail}'), flush=True)
    if not ok:
        failures.append(name)
    return ok


def cheats(frame, *codes):
    keys = []
    for code in codes:
        keys += typed(frame, code)
        frame += len(code) + 2
    return keys, frame


def wander(rng, first, last):
    """Deterministic pseudo-random play: hold movement keys, fire and use."""
    keys, f = [], first
    while f < last - 12:
        key = rng.choice(['up', 'up', 'up', 'down', 'left', 'right', 'strafe_l', 'strafe_r', 'fire', 'fire'])
        hold = rng.randint(2, 10)
        keys += [f'{f}:+{key}', f'{f + hold}:-{key}']
        if rng.random() < 0.3:
            keys.append(f'{f + rng.randint(0, hold)}:use')
        f += hold + rng.randint(1, 3)
    return keys


def scenario(name, frames, keys, extra=(), pyro_dir=None, host_dir=None, prepare=None):
    """Run Pyro and the host reference; compare state; check memory. Returns both results."""
    d = WORK/name
    shutil.rmtree(d, ignore_errors=True)
    pdir, hdir = pyro_dir or d/'pyro', host_dir or d/'host'
    for x in (pdir, hdir):
        x.mkdir(parents=True, exist_ok=True)
    if prepare:
        prepare(pdir, hdir)
    ram = d/'ram.bin'
    with ThreadPoolExecutor(2) as pool:
        hf = pool.submit(host, hdir, frames, keys)
        pf = pool.submit(pyro, pdir, frames, keys, ['--debug', '--dump-ram', ram, *state_args(), *extra])
        h, p = hf.result(), pf.result()
    res = dict(name=name, host=h, pyro=p, hs=watches(h.stderr), ps=watches(p.stderr),
               hh=hashes(h.stderr), ph=hashes(p.stderr), dir=pdir, hdir=hdir)
    tail = p.stdout[-200:] + p.stderr[-600:]
    ok = check(f'{name}: {frames} frames on Pyro and host', p.returncode == 0 and h.returncode == 0
               and len(res['ph']) == len(res['hh']) == frames, tail + h.stderr[-200:])
    if not ok:
        return res
    diff = sorted(k for k in set(res['hs']) | set(res['ps']) if res['hs'].get(k) != res['ps'].get(k))
    check(f'{name}: game state identical to the host reference on every frame', not diff,
          [(k, res['hs'].get(k), res['ps'].get(k)) for k in diff[:6]])
    bad = [i + 1 for i, (a, b) in enumerate(zip(res['hh'], res['ph'])) if a != b]
    check(f'{name}: frame hashes match except layout-dependent overreads ({len(bad)}/{frames})',
          len(bad) <= MAX_HASH_DIFF * frames, bad[:20])
    res['hash_diffs'] = bad
    check(f'{name}: no never-written RAM loads', 'never-written RAM' not in p.stderr,
          [l for l in p.stderr.splitlines() if 'never-written' in l])
    m = re.search(r'stack peak (\d+) bytes.*call depth peak (\d+)', p.stderr)
    res['stack'] = (int(m[1]), int(m[2])) if m else None
    try:
        heap = heap_walk(ram.read_bytes())
        res['heap'] = heap
        check(f'{name}: heap list intact, {heap["used"] >> 10} KiB used in {heap["blocks"]} blocks',
              heap['blocks'] > 0)
    except (ValueError, OSError) as e:
        check(f'{name}: heap list intact', False, e)
    ram.unlink(missing_ok=True)
    return res


def series(res, name):
    return [res['ps'].get((f, name)) for f in range(1, len(res['ph']) + 1)]


# ---------------------------------------------------------------- scenarios

def attract():
    """No input for 3000 frames: the title loop plays DEMO1-3 (E1M5, E1M3, E1M7)."""
    r = scenario('attract', 3000, [])
    maps = [m for i, m in enumerate(series(r, 'gamemap')) if i == 0 or m != series(r, 'gamemap')[i - 1]]
    check('attract: demos visit E1M5, E1M3 and E1M7 in order', maps[-3:] == [5, 3, 7], maps)
    return r


def level(n):
    keys, f = cheats(12, 'iddqd', 'idkfa', f'idclev1{n}')
    keys = START + keys + wander(random.Random(n), f + 10, 400)
    r = scenario(f'level-e1m{n}', 400, keys)
    if 'ps' in r:
        check(f'level-e1m{n}: warped and playing E1M{n} in god mode',
              r['ps'].get((400, 'gamemap')) == n and r['ps'].get((400, 'usergame')) == 1 and
              r['ps'].get((400, 'gamestate')) == 0, {k: r['ps'].get((400, k)) for k in STATE[:9]})
    return r


def extended():
    """6000 frames (10 game minutes) without god mode, warping to the next map every 650."""
    rng, keys = random.Random(2026), list(START)
    for i, first in enumerate(range(20, 6000, 650)):
        warp, f = cheats(first, f'idclev1{i % 9 + 1}')
        keys += warp + wander(rng, f + 10, min(first + 650, 6000))
    r = scenario('extended', 6000, keys, ['--max-cycles', '200000000000'])
    if 'ps' in r:
        visited = sorted(set(m for m in series(r, 'gamemap') if m))
        deaths = sum(1 for a, b in zip(series(r, 'players+40'), series(r, 'players+40')[1:])
                     if a is not None and b is not None and a <= 0 < b)
        check(f'extended: played maps {visited}, {deaths} deaths and respawns',
              visited == list(range(1, 10)))
    return r


def saveload():
    """Save on Pyro, load in fresh Pyro and host processes, and the reverse."""
    play = START + ['25:+up', '35:-up', '36:+fire', '44:-fire', '45:+left', '50:-left']
    save = play + ['60:f2', '62:enter'] + typed(64, 'pyro') + ['70:enter']
    a = scenario('save-on-pyro', 90, save)
    saved = a['ps'].get((70, 'leveltime')) if 'ps' in a else None
    sav = a['dir']/'.savegame/doomsav0.dsg'
    hsav = a['hdir']/'.savegame/doomsav0.dsg'
    check('saveload: Pyro and host wrote slot 0', sav.is_file() and hsav.is_file())
    if not (sav.is_file() and hsav.is_file()):
        return
    pb, hb = sav.read_bytes(), hsav.read_bytes()
    # p_saveg archives raw pointers (players[0].mo first, offset 52), so 32-bit and
    # 64-bit saves differ in those words; cross-loading below shows the content agrees.
    first = next((i for i, (x, y) in enumerate(zip(pb, hb)) if x != y), None)
    print(f'note save files: {len(pb)} bytes Pyro, {len(hb)} host, first difference at {first}')
    check('saveload: save sizes equal', len(pb) == len(hb))
    # Fresh processes: title -> F3 -> slot 0 -> play the same script.
    load = ['3:f3', '5:enter', '20:+up', '40:-up', '41:+fire', '50:-fire', '52:+right', '60:-right']

    def with_save(src):
        def prepare(pdir, hdir):
            for d in (pdir, hdir):
                (d/'.savegame').mkdir(exist_ok=True)
                shutil.copy(src, d/'.savegame/doomsav0.dsg')
        return prepare
    b = scenario('load-pyro-save', 90, load, prepare=with_save(sav))
    c = scenario('load-host-save', 90, load, prepare=with_save(hsav))
    b2 = scenario('load-pyro-save-again', 90, load, prepare=with_save(sav))
    if all('ps' in r for r in (b, c, b2)):
        restored = b['ps'].get((6, 'leveltime'))
        check(f'saveload: fresh process restored level time {restored} (saved near {saved})',
              restored is not None and saved is not None and 0 < restored <= saved + 4 and
              b['ps'].get((6, 'gamemap')) == 1 and b['ps'].get((6, 'usergame')) == 1)
        check('saveload: Pyro-made and host-made saves play back identically on Pyro',
              b['ph'] == c['ph'] and b['ps'] == c['ps'])
        check('saveload: two fresh loads are deterministic', b['ph'] == b2['ph'])


def keyflood():
    """600 key events in one frame overflow the 256-entry queue; the engine must cope."""
    keys = START + [f'20:{c}' for c in 'abcdefghijklmnopqrstuvwxyz' * 12][:300] + ['40:+up', '50:-up']
    r = scenario('keyflood', 60, keys)
    m = re.search(r'(\d+) key events dropped', r['pyro'].stderr)
    check('keyflood: queue overflow is reported and the host model drops the same events',
          m is not None and int(m[1]) == 600 - 256 + 0 and 'ps' in r, r['pyro'].stderr[-300:])


def ramsize():
    keys, f = cheats(12, 'idclev13')
    keys = START + keys + wander(random.Random(7), f + 10, 150)
    d = WORK/'ramsize'
    shutil.rmtree(d, ignore_errors=True)
    a = pyro(d/'a', 150, keys)
    b = pyro(d/'b', 150, keys, ['--ram', '64M'])
    check('ramsize: 16 MiB and 64 MiB RAM give identical frames',
          a.returncode == b.returncode == 0 and hashes(a.stderr) == hashes(b.stderr) and
          len(hashes(a.stderr)) == 150, b.stderr[-300:])


def cycle_time():
    """Without --frame-ms the virtual clock follows retired cycles: repeatable runs."""
    d = WORK/'cycle-time'
    shutil.rmtree(d, ignore_errors=True)
    out = []
    for i, mhz in enumerate((100, 100, 25)):
        (d/str(i)).mkdir(parents=True)
        out.append(run([EMU/'pyro32-run', '--virtual', '--clock-mhz', mhz, '--iwad', IWAD,
                        '--data-dir', d/str(i), '--max-frames', 120, '--frame-hash',
                        '--watch', 'gametic', *[a for k in START for a in ('--key', k)], engine()],
                       timeout=600))
    tics = [watches(r.stderr).get((120, 'gametic')) for r in out]
    check('timer: cycle-based virtual time is repeatable', hashes(out[0].stderr) == hashes(out[1].stderr)
          and len(hashes(out[0].stderr)) == 120)
    check(f'timer: a slower virtual clock advances more tics per frame ({tics[0]} vs {tics[2]})',
          None not in tics and tics[2] > tics[0])


def realtime():
    """Host clock path through the SDL frontend with the dummy video driver."""
    keys = START + ['20:+up', '80:-up']
    (WORK/'realtime').mkdir(parents=True, exist_ok=True)
    got = []
    for n in (60, 180):   # the difference cancels the untimed IWAD loading at startup
        r = run([EMU/'pyro32-sdl', '--realtime', '--iwad', IWAD, '--data-dir', WORK/'realtime',
                 '--max-frames', n, '--watch', 'gametic', *[a for k in keys for a in ('--key', k)],
                 engine()], env=dict(os.environ, SDL_VIDEO_DRIVER='dummy'), timeout=300)
        m = re.search(rf'after \d+ cycles, {n} frames, ([\d.]+) s', r.stderr)
        got.append((watches(r.stderr).get((n, 'gametic')), float(m[1]) if m else None))
    ok = all(t is not None and s is not None for t, s in got) and got[1][1] > got[0][1]
    rate = (got[1][0] - got[0][0]) / (got[1][1] - got[0][1]) if ok else 0
    check(f'timer: real-time run advances {rate:.1f} tics per host second (35 expected)',
          ok and 28 <= rate <= 40, got)


def interfaces():
    files = WORK/'files'
    shutil.rmtree(files, ignore_errors=True)
    for opt in (0, 9):
        h, p = differential(EMU/'validation/files.c', data_dir=files/str(opt), level=opt)
        check(f'files O{opt}: stdio over storage MMIO matches host libc',
              h.returncode == p.returncode == 0 and h.stdout == p.stdout and 'done 0' in p.stdout,
              [(a,b) for a,b in zip(h.stdout.splitlines(),p.stdout.splitlines()) if a != b][:5])
        h, p = differential(EMU/'validation/arith.c', level=opt)
        check(f'arith O{opt}: {len(h.stdout.splitlines())} integer vectors match host (FixedMul/Div, 64-bit ops)',
              h.stdout == p.stdout and h.returncode == p.returncode == 0 and len(h.stdout.splitlines()) == 50719)
    from build_engine import DOOM
    ir = run(['clang', '-target', 'wasm32', '-ffreestanding', '-S', '-emit-llvm', '-I', DOOM,
              '-I', EMU.parent/'pyro32/include', EMU/'validation/offsets.c', '-o', '-']).stdout
    offs = dict(re.findall(r'^@off_(\w+) = .*global i32 (\d+)', ir, re.M))
    check('state: watch offsets match the wasm32 layout of player_t and mobj_t',
          offs == {'mo': '0', 'health': '40', 'kills': '212', 'x': '12', 'y': '16', 'angle': '32'}, offs)
    r = run([EMU/'platform_devices_test'])
    check('devices: platform_devices_test', r.returncode == 0, r.stdout + r.stderr)


def overread():
    """Regression for the one known reference difference: the attract demo's frame 338."""
    r = scenario('overread', 340, [])
    check('overread: frames 1-337 identical, frame 338 differs only by the sprite overread',
          r.get('hash_diffs') == [338], r.get('hash_diffs'))


def sanitize():
    """The emulator itself under ASan and UBSan: device tests and a save/load engine run."""
    out = BUILD/'san'
    out.mkdir(parents=True, exist_ok=True)
    flags = ['-std=c11', '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all']
    builds = [run(['clang', *flags, '-o', out/'run', *[EMU/f for f in ('run.c', 'platform.c', 'audio.c', 'debug.c',
                   'pyro32.c', 'frontend_headless.c', 'host_posix.c')]]),
              run(['clang', *flags, '-o', out/'devices', *[EMU/f for f in ('platform_devices_test.c',
                   'platform.c', 'pyro32.c', 'host_posix.c')]])]
    if not check('sanitize: emulator builds with ASan and UBSan', not any(b.returncode for b in builds),
                 ''.join(b.stderr for b in builds)[-500:]):
        return
    r = run([out/'devices'])
    check('sanitize: device tests clean', r.returncode == 0, r.stderr[-500:])
    keys = START + ['20:+up', '30:-up', '36:f2', '38:enter', '40:a', '41:enter', '50:f3', '52:enter']
    d = WORK/'sanitize'
    shutil.rmtree(d, ignore_errors=True)
    d.mkdir(parents=True)
    r = run([out/'run', '--virtual', '--frame-ms', 100, '--iwad', IWAD, '--data-dir', d, '--debug',
             '--max-frames', 70, '--frame-hash', '--dump-frame', f'60:{d}/f.png', '--trace-stores',
             '65:0xf00000:4', '--watch', 'players>12', *[a for k in keys for a in ('--key', k)], engine()],
            timeout=900)
    check('sanitize: 70 engine frames with save, load, PNG, traces and watches clean',
          r.returncode == 0 and 'runtime error' not in r.stderr and 'AddressSanitizer' not in r.stderr
          and len(hashes(r.stderr)) == 70, r.stderr[-600:])


def runtime_links():
    """Functions declared by the runtime headers must link."""
    inc = EMU.parent/'pyro32/include'
    names = set()
    for h in sorted(inc.rglob('*.h')):
        text = re.sub(r'/\*.*?\*/|//[^\n]*', '', h.read_text(), flags=re.S)
        names |= {m[1] for m in re.finditer(r'^[^#\n(]*?\b(\w+)\s*\([^;{]*\)\s*;', text, re.M)
                  if not m[0].lstrip().startswith('typedef')}
    BUILD.mkdir(parents=True, exist_ok=True)
    src = BUILD/'declared.c'
    src.write_text(''.join(f'#include <{h.relative_to(inc)}>\n' for h in sorted(inc.rglob('*.h'))) +
                   'typedef void (*fn)(void);\nfn table[] = {' + ','.join(f'(fn){n}' for n in sorted(names)) +
                   '};\nint main(void) { return table[0] == 0; }\n')
    from common import guest_image
    try:
        guest_image(src, BUILD/'declared.hex')
        missing = ''
    except ValueError as e:
        missing = str(e)
    check(f'runtime: all {len(names)} functions declared in pyro32/include link', not missing, missing)


GROUPS = {
    'quick': [runtime_links, interfaces, keyflood, saveload],
    'levels': [lambda n=n: level(n) for n in range(1, 10)],
    'saveload': [saveload], 'attract': [attract], 'extended': [extended],
    'timer': [cycle_time, realtime], 'interfaces': [interfaces, keyflood, ramsize],
    'overread': [overread], 'ramsize': [ramsize], 'sanitize': [sanitize],
    'runtime': [runtime_links],
}
GROUPS['all'] = (GROUPS['runtime'] + GROUPS['interfaces'] + GROUPS['timer'] + GROUPS['saveload'] + GROUPS['levels'] + [sanitize]
                 + [overread, attract, extended])


def main():
    if not IWAD.is_file():
        raise SystemExit(f'no IWAD at {IWAD} (set PYRO_IWAD)')
    host_doom()
    engine()
    for tool in ('pyro32-run', 'pyro32-sdl', 'platform_devices_test'):
        if not (EMU/tool).exists():
            raise SystemExit(f'build emu/{tool} first: make -C emu all platform_devices_test')
    jobs = []
    for g in sys.argv[1:] or ['all']:
        jobs += GROUPS[g]
    # Independent scenarios in parallel, about one per two cores.
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        results = [f.result() for f in [pool.submit(j) for j in jobs]]
    stacks = [r['stack'] for r in results if isinstance(r, dict) and r.get('stack')]
    heaps = [r['heap'] for r in results if isinstance(r, dict) and r.get('heap')]
    if stacks:
        print(f'note stack peak {max(s[0] for s in stacks)} bytes of {0xf00000 - HEAP_END}, '
              f'call depth peak {max(s[1] for s in stacks)}')
    if heaps:
        print(f'note heap peak in use {max(h["used"] for h in heaps) >> 10} KiB, '
              f'top {max(h["top"] for h in heaps):#x} of {HEAP_END:#x}')
    print(f'{len(failures)} failed' if failures else 'all validation checks passed')
    sys.exit(1 if failures else 0)


if __name__ == '__main__':
    main()
