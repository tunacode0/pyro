"""Platform checks, peripherals first: device tests, native demos through the
real MMIO window, the SDL3 frontend (dummy video driver), then the engine.

    python3 emu/platform_check.py
    PYRO_IWAD=/path/to/doom1.wad python3 emu/platform_check.py   # also play: title, game, save

The IWAD defaults to offline/iwads/doom1.wad when present. PYRO_ENGINE=image.hex
uses a prebuilt engine instead of building one.
"""
import hashlib
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'pyro32'))
from cc import compile_c  # noqa: E402

EMU = ROOT/'emu'
failures = []


def check(name, ok, detail=''):
    print(('ok   ' if ok else 'FAIL ') + name + ('' if ok else f'\n     {detail}'))
    if not ok:
        failures.append(name)


def run(args, **kw):
    return subprocess.run([str(a) for a in args], capture_output=True, text=True, **kw)


def build_image(sources, out):
    p = compile_c(sources, full=True)
    p.save(out)
    names = [('code', i*4, k) for k, i in p.labels.items() if ':' not in k and not k.startswith('.')]
    names += [('data', i, k) for k, i in p.globals.items()]
    out.with_suffix('.map').write_text(''.join(f'{k} {a:08x} {n}\n' for k, a, n in sorted(names)))
    return out


def png_pixels(path):
    data = path.read_bytes()
    assert data[:8] == b'\x89PNG\r\n\x1a\n'
    pos, idat, size = 8, b'', None
    while pos < len(data):
        n, kind = struct.unpack('>I4s', data[pos:pos+8])
        body = data[pos+8:pos+8+n]
        if kind == b'IHDR':
            size = struct.unpack('>II', body[:8])
        elif kind == b'IDAT':
            idat += body
        pos += 12 + n
    raw, (w, h) = zlib.decompress(idat), size
    rows = [raw[y*(1+3*w)+1:(y+1)*(1+3*w)] for y in range(h)]
    assert all(raw[y*(1+3*w)] == 0 for y in range(h))
    return w, h, rows


def plasma_model(frame, box_x, box_y=180):
    """Frame `frame` (1-based) of demos/plasma.c, as RGB rows."""
    t = (frame - 1) * 3
    rows = []
    for y in range(400):
        g = (y + t) & 255
        row = bytearray()
        for x in range(640):
            inside = box_x <= x < box_x + 40 and box_y <= y < box_y + 40
            row += b'\xff\xff\xff' if inside else bytes(((x + t) & 255, g, (x ^ y) & 255))
        rows.append(bytes(row))
    return rows


def hashes(text):
    return re.findall(r'^frame \d+ ([0-9a-f]{16})$', text, re.M)


def equivalent_save(left, right, engine, reference):
    # Upstream saveg_write_actionf_t serializes raw guest code addresses.
    # Accept a differing word only when both maps identify the same entry.
    def symbols(image):
        lines = Path(image).with_suffix('.map').read_text().splitlines()
        return {int(addr, 16): name for kind, addr, name in map(str.split, lines) if kind == 'code'}

    if len(left) != len(right):
        return False
    old, new = symbols(reference), symbols(engine)
    for i in range(0, len(left), 4):
        x, y = left[i:i+4], right[i:i+4]
        if x != y:
            addr = int.from_bytes(x, 'little')
            if len(x) != 4 or addr not in old or old[addr] != new.get(int.from_bytes(y, 'little')):
                return False
    return True


