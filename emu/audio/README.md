# Pyro audio

PCM output for the virtual Pyro computer. The register contract is in [docs/AUDIO_SPEC.md](../../docs/AUDIO_SPEC.md). Pyro-32 code generates and mixes every sample, Doom's music included; the host device ([../audio.c](../audio.c)) only drains the ring at the configured rate.

Doom with sound effects and music on macOS, from the repository root:

```sh
scripts/offline.sh run make -C emu all
scripts/offline.sh run python3 emu/audio/build_doom.py            # build/doom-audio.hex
emu/pyro32-sdl --iwad offline/iwads/doom1.wad --data-dir build/doom-data build/doom-audio.hex
```

- **Volume.** `--volume 0..100` sets the host gain. The in-game Sound Volume menu sets the guest effect and music levels.
- **One module only.** `build_doom.py --no-music` or `--no-sfx` builds an image that passes `-nomusic` or `-nosfx` to the engine.
- **Output device.** At start, `pyro32-sdl` prints the SDL driver and device; at exit it prints frames sent and the SDL queue depth.
- **Headless.** `emu/pyro32-run ... --audio-wav out.wav --audio-hash --audio-trace build/doom-audio.hex` records instead of playing.

## Layout

| Path | Role |
|---|---|
| `pyro_audio.h` | Register offsets and limits, shared by host and guest |
| `guest/pcm.c` | Guest ring helpers: open, space, commit, drain |
| `guest/doom_sound.c` | DoomGeneric `DG_sound_module` (decoding, panning and mixing) and `DG_music_module` |
| `guest/opl_music.c` | MUS sequencer and OPL2-style FM synthesiser, integer only |
| `gen_tables.py` | Generates `guest/opl_tables.h` (log-sin/exp, F-numbers, envelope rates) from formulas |
| `guest/adapter.c` | Includes `pyro32/guest.c` unchanged and refills audio before each present |
| `build_doom.py` | Same engine and options as `pyro32/build_engine.py`, plus `FEATURE_SOUND` and the files above |
| `demos/tone.c` | Generated notes at two rates, half volume and a forced underrun |
| `demos/wadsfx.c` | Reads DSPISTOL and DSSHOTGN from the WAD through storage and mixes four panned voices |
| `demos/fm.c` | Built-in MUS score, 100 s of D_E1M1 and D_INTROA from the WAD; `-DHOST_REFERENCE` builds the test reference |
| `bench.py` | Cycles per frame for no audio, effects, music, and both |

## Doom sound effects

- **Mixer.** DMX lumps are decoded on first use and resampled to 11,025 Hz with 16.16 nearest-neighbour stepping. The mixer has 16 channels. Each channel pans with chocolate-doom's `(254−sep)·vol/127` law, and the sum is saturated to 16 bits.
- **Latency.** The ring holds 4,096 frames and the mixer keeps 1,536 frames (139 ms) queued.
- **Refills.** The engine refills the ring once per game frame, and the adapter refills it again before every present. Screen wipes present frames without running the sound update, so without the second refill sound would stop during wipes.
- **Cost.** E1M1 gameplay rose from 3,900,438 to 4,055,014 cycles per frame at 100 ms of audio per frame. That is about 140 cycles per output frame, under 1% of emulator speed in real time.
- **Game state.** Unchanged. `s_sound.c` draws no random numbers, and video frames match the silent build.

## Music

Doom's music is stored as MUS lumps (13 in the shareware WAD). DMX played them on an OPL2 using the instruments in the IWAD's GENMIDI lump (`#OPL_II#`, 175 instruments, 36 bytes each). `opl_music.c` performs both steps on Pyro-32 and adds the result into the effect mixer's blocks, so there is one stream, one queue and one clamp.

- **Sequencer.**
  - Reads MUS events (release, play with velocity, pitch wheel, system events 10/11/14, controllers 0 program and 3 volume, measure end, score end) at 140 Hz.
  - Tick boundaries come from a 16.16 frame counter (78.75 frames per tick), so timing depends only on frames rendered.
  - Looping restarts at the score start.
  - Channel 15 is percussion: key *k* plays instrument 128 + *k* − 35.
- **Voices.**
  - Nine two-operator voices, like the OPL2.
  - Double-voice instruments take two voices, the second detuned by GENMIDI's fine-tune byte.
  - Allocation takes a silent voice, then the longest-released one, then steals from the highest channel with second voices first, as Chocolate Doom's DMX model does.
  - Fixed-note instruments (most percussion) ignore the key.
- **Pitch.**
  - DMX's frequency index is 64 + 32·note + bend, in 1/32 semitones, with octaves above 284.
  - It maps to an F-number and block, then to a 32-bit phase step at 11,025 Hz.
  - The chip's frequency quantisation is therefore kept: MUS note 60 on the GENMIDI piano (MULT ½) measures 261.9 Hz.
- **Operators.** Each operator works like the YM3812 data path:
  - A 10-bit phase indexes a log-sin table.
  - The envelope, total level, key-scale level and tremolo add in 1/256-octave units.
  - An exponent table returns the signed output.
  - The four OPL2 waveforms are included.
  - Modulator feedback is (previous + current) >> (9 − FB). The connection is FM or additive.
  - One lookup per operator sample, with no branches.
- **Envelopes.**
  - ADSR at the YM3812's rates (attack 2.83 s down to instant, decay and release 39.3 s at 96 dB), with key-scale rate and sustained or percussive (EGT) modes.
  - They advance once per 8 frames (0.73 ms).
  - Tremolo (3.7 Hz) and vibrato (6.1 Hz) use the chip's shallow depths.
