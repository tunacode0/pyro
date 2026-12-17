# Pyro audio

PCM output for the virtual Pyro computer. The register contract is in [docs/AUDIO_SPEC.md](../../docs/AUDIO_SPEC.md). Pyro-32 code generates and mixes every sample; the host device ([../audio.c](../audio.c)) only drains the ring at the configured rate.

```sh
scripts/offline.sh run make -C emu all
scripts/offline.sh run python3 emu/audio/build_doom.py            # build/doom-audio.hex
emu/pyro32-sdl --iwad offline/iwads/doom1.wad --data-dir build/doom-data build/doom-audio.hex
emu/pyro32-run ... --audio-wav out.wav --audio-hash --audio-trace build/doom-audio.hex
```

## Layout

| Path | Role |
|---|---|
| `pyro_audio.h` | Register offsets and limits, shared by host and guest |
| `guest/pcm.c` | Guest ring helpers: open, space, commit, drain |
| `guest/doom_sound.c` | DoomGeneric `DG_sound_module` (decoding, panning and mixing) plus a silent music module |
| `guest/adapter.c` | Includes `pyro32/guest.c` unchanged and refills audio before each present |
| `build_doom.py` | Same engine and options as `pyro32/build_engine.py`, plus `FEATURE_SOUND` and the files above |
| `demos/tone.c` | Generated notes at two rates, half volume and a forced underrun |
| `demos/wadsfx.c` | Reads DSPISTOL and DSSHOTGN from the WAD through storage and mixes four panned voices |

## Doom sound effects

- **Mixer.** DMX lumps are decoded on first use and resampled to 11,025 Hz with 16.16 nearest-neighbour stepping. The mixer has 16 channels. Each channel pans with chocolate-doom's `(254−sep)·vol/127` law, and the sum is saturated to 16 bits.
- **Latency.** The ring holds 4,096 frames and the mixer keeps 1,536 frames (139 ms) queued.
- **Refills.** The engine refills the ring once per game frame, and the adapter refills it again before every present. Screen wipes present frames without running the sound update, so without the second refill sound would stop during wipes.
- **Cost.** E1M1 gameplay rose from 3,900,438 to 4,055,014 cycles per frame at 100 ms of audio per frame. That is about 140 cycles per output frame, under 1% of emulator speed in real time.
- **Game state.** Unchanged. `s_sound.c` draws no random numbers, and video frames match the silent build.

## Music (future milestone)

Doom stores music as MUS lumps. They play on OPL2 FM voices described by the GENMIDI lump.

- **Recommended: a native OPL2-style FM synthesiser.** It meets the rule that the guest generates every sample, and the shareware WAD contains everything it needs.
  - Parsing MUS is a small event interpreter, run once per game tic.
  - Synthesis means nine two-operator voices at 11,025 Hz. With phase accumulators, a 1,024-entry sine table and linear envelopes, that is roughly 25–40 instructions per operator sample, about 5–9 M instructions per second. Against the emulator's ~170 MIPS, that would cost about 3–5 FPS at the current 45 FPS.
- **Rejected options:**
  - Host MIDI synthesis would move sound generation to the host.
  - A cycle-exact OPL core (Nuked-OPL3 style) would cost several times more.
- **Steps:**
  - Parse MUS into timed note events, with a test that compares the event sequence against a host parser.
  - Synthesise FM voices with GENMIDI instruments, using a deterministic capture as the golden output.
  - Mix music into the same ring, scaled by the menu music volume.

## Tests

`make -C emu test` runs the device tests and `audio_check.py` alongside the existing platform checks and RTL difftest.

- **`audio_test.c`** covers every register refusal, the v1 host, exact µs→frame timing over an hour, underruns, the counter wrap, volume rounding, stop/restart and never-written frames.
- **`audio_check.py`** checks:
  - both demos against Python models, sample for sample
  - SDL3 playback with dummy drivers, deterministic and real-time
  - v1 compatibility in both directions
  - Doom: identical video, deterministic output and no underruns from boot through wipes and play, plus a constant 139 ms queue. The gunshot must equal DSPISTOL decoded on Pyro, and real-time SDL play must run without underruns after startup.
