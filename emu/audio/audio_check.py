"""Audio checks, device first: register tests, native demos compared sample by
sample with Python models, SDL3 playback (dummy drivers), v1 compatibility,
then native music and Doom sound effects and music when the IWAD is present.

    scripts/offline.sh run make -C emu all audio_test
    scripts/offline.sh run python3 emu/audio/audio_check.py
"""
import hashlib
import os
from pathlib import Path
import re
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
EMU, AUDIO = ROOT/'emu', ROOT/'emu/audio'
WORK = ROOT/'build/audio-check'
IWAD = Path(os.environ.get('PYRO_IWAD', ROOT/'offline/iwads/doom1.wad'))
DUMMY = dict(os.environ, SDL_VIDEO_DRIVER='dummy', SDL_AUDIO_DRIVER='dummy')
sys.path.insert(0, str(ROOT/'pyro32'))
from cc import compile_c  # noqa: E402

failures = []


def check(name, ok, detail=''):
    print(('ok   ' if ok else 'FAIL ') + name + ('' if ok else f'\n     {detail}'), flush=True)
    if not ok:
        failures.append(name)
    return ok


def run(args, **kw):
    return subprocess.run([str(a) for a in args], capture_output=True, text=True, **kw)


def image(sources, out, opt=0):
    p = compile_c(sources, full=True, opt=opt)
    p.save(out)
    names = [('code', i*4, k) for k, i in p.labels.items() if ':' not in k and not k.startswith('.')]
    out.with_suffix('.map').write_text(''.join(f'{k} {a:08x} {n}\n' for k, a, n in sorted(names)))
    return out


def wav(path):
    data = path.read_bytes()
    rate = struct.unpack_from('<I', data, 24)[0]
    pcm = struct.unpack(f'<{(len(data) - 44) // 2}h', data[44:])
    return rate, list(zip(pcm[0::2], pcm[1::2]))


def summary(stderr):
    m = re.search(r'audio (\d+) frames at (\d+) Hz, (\d+) underrun frames(?:, hash ([0-9a-f]+))?', stderr)
    return (int(m[1]), int(m[2]), int(m[3]), m[4]) if m else None


# ---------------------------------------------------------------- models of the demos

def tone_model(rate, freq, frames, volume):
    step, phase, out = (freq << 32) // rate, 0, []
    for made in range(frames):
        x = phase >> 16
        tri = 2*x - 32768 if x < 32768 else 98303 - 2*x
        left = frames - made
        env = made if made < 256 else left if left < 256 else 256
        s = (tri * env) >> 10
        out.append(((s * volume) >> 8, ((-s >> 1) * volume) >> 8))
        phase = (phase + step) & 0xffffffff
    return out


def check_tone(capture, stdout, exact=True):
    notes = [tuple(map(int, m)) for m in re.findall(
        r'note rate (\d+) freq (\d+) frames (\d+) volume (\d+) read (\d+) underrun (\d+) time (\d+)', stdout)]
    if not check(f'tone: 7 notes reported ({"virtual" if exact else "real"} time)', len(notes) == 7, stdout):
        return
    pos, problems = 0, []
    for i, (rate, freq, frames, volume, read, under, time) in enumerate(notes):
        model, got = tone_model(rate, freq, frames, volume), capture[pos:pos + time]
        if read != frames or time != frames + under:
            problems.append((i, 'counters', read, under, time))
        if exact and i < 6:          # full ring prefilled: notes play whole, then trailing silence
            if got != model + [(0, 0)] * under:
                problems.append((i, 'samples'))
        elif exact:                  # stall: first half, a silent gap, second half, silence
            half = frames // 2
            gap = next((g for g in range(under + 1) if got[half + g:half + g + 1] == model[half:half + 1]), None)
            if got[:half] != model[:half] or gap is None or \
                    got[half + gap:half + gap + frames - half] != model[half:] or \
                    any(f != (0, 0) for f in got[half:half + gap] + got[half + gap + frames - half:]):
                problems.append((i, 'stall samples', gap))
            elif gap < 2205 - 2000:  # 100 ms at 22050 Hz minus the 2000 queued frames
                problems.append((i, 'stall gap too short', gap))
        else:                        # real time: same non-silent samples in the same order
            if [f for f in got if f != (0, 0)] != [f for f in model if f != (0, 0)]:
                problems.append((i, 'samples'))
        pos += time
    check(f'tone: rates 22050/44100, volume 128, drain and underrun match the model '
          f'({pos} frames)', not problems and pos == len(capture), (problems, pos, len(capture)))


