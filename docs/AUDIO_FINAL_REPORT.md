# Pyro audio: final report

**Branch.** `audio` at `b0909b8`, based on main `4df3cfd`. Not merged and not pushed. Audio is complete for SDK 1.0, and no further audio features are planned.

## What exists

| Part | Where | Runs on |
|---|---|---|
| Audio extension v1 (PCM ring at MMIO 0x200–0x2ff) | `docs/AUDIO_SPEC.md`, `emu/audio.c` | Host device |
| SDL3 playback, WAV/hash/trace capture | `emu/frontend_sdl.c`, `emu/run.c` | Host |
| Ring helpers | `emu/audio/guest/pcm.c` | Pyro-32 |
| Doom sound effects (DMX decode, resample, pan, 16-channel mix) | `emu/audio/guest/doom_sound.c` | Pyro-32 |
| Doom music (MUS sequencer, OPL2-style FM, GENMIDI) | `emu/audio/guest/opl_music.c` | Pyro-32 |
| Demos | `emu/audio/demos/tone.c`, `wadsfx.c`, `fm.c` | Pyro-32 |

**Division of work.** The host only plays or records finished PCM frames. Every sample is generated and mixed by native Pyro-32 code, built with the unchanged compiler.

## Commits

| Commit | Content |
|---|---|
| a1292e5 | Audio extension, SDL3 output, capture, Doom sound effects |
| 3cb6c6f | Power-of-two ring, so slots survive the 2³² counter wrap |
| c6386d8 | Device, demo, SDL and Doom tests |
| 90e6838 | SDL device report; SDL backlog capped at 80 ms |
| cee2e70 | MUS player and FM synthesiser, `fm.c` demo |
| a1c9858 | Doom music module; `-nomusic`/`-nosfx` builds |
| bd56f6e | Music tests and `bench.py` |
| d6d43bc | OPL tremolo and vibrato |
| cb466b1 | Music documentation |
| b0909b8 | Spec clarifications (documentation only) |

**Review.** All commits were reviewed for this report. One defect was found and fixed during development, before cee2e70 was committed: unused voices started at full level instead of silent. No open defects are known.

## Verification

All runs used the offline cache with the network denied.

| Check | Audio branch `b0909b8` | Trial merge onto main `c7bfa7d` |
|---|---|---|
| `scripts/offline.sh test` (459/459 emulator–RTL, platform and engine) | passed | passed |
| `emu/audio/audio_check.py` | 33/33 | 33/33 |
| `sdk/tests/check.py` | — | passed |
| `apps/app.py --test` | — | passed |
| `make -C emu validate` (quick) | — | 35/35 |

**Determinism.** These hashes repeat exactly between runs, and between independent builds in the two trees:

| Image | Video, 120 frames, scripted keys | Audio hash |
|---|---|---|
| Silent engine | `75ed75126372d1c5` | — |
| Effects only | `75ed75126372d1c5` | `d445110fccd7a8c9` |
| Effects and music | `75ed75126372d1c5` | `d3994934ec19410f` |
| `fm.c` demo (1,233,404 frames) | — | `10d93ae7f1d3fa2d` |

**Video is unchanged by audio.** All three builds produce the same frames, and the silent engine still passes its golden hash in the platform checks.

**Correctness evidence:**
- The PCM demos match Python models sample for sample.
- The Doom gunshot equals DSPISTOL decoded and panned.
- Music on Pyro is bit-identical to a host build of the same C.
- MUS tick, event, note and loop counts match an independent Python reader.
- Measured pitch is 261.9 Hz for C4.
- Ticks run at 140 Hz against frames written.
- Doom has no underruns headless, and none after startup in real time.

**Listening.** Physical playback was **not** confirmed. The checks show the device, the stream and the arithmetic are correct; they say nothing about how the result sounds. The user must confirm by listening.

## MMIO specification review

The spec was checked line by line against `emu/audio.c` and `audio_test.c`. Every refusal and default in the code matches the spec. Five points were stated implicitly or not at all; `b0909b8` documents them without changing behaviour:
1. RESET must be written alone, and only while stopped. Clearing RUN stops output but keeps the counters.
2. BUF and FRAMES default to 0, so they must be set before RUN.
3. Moving WRITE back towards READ withdraws frames that have not been played yet.
4. All four counters wrap modulo 2³², and a refused access stops the machine (status 3 in the reference emulator).
5. The stale "Music: not part of v1" section now says that music is guest software, with no register reserved for it.

**No inconsistencies remain** between the spec, the header (`pyro_audio.h`) and the device.

## ABI and ISA compatibility

| Concern | Finding |
|---|---|
| ISA and RTL | Unchanged. The audio code is ordinary C compiled by the unchanged `cc.py`; `rtl/` and `pyro32/` are untouched on the branch. |
| Platform ABI v1 | Unchanged. The extension uses the previously unused offsets 0x200–0x2ff. A v1 guest runs identically with and without the device (tested). |
| Audio guest on a v1 host | Refused at 0x200, and the machine stops, by design. Probing is not safe on v1 hosts, so the SDK should declare `audio-v1` in an app manifest (`SDK_ARCHITECTURE.md`). |
| RTL simulation | The testbench has no audio device, so audio guests cannot run there. CPU behaviour is covered by the emulator–RTL difftest instead. |
| Emulator hooks | `platform.c` gained an extension range and `pyro_platform_us`, `pyro_platform_refuse` and `pyro_platform_ram`, with no change to existing registers. |
| Merge with main | `git merge-tree` reports 3 textual conflicts. The trial resolution is mechanical: keep both blocks, and keep main's BGRX32 texture comment.<br>• `emu/run.c`: exit reports, main's stack/RAM dump and audio's summary<br>• `emu/frontend_sdl.c`: header comment<br>• `emu/README.md`: bullets<br>The resolved tree passed every suite above. |
| Header placement | `pyro_audio.h` and `pcm.h` live under `emu/audio/` instead of the guest include path. They should move in SDK milestone S5. |

## Remaining limitations

These are documented, not scheduled. Details are in `emu/audio/README.md`.

**Device and host:**
- No safe capability probe on v1 hosts.
- About 0.1–0.2 s of startup underrun in real time, while the IWAD loads.
- About 225 ms from a game event to the speaker: guest queue 139 ms, SDL about 66 ms (capped at 80 ms), plus the device buffer.
- At startup only, frames beyond the 80 ms SDL cap are dropped from playback. Capture is unaffected.

**Sound effects.** Nearest-neighbour resampling, 11,025 Hz output, 16 channels.

**Music:**
- **Synthesis rate.** 11,025 Hz instead of the OPL's 49,716 Hz, so bright patches alias and feedback timbres differ.
- **Envelopes.** They step every 0.73 ms, with a modelled attack curve.
- **Reconstructed tables.** The DMX frequency and volume tables were rebuilt from formulas.
- **Assumed defaults.** Shallow LFO depths.
- **Controllers.** Pan, expression and the pedals are ignored.
- **Pause.** Pause freezes the music instead of silencing it.
- **Mix.** The music-to-effects balance was chosen, not measured.
- **Cost.** +5.1% cycles per frame at 35 FPS pacing, plus 77 KB of tables.
- **Evidence.** Accuracy has been checked against models and properties, not against OPL2 hardware recordings.