- **Volume.**
  - Carrier level = 63 − (vel × 2·(chan + 1)) / 512, after a DMX-style 0–127 curve, where chan is channel volume × music volume / 127.
  - Additive modulators follow the carrier.
  - Music is mono, as on the OPL2.

**Why fixed-point at 11,025 Hz rather than an accurate OPL core.** A cycle-accurate core (Nuked-OPL3 style) runs all 18 operator slots and the envelope generator at 49,716 Hz, then resamples. That is about 4.5× the samples and a heavier per-sample path, so about 5–8× this synthesiser's measured cost: roughly 25–40% of the frame budget instead of 5%. The table design keeps the OPL's arithmetic but synthesises at the stream rate. See the limitations below for what this costs musically.

### Benchmarks

`bench.py`: 400 frames, 28 ms of virtual time per frame (about 35 FPS, so each frame mixes 309 audio frames as real-time play would), measured over the gameplay frames 100–400.

| Configuration | Cycles/frame | vs none | Host FPS | Underruns |
|---|---:|---:|---:|---:|
| No audio | 2,919,492 | — | 65.0 | — |
| Effects only (`-nomusic`) | 2,956,567 | +1.3% | 64.0 | 0 |
| Music only (`-nosfx`) | 3,067,216 | +5.1% | 61.5 | 0 |
| Effects and music | 3,076,255 | +5.4% | 61.3 | 0 |

- **Music cost.** About 148 k cycles per frame, roughly 5.2 M instructions per second of music. That is about 80 cycles per voice-frame; D_E1M1 averages 6.5 sounding voices.
- **Memory.** Music adds 9 KB of code and 77 KB of tables (EXPS is 64 KB, the price of the branch-free lookup), plus under 2 KB of state. The MUS and GENMIDI lumps stay in the WAD cache.
- **Host speed.** The emulator runs at 189 MIPS, so Doom with music still runs at 61 FPS headless, well above the 35 Hz game rate.

### Limitations

- **Synthesis rate.** Synthesis runs at 11,025 Hz rather than the OPL's 49,716 Hz.
  - Partials above 5.5 kHz alias, mostly on bright FM patches with high MULT or feedback.
  - Feedback has a one-sample delay at the lower rate, so heavily fed-back timbres differ from the chip.
  - This was chosen for cost; the synthesiser would run at 22,050 Hz for about twice the cycles, with the effects resampled to match.
- **Envelopes.** They step every 0.73 ms, and the attack is an exponential model calibrated to the chip's attack times rather than its increment pattern.
- **Reconstructed tables.**
  - The DMX frequency curve is built from its formula, so F-numbers may differ from DMX's table by ±1.
  - The note-volume curve is a smooth fit of DMX's table, not a copy.
  - A negative output is −x rather than the chip's one's complement (one LSB).
- **LFO depths.** The depths assume DMX leaves register 0xBD at 0 (shallow tremolo and vibrato).
- **Controllers.** Pan, expression, modulation and the sustain and soft pedals are ignored.
- **Pause.** Pause freezes the music rather than silencing the voices.
- **Balance.** A full-scale voice peaks at ±8,168. The music level next to the effects is a choice, not measured from DMX.
- **Accuracy evidence.** Correctness is checked against models and properties: event timing, pitch, release, and bit-identity with the host build of the same C. No recording of real OPL2 hardware was compared, and audible quality still needs a listener.

## Real SDL playback

`pyro32-sdl` opens the default SDL3 output lazily at the guest's first RUN. On this Mac, SDL used `coreaudio` to the default device at 44,100 Hz with a 1,024-frame device buffer, and resampled the 11,025 Hz guest stream.

- **Startup underruns.** In real time, IWAD loading outlasts the primed queue, so 0.07–0.2 s of underrun happens before the first presented frame. That is the startup silence.
- **During play.** None. A 1,200-frame CoreAudio run with music (27.6 s) had no underruns after startup; neither did the dummy-driver check.
- **Latency.**
  - About 225 ms from a game event to the speaker: guest queue 139 ms, plus an SDL queue averaging 66 ms, plus the device buffer.
  - The SDL queue is capped at 80 ms. When CoreAudio starts pulling late, frames beyond that are dropped, at startup only; previously that lag stayed queued for the whole session.
- **Not yet confirmed.** These runs show the device and stream working, not that a listener heard correct sound.

## Tests

`make -C emu test` runs the device tests and `audio_check.py` alongside the existing platform checks and RTL difftest.

- **`audio_test.c`** covers every register refusal, the v1 host, exact µs→frame timing over an hour, underruns, the counter wrap, volume rounding, stop/restart and never-written frames.
- **`audio_check.py`** checks:
  - both PCM demos against Python models, sample for sample
  - music:
    - Pyro output bit-identical to the host build of the same C over 1.2 M frames
    - ticks, events, notes and loops against an independent Python MUS reader, including D_E1M1's loop at 96 s and D_INTROA's end
    - piano pitch, and release after the score ends
  - SDL3 playback with dummy drivers, deterministic and real-time
  - v1 compatibility in both directions
  - Doom with `-nomusic`: identical video, deterministic output and no underruns from boot through wipes and play, plus a constant 139 ms queue. The gunshot must equal DSPISTOL decoded on Pyro. When music was added, this build's audio and frame hashes were checked by hand against the pre-music build 90e6838, and were identical.
  - Doom with music:
    - the same video and queue guarantees, with no underruns
    - title music present where the `-nomusic` build is silent
    - 140 Hz music ticks against frames written
    - real-time SDL play without underruns after startup