def wad_lumps(names):
    data = IWAD.read_bytes()
    n, off = struct.unpack_from('<II', data, 4)
    out = {}
    for i in range(n):
        pos, size, name = struct.unpack_from('<II8s', data, off + 16*i)
        name = name.rstrip(b'\0').decode()
        if name in names:
            lump = data[pos:pos + size]
            length = struct.unpack_from('<I', lump, 4)[0]
            out[name] = lump[8 + 16:8 + length - 16]
    return out


def wadsfx_model():
    rate, s = 11025, wad_lumps({'DSPISTOL', 'DSSHOTGN'})
    pistol, shotgun = s['DSPISTOL'], s['DSSHOTGN']
    voices = [(pistol, 0, 254, 0), (shotgun, rate, 0, 254),
              (pistol, 2*rate, 127, 127), (shotgun, 2*rate + 2000, 127, 127)]
    total = 2*rate + 2000 + len(shotgun) + rate//4
    clamp = lambda v: max(-32768, min(32767, v))  # noqa: E731
    out = []
    for f in range(total):
        l = r = 0
        for data, start, gl, gr in voices:
            if start <= f < start + len(data):
                v = data[f - start] - 128
                l, r = l + v*gl, r + v*gr
        out.append((clamp(l), clamp(r)))
    return out


OPL_TICK = 11025 * 65536 // 140      # 16.16 frames per MUS tick, as opl_tables.h


def mus_model(mus, ticks, looping):
    """Independent MUS reader: events, notes and loops in the first `ticks`
    140 Hz ticks, and the tick of the score end when not looping."""
    length, start = struct.unpack_from('<HH', mus, 4)
    score = mus[start:start + length]
    pos = wait = events = notes = loops = 0
    for t in range(ticks):
        if wait:
            wait -= 1
            if wait:
                continue
        while not wait:
            b = score[pos]
            pos, events, kind, last = pos + 1, events + 1, b >> 4 & 7, b & 0x80
            if kind == 1:
                pos, notes = pos + 1 + (score[pos] >> 7), notes + 1
            elif kind in (0, 2, 3):
                pos += 1
            elif kind == 4:
                pos += 2
            elif kind >= 6:
                if not looping:
                    return events, notes, loops, t
                pos, loops, last = 0, loops + 1, 0
            if last:
                d = 0
                while True:
                    x = score[pos]
                    pos, d = pos + 1, d << 7 | x & 127
                    if not x & 128:
                        break
                wait = d
    return events, notes, loops, None


def builtin_score():
    """The event bytes of demos/fm.c's built-in score, as a MUS lump."""
    src = (AUDIO/'demos/fm.c').read_text()
    body = re.search(r'events\[\] = \{(.*?)\};', src, re.S)[1]
    events = bytes(eval(x) for x in body.replace('\n', ' ').split(',') if x.strip())
    return b'MUS\x1a' + struct.pack('<6H', len(events), 16, 3, 0, 0, 0) + events


def raw_lump(name):
    data = IWAD.read_bytes()
    n, off = struct.unpack_from('<II', data, 4)
    for i in range(n):
        pos, size, lname = struct.unpack_from('<II8s', data, off + 16*i)
        if lname.rstrip(b'\0').decode() == name:
            return data[pos:pos + size]