def main():
    built = run(['make', '-s', '-C', EMU, 'pyro32-run', 'platform_devices_test'])
    if built.returncode:
        raise SystemExit(built.stdout + built.stderr)
    sdl = run(['make', '-s', '-C', EMU, 'pyro32-sdl'])
    dev = run([EMU/'platform_devices_test'])
    check('device tests (console, timer, keys, present, title, storage, MMIO errors)',
          dev.returncode == 0, dev.stderr)
    emu = EMU/'pyro32-run'

    with TemporaryDirectory() as tmp:
        work = Path(tmp)
        demo = {n: build_image([EMU/'demos'/f'{n}.c'], work/f'{n}.hex')
                for n in ['hello', 'clock', 'keys', 'plasma', 'files', 'crash']}

        r = run([emu, demo['hello']])
        check('console: hello', r.returncode == 0 and
              r.stdout == 'Hello from Pyro-32: 40 + 2 = 42\n', r.stdout + r.stderr)
        big = run([emu, '--ram', '64M', demo['hello']])
        small = run([emu, '--ram', '8M', demo['hello']])
        check('RAM: --ram 64M runs, below the 16 MiB map is refused',
              big.returncode == 0 and big.stdout == r.stdout and small.returncode == 2)

        r = run([emu, demo['clock']])
        check('timer: virtual time is deterministic', r.returncode == 0 and r.stdout ==
              'start 0 ms, after sleep(250) 250 ms, after a 100000-step loop 284 ms '
              '(sum 704982704)\n', r.stdout + r.stderr)
        slow = run([emu, '--clock-mhz', '50', demo['clock']])
        loop = [int(n) for n in re.findall(r'(\d+) ms', slow.stdout)]
        check('timer: --clock-mhz scales cycle time', len(loop) == 3 and
              loop[2] - loop[1] == 2 * 34, slow.stdout)

        keys = ['--key', '2:a', '--key', '3:+up', '--key', '5:-up', '--key', '6:escape']
        r = run([emu, *keys, demo['keys']])
        check('keyboard: scripted events arrive in order', r.returncode == 0 and r.stdout ==
              'press keys, Escape quits\ndown 97\nup 97\ndown 173\nup 173\ndown 27\n', r.stdout)
        burst = [a for c in 'abcdefghij' for a in ('--key', f'0:{c}')] + ['--key', '1:escape']
        r = run([emu, *burst, demo['keys']])
        events = re.findall(r'^(down|up) (\d+)$', r.stdout, re.M)
        check('keyboard: a burst of 20 events is queued in order, presses first',
              events[:20] == [(e, str(ord(c))) for e in ('down', 'up') for c in 'abcdefghij'],
              r.stdout)

        png = work/'plasma3.png'
        args = ['--max-frames', '4', '--frame-hash', '--key', '1:+right', demo['plasma']]
        a, b = run([emu, *args, '--dump-frame', f'3:{png}']), run([emu, *args])
        check('framebuffer: frame hashes repeat across runs',
              a.returncode == 0 and len(hashes(a.stderr)) == 4 and
              hashes(a.stderr) == hashes(b.stderr), a.stderr + b.stderr)
        w, h, rows = png_pixels(png)
        check('framebuffer: frame 3 matches a Python model of plasma.c, box moved by the key',
              (w, h) == (640, 400) and rows == plasma_model(3, 308))
        still = run([emu, '--max-frames', '3', '--frame-hash', demo['plasma']])
        check('framebuffer: without the key the frame differs',
              hashes(still.stderr)[2] != hashes(a.stderr)[2])

        wad = work/'test.wad'
        lumps = [(b'PLAYPAL', bytes(768)), (b'E1M1', b''), (b'THINGS', bytes(10))]
        directory, body, pos = b'', b'', 12
        for name, data in lumps:
            directory += struct.pack('<ii8s', pos, len(data), name)
            body += data
            pos += len(data)
        wad.write_bytes(b'IWAD' + struct.pack('<ii', len(lumps), pos) + body + directory)
        data_dir = work/'data'
        r = run([emu, '--data-dir', data_dir, '--iwad', wad, demo['files']])
        check('storage: file round trip and WAD directory through doom1.wad', r.returncode == 0
              and r.stdout == 'read back 13 bytes: pyro storage\nrename 0, remove 0, reopen missing\n'
              'IWAD: 3 lumps, 838 bytes\n  PLAYPAL  768 bytes at 12\n  E1M1     0 bytes at 780\n'
              '  THINGS   10 bytes at 780\n', r.stdout + r.stderr)
        check('storage: only the data directory changed',
              sorted(p.name for p in data_dir.rglob('*')) == ['demo'] and wad.stat().st_size == 838)
        r = run([emu, demo['files']])
        check('storage: without --data-dir writes fail with EROFS',
              r.returncode == 1 and 'mkdir -30' in r.stdout, r.stdout)

        r = run([emu, '--debug', demo['crash']])
        stack = re.findall(r'^    [0-9a-f]{8} ([\w.]+)', r.stderr, re.M)
        check('debug: null-page load caught with a symbolized call stack',
              r.returncode == 3 and 'null page' in r.stderr and
              stack[:4] == ['unit0.depth'] * 3 + ['main'], r.stderr)
        overflow = work/'overflow.c'
        overflow.write_text('static int f(int n) { char pad[4096]; pad[0] = n; '
                            'return f(n + 1) + pad[0]; }\nint main(void) { return f(0); }\n')
        r = run([emu, '--debug', build_image([overflow], work/'overflow.hex')])
        check('debug: stack overflow caught at the stack boundary',
              r.returncode == 3 and 'left the stack region' in r.stderr, r.stderr[-400:])
        r = run([emu, '--profile', '--max-frames', '1', demo['plasma']])
        top = re.search(r'profile, \d+ samples\n\s*([\d.]+)% +(\S+)', r.stderr)
        check('debug: profiler attributes plasma time to main',
              top and top[2] == 'main' and float(top[1]) > 90, r.stderr[-300:])

        if sdl.returncode:
            check('SDL3 frontend builds', False, sdl.stderr[-300:])
        else:
            env = dict(os.environ, SDL_VIDEO_DRIVER='dummy')
            r = run([EMU/'pyro32-sdl', '--virtual', *args], env=env)
            check('SDL3 frontend: runs plasma with the same frames (dummy video driver)',
                  r.returncode == 0 and hashes(r.stderr) == hashes(a.stderr), r.stderr[-300:])

        engine = Path(os.environ.get('PYRO_ENGINE', work/'doom.hex'))
        if 'PYRO_ENGINE' not in os.environ:
            from build_engine import build
            build(engine)
        r = run([emu, '--data-dir', work/'doom-data', '--max-cycles', '100000000', engine])
        check('engine: boots on the platform and asks for the IWAD', r.returncode == 255 and
              'Doom Generic' in r.stdout and "IWAD file 'doom1.wad' not found!" in r.stdout,
              r.stdout[-300:] + r.stderr[-300:])
        iwad = Path(os.environ.get('PYRO_IWAD', ROOT/'offline/iwads/doom1.wad'))
        if iwad.is_file():
            start = [f'{f}:enter' for f in (3, 5, 7, 9)]
            walk = start + ['25:+up', '29:-up']
            play = walk + ['30:+fire', '34:-fire', '36:f2', '38:enter',
                           '40:p', '41:y', '42:r', '43:o', '44:enter', '55:f3', '57:enter']
            saves = work/'doom-play'

            def replay(keys, count, folder, runner=emu, extra=(), image=engine):
                return run([runner, '--virtual', '--frame-ms', '100', '--iwad', iwad,
                            '--data-dir', folder, '--max-frames', count, '--frame-hash',
                            '--max-cycles', '12000000000', *extra,
                            *[a for k in keys for a in ('--key', k)], image],
                           env=dict(os.environ, SDL_VIDEO_DRIVER='dummy'), timeout=300)

            watches = [a for n in ('gameepisode', 'gamemap', 'usergame', 'leveltime')
                       for a in ('--watch', n)]
            title = work/'title.png'
            r = replay(play, 80, saves, extra=['--debug', '--strict-uninit', '--dump-frame', f'1:{title}', *watches])
            frames = hashes(r.stderr)
            state = {(int(f), n): int(v) for f, n, v in
                     re.findall(r'^watch (\d+) (\w+) (\d+)$', r.stderr, re.M)}
            check('engine: 80 frames with stack and null checks', r.returncode == 0 and
                  len(frames) == 80, r.stdout[-300:] + r.stderr[-900:])
            if hashlib.sha256(iwad.read_bytes()).hexdigest().startswith('1d7d43be501e67d9'):
                golden = {(640, 400): '7a1cfa395596e375', (320, 200): 'd648c520c080b7f2'}
                size = png_pixels(title)[:2] if title.exists() else None
                check('engine: shareware title size and golden hash',
                      size in golden and frames[:1] == [golden[size]], (size, frames[:1]))
            check('engine: started E1M1', all(state.get((25, n)) == 1
                  for n in ('gameepisode', 'gamemap', 'usergame')))
            still = hashes(replay(start, 29, work/'still').stderr)
            check('engine: walking changes the view', len(still) == 29 and
                  still[:25] == frames[:25] and still[28:] != frames[28:29])
            if not sdl.returncode:
                control = replay(walk, 34, work/'walk', EMU/'pyro32-sdl')
                moving = hashes(control.stderr)
                check('engine: SDL reproduces movement until the fire key changes the view',
                      control.returncode == 0 and len(moving) == 34 and
                      moving[:30] == frames[:30] and moving[30:] != frames[30:34],
                      control.stderr[-300:])
            save = saves/'.savegame/doomsav0.dsg'
            data = save.read_bytes() if save.is_file() else b''
            check('engine: saved slot 0 through storage',
                  data.startswith(b'PYRO') and data.endswith(b'\x1d'), len(data))
            before, restored, later = [state.get((f, 'leveltime'), 0) for f in (57, 58, 80)]
            check('engine: F3 restores an earlier level time and play resumes',
                  before > restored > 0 and later > restored, (before, restored, later))
            if 'PYRO_REFERENCE' in os.environ:
                baseline = work/'reference'
                ref = replay(play, 80, baseline, extra=watches, image=os.environ['PYRO_REFERENCE'])
                saved = baseline/'.savegame/doomsav0.dsg'
                check('engine: optimized frames, game state and save match -O0',
                      ref.returncode == 0 and hashes(ref.stderr) == frames and
                      re.findall(r'^watch .*', ref.stderr, re.M) == re.findall(r'^watch .*', r.stderr, re.M)
                      and saved.is_file() and equivalent_save(saved.read_bytes(), data, engine,
                                                             os.environ['PYRO_REFERENCE']), ref.stderr[-300:])
        else:
            print('skip engine gameplay: no IWAD (set PYRO_IWAD)')

    print(f'{len(failures)} failed' if failures else 'all platform checks passed')
    sys.exit(1 if failures else 0)


if __name__ == '__main__':
    main()