def pitch(samples, rate=11025):
    """Fundamental by autocorrelation, refined over ten periods."""
    def r(lag):
        return sum(a * b for a, b in zip(samples, samples[lag:]))
    lag = max(range(20, 120), key=r)
    lag10 = max(range(10 * lag - 12, 10 * lag + 13), key=r)
    return rate * 10 / lag10


# ---------------------------------------------------------------- checks

def devices():
    r = run([EMU/'audio_test'])
    check('device: audio_test (registers, timing, underrun, wrap, volume, v1 host)',
          r.returncode == 0, r.stdout + r.stderr)


def demos():
    tone = image([AUDIO/'demos/tone.c', AUDIO/'guest/pcm.c'], WORK/'tone.hex')
    r = run([EMU/'pyro32-run', '--audio-wav', WORK/'tone.wav', '--audio-hash', tone])
    check('tone: runs headless', r.returncode == 0, r.stdout + r.stderr[-300:])
    rate, capture = wav(WORK/'tone.wav')
    check_tone(capture, r.stdout)
    again = run([EMU/'pyro32-run', '--audio-hash', tone])
    check('tone: capture is deterministic', summary(again.stderr) == summary(r.stderr) and
          summary(r.stderr) is not None, (summary(r.stderr), summary(again.stderr)))

    sdl = run([EMU/'pyro32-sdl', '--virtual', '--audio-hash', tone], env=DUMMY, timeout=120)
    check('SDL3: plays tone through an audio stream with the same output (dummy drivers)',
          sdl.returncode == 0 and summary(sdl.stderr) == summary(r.stderr) and
          'no audio output' not in sdl.stderr, sdl.stderr[-300:])
    rt = run([EMU/'pyro32-sdl', '--realtime', '--volume', '50', '--audio-wav', WORK/'tone-rt.wav',
              '--audio-hash', tone], env=DUMMY, timeout=120)
    m = re.search(r'after \d+ cycles, \d+ frames, ([\d.]+) s', rt.stderr)
    expect = sum(n / r_ for r_, n in ((22050, 5512*5 + 4000), (44100, 11025)))
    check(f'SDL3: real-time playback is paced by the host clock ({m and m[1]} s for {expect:.2f} s)',
          rt.returncode == 0 and m is not None and float(m[1]) >= 0.9 * expect, rt.stderr[-300:])
    if (WORK/'tone-rt.wav').exists():
        check_tone(wav(WORK/'tone-rt.wav')[1], rt.stdout, exact=False)

    v1 = run([EMU/'pyro32-run', '--no-audio', tone])
    check('v1 host: an audio guest stops with a refused MMIO access at 0x200',
          v1.returncode == 3 and 'MMIO access refused' in v1.stderr and '0x200' in v1.stderr,
          v1.stderr[-300:])
    hello = image([EMU/'demos/hello.c'], WORK/'hello.hex')
    a, b = run([EMU/'pyro32-run', hello]), run([EMU/'pyro32-run', '--no-audio', hello])
    check('v1 guest: identical with and without the audio device',
          a.returncode == b.returncode and a.stdout == b.stdout and a.stdout and
          'audio' not in a.stderr, a.stderr[-200:])

    if IWAD.is_file():
        sfx = image([AUDIO/'demos/wadsfx.c', AUDIO/'guest/pcm.c'], WORK/'wadsfx.hex')
        r = run([EMU/'pyro32-run', '--iwad', IWAD, '--audio-wav', WORK/'wadsfx.wav', sfx])
        m = re.search(r'mixed (\d+) frames, underrun (\d+)', r.stdout)
        got = wav(WORK/'wadsfx.wav')[1]
        model = wadsfx_model()
        check(f'wadsfx: four voices from the WAD mixed on Pyro match the model ({len(model)} frames)',
              r.returncode == 0 and m is not None and
              got == model + [(0, 0)] * int(m[2]), (r.stdout, len(got), len(model)))


def music():
    """demos/fm.c: built-in score, 100 s of D_E1M1 and D_INTROA from the IWAD."""
    fm = image([AUDIO/'demos/fm.c', AUDIO/'guest/opl_music.c', AUDIO/'guest/pcm.c'], WORK/'fm.hex', opt=9)
    r = run([EMU/'pyro32-run', '--iwad', IWAD, '--audio-wav', WORK/'fm.wav', '--audio-hash', fm],
            timeout=600)
    check('music: FM demo runs headless', r.returncode == 0, r.stdout + r.stderr[-300:])
    stats = {m[0]: tuple(map(int, m[1:])) for m in re.findall(
        r'^score (\S+) frames (\d+) ticks (\d+) events (\d+) loops (\d+) notes (\d+) '
        r'stolen (\d+) voice_frames (\d+)$', r.stdout, re.M)}
    under = re.search(r'^underrun (\d+)$', r.stdout, re.M)
    capture = wav(WORK/'fm.wav')[1]

    # The same C compiled for the host is the reference for the Pyro output.
    host = WORK/'fm_host'
    cc = run(['cc', '-O2', '-DHOST_REFERENCE', '-o', host, AUDIO/'demos/fm.c', AUDIO/'guest/opl_music.c'])
    ref = subprocess.run([str(host), str(IWAD)], capture_output=True)
    pcm = struct.unpack(f'<{len(ref.stdout) // 2}h', ref.stdout)
    model = list(zip(pcm[0::2], pcm[1::2]))
    check(f'music: Pyro synthesis is bit-identical to the host build of the same C ({len(model)} frames)',
          cc.returncode == 0 and under is not None and model and
          capture == model + [(0, 0)] * int(under[1]), (cc.stderr[-200:], len(capture), len(model)))
    check('music: no underruns while streaming (only the final drain)',
          under is not None and int(under[1]) <= 8, under and under[1])
    again = run([EMU/'pyro32-run', '--iwad', IWAD, '--audio-hash', fm], timeout=600)
    check('music: capture is deterministic', summary(again.stderr) == summary(r.stderr) and
          summary(r.stderr) is not None, (summary(r.stderr), summary(again.stderr)))

    # Timing: ticks follow the frame count at 140 Hz; events, notes and loops
    # agree with the Python MUS reader.
    for name, mus, looping in (('builtin', builtin_score(), True), ('D_E1M1', raw_lump('D_E1M1'), True),
                               ('D_INTROA', raw_lump('D_INTROA'), False)):
        got = stats.get(name)
        if got is None:
            check(f'music: {name} reported', False, r.stdout[-300:])
            continue
        frames, ticks, events, loops, notes = got[:5]
        expect = -(-frames * 65536 // OPL_TICK)
        model_ev = mus_model(mus, 10**7 if not looping else expect, looping)
        if not looping:
            end = model_ev[3]
            ok = ticks == end + 1 and -(-end * OPL_TICK // 65536) < frames <= -(-end * OPL_TICK // 65536) + 256
            check(f'music: {name} stops at its end, tick {end} ({end / 140:.2f} s), not looping',
                  ok and (events, notes) == model_ev[:2], (got, model_ev))
        else:
            check(f'music: {name} timing, {ticks} ticks in {frames} frames, {events} events, {notes} notes, '
                  f'{loops} loops match the MUS model',
                  ticks == expect and (events, notes, loops) == model_ev[:3], (got, model_ev))
    span = 2756                          # the solo piano C, MUS note 60, first 35 ticks
    f0 = pitch([left for left, right in capture[300:span - 200]])
    check(f'music: solo piano MUS note 60 sounds at {f0:.1f} Hz (C4 261.6 Hz, GENMIDI MULT 1/2)',
          abs(f0 / 261.63 - 1) < 0.005, f0)
    # After D_INTROA ends, its notes release (strings take ~4 s at their RR).
    end = len(model) - 11025
    rms = lambda part: (sum(l * l for l, r in part) / len(part)) ** 0.5  # noqa: E731
    before, after = rms(capture[end - 2205:end]), rms(capture[len(model) - 2205:len(model)])
    check(f'music: notes release after the score ends (RMS {before:.0f} -> {after:.0f} after 1 s)',
          after < before / 3, (before, after))
    if 'D_E1M1' in stats:
        vf = stats['D_E1M1'][6] / stats['D_E1M1'][0]
        print(f'note music cost: {vf:.2f} voices on average in D_E1M1')


def doom():
    sys.path.insert(0, str(AUDIO))
    from build_engine import build as build_silent
    from build_doom import build as build_audio
    silent, audio, full = WORK/'doom.hex', WORK/'doom-sfx.hex', WORK/'doom-audio.hex'
    build_silent(silent)
    build_audio(audio, music=False)     # effects alone: comparable sample by sample
    build_audio(full)
    keys = ['3:enter', '5:enter', '7:enter', '9:enter', '25:+up', '40:-up', '41:+fire', '44:-fire',
            '72:+right', '90:-right', '95:escape', '97:down', '98:enter']

    def play(img, folder, frames=120, extra=()):
        return run([EMU/'pyro32-run', '--virtual', '--frame-ms', 100, '--iwad', IWAD,
                    '--data-dir', WORK/folder, '--max-frames', frames, '--frame-hash', *extra,
                    *[a for k in keys for a in ('--key', k)], img], timeout=600)
    a = play(silent, 'silent')
    b = play(audio, 'sound', extra=['--audio-wav', WORK/'doom.wav', '--audio-hash', '--audio-trace',
                                    '--debug'])
    c = play(audio, 'sound2', extra=['--audio-hash'])
    frames = lambda r: re.findall(r'^frame \d+ ([0-9a-f]+)$', r.stderr, re.M)  # noqa: E731
    check('doom (-nomusic): video frames identical with and without sound (120 frames)',
          a.returncode == b.returncode == 0 and frames(a) == frames(b) and len(frames(a)) == 120,
          b.stderr[-400:])
    s = summary(b.stderr)
    check(f'doom (-nomusic): no underruns through startup, menus, wipe and play ({s and s[0]} frames)',
          s is not None and s[2] == 0 and 'never-written' not in b.stderr, b.stderr[-300:])
    check('doom (-nomusic): audio output is deterministic', s is not None and summary(c.stderr) == s,
          (s, summary(c.stderr)))
    trace = {int(f): tuple(map(int, v)) for f, *v in
             [m.groups() for m in re.finditer(r'^audio (\d+) (\d+) (\d+) (\d+) (\d+)$', b.stderr, re.M)]}
    queued = sorted({w - r_ for r_, w, u, t in trace.values()})
    check(f'doom (-nomusic): the adapter refill leaves exactly 1536 frames (139 ms) queued at every present',
          queued == [1536] and len(trace) == 120, queued[:5])

    # The fire key goes in after frame 41: find the gunshot and compare with DSPISTOL.
    capture = wav(WORK/'doom.wav')[1]
    start = trace[41][3]
    onset = next((i for i in range(start, len(capture)) if capture[i] != (0, 0)), None)
    pistol = wad_lumps({'DSPISTOL'})['DSPISTOL']
    match = None
    for vol in range(1, 128):
        gl, gr = (254 - 128) * vol // 127, 128 * vol // 127
        if onset is not None and all(capture[onset + i] == ((v - 128) * gl, (v - 128) * gr)
                                     for i, v in enumerate(pistol[:2000])):
            match = vol
            break
    check(f'doom: the gunshot is DSPISTOL decoded and panned on Pyro (volume {match})',
          match is not None, (onset, capture[onset:onset + 4] if onset else None))
    if onset is not None:
        delay_ms = (onset - start) * 1000 / 11025
        check(f'doom: gunshot heard {delay_ms:.0f} ms after the key frame (queue 139 ms + one 100 ms frame)',
              0 < delay_ms <= 139 + 100 + 1, delay_ms)

    # Effects and music together.
    m1 = play(full, 'music', extra=['--audio-wav', WORK/'doom-music.wav', '--audio-hash', '--audio-trace',
                                    '--watch', 'mus_stats'])
    m2 = play(full, 'music2', extra=['--audio-hash'])
    s = summary(m1.stderr)
    check('doom with music: video frames identical to the silent build (120 frames)',
          m1.returncode == 0 and frames(a) == frames(m1), m1.stderr[-400:])
    check(f'doom with music: no underruns ({s and s[0]} frames), deterministic',
          s is not None and s[2] == 0 and summary(m2.stderr) == s, (s, summary(m2.stderr)))
    trace = {int(f): tuple(map(int, v)) for f, *v in
             [m.groups() for m in re.finditer(r'^audio (\d+) (\d+) (\d+) (\d+) (\d+)$', m1.stderr, re.M)]}
    queued = sorted({w - r_ for r_, w, u, t in trace.values()})
    check('doom with music: still exactly 1536 frames queued at every present', queued == [1536], queued[:5])
    ticks = {int(f): int(v) for f, v in re.findall(r'^watch (\d+) mus_stats (\d+)$', m1.stderr, re.M)}
    # E1M1 plays from the new game (frame 9) on; its ticks follow the frames written.
    if 30 in ticks and 120 in ticks:
        dt, dw = ticks[120] - ticks[30], trace[120][1] - trace[30][1]
        check(f'doom with music: {dt} music ticks for {dw} frames written (140 Hz at 11025 Hz)',
              abs(dt - dw * 65536 / OPL_TICK) <= 1, (dt, dw))
    else:
        check('doom with music: mus_stats watched', False, m1.stderr[-300:])
    # Frames 1-3 are the title screen: only the title music sounds there.
    cap, sfx_only = wav(WORK/'doom-music.wav')[1], wav(WORK/'doom.wav')[1]
    t1, t3 = trace[1][3], trace[3][3]
    loud = sum(1 for f in cap[t1:t3] if f != (0, 0))
    check(f'doom with music: title music plays ({loud} of {t3 - t1} frames non-zero in frames 1-3, '
          f'silent with -nomusic)', loud > (t3 - t1) // 4 and cap[t3 - 1] != (0, 0) and
          all(f == (0, 0) for f in sfx_only[t1:t3]), loud)

    rt = run([EMU/'pyro32-sdl', '--realtime', '--iwad', IWAD, '--data-dir', WORK/'realtime',
              '--max-frames', 150, '--audio-hash', '--audio-trace',
              *[a for k in keys for a in ('--key', k)], full], env=DUMMY, timeout=300)
    s = summary(rt.stderr)
    m = re.search(r'after \d+ cycles, \d+ frames, ([\d.]+) s', rt.stderr)
    t = {int(f): (int(u), int(tm)) for f, u, tm in
         re.findall(r'^audio (\d+) \d+ \d+ (\d+) (\d+)$', rt.stderr, re.M)}
    # Startup (IWAD loading in real time) may outlast the primed queue; play may not.
    late = t[150][0] - t[20][0] if 20 in t and 150 in t else None
    span = t[150][1] - t[20][1] if late is not None else 0
    check(f'doom: real-time SDL3 play with sound and music, {late} underrun frames in {span} after frame 20 '
          f'({s and s[2]} during startup and play)',
          rt.returncode == 0 and s is not None and m is not None and late is not None and
          late <= 0.01 * span and abs(s[0] / s[1] - float(m[1])) < 0.5 + 0.05 * float(m[1]),
          rt.stderr[-400:])


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    for tool in ('pyro32-run', 'pyro32-sdl', 'audio_test'):
        if not (EMU/tool).exists():
            raise SystemExit(f'build emu/{tool} first: make -C emu all audio_test')
    devices()
    demos()
    if IWAD.is_file():
        music()
        doom()
        print(f'note IWAD sha256 {hashlib.sha256(IWAD.read_bytes()).hexdigest()[:16]}')
    else:
        print('skip doom and wadsfx: no IWAD (set PYRO_IWAD)')
    print(f'{len(failures)} failed' if failures else 'all audio checks passed')
    sys.exit(1 if failures else 0)


if __name__ == '__main__':
    main()
