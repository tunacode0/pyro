# Pyro platform audio extension v1

Optional PCM output for the [platform ABI v1](PLATFORM_SPEC.md). Existing registers, addresses and behaviour are unchanged, and v1 guests run as before. The guest synthesises and mixes every sample with native Pyro-32 instructions. The host only plays, or captures, the finished frames. Constants live in `emu/audio/pyro_audio.h`.

## Registers

Offsets are relative to the MMIO base 0xf0000000. All accesses are aligned 32-bit words. Any other access, or an offset in 0x200–0x2ff not listed below, is refused like other invalid MMIO.

| Offset | Name | Access | Contract |
|---|---|---|---|
| 0x200 | ID | R | 0x31445541 (`"AUD1"`) |
| 0x204 | CTRL | RW | Bit 0 RUN. Bit 1 RESET, write-only and reads as 0: written alone (CTRL = 2) while stopped, it zeroes WRITE, READ, UNDERRUN and TIME. Clearing RUN stops output; the counters keep their values. |
| 0x208 | RATE | RW | Frames per second, 4000–48000. Default 11025. |
| 0x20c | BUF | RW | Ring address in RAM, 4-byte aligned, at or above 0x100. Default 0, so it must be set before RUN. |
| 0x210 | FRAMES | RW | Ring capacity in frames, a power of two from 1 to 65536, so slots stay consistent when the 32-bit counters wrap. Default 0, so it must be set before RUN. |
| 0x214 | WRITE | RW | Free-running count of frames the guest has produced. Every write must keep 0 ≤ WRITE − READ ≤ FRAMES, modulo 2³². Moving WRITE back towards READ withdraws frames that have not been played yet. |
| 0x218 | READ | R | Free-running count of frames played |
| 0x21c | VOLUME | RW | Output gain 0–256, where 256 is unity. Default 256. |
| 0x220 | UNDERRUN | R | Silent frames inserted because READ = WRITE while running |
| 0x224 | TIME | R | Frames output, played or silent, since RUN was last set |

RATE, BUF and FRAMES may be written only while stopped. Setting RUN validates the whole ring against RAM. All four counters wrap modulo 2³².

A refused access stops the machine, like any other invalid MMIO access. The reference emulator exits with status 3 and names the register. Refused accesses include an undefined CTRL bit, RESET while running or together with RUN, a value out of range, a configuration write while running, and a WRITE that breaks the ring bound.

## Format and timing

- **Frame layout.** A frame is two signed 16-bit little-endian samples, left then right. Frame *n* lives at `BUF + 4 × (n mod FRAMES)`.
- **Output.** Each output sample is `(sample × VOLUME) >> 8`, using an arithmetic shift.
- **Output clock.** While RUN is set, the device emits `floor(t × RATE / 10⁶)` frames by platform time *t* in microseconds since RUN. Platform time is the clock behind TICKS: virtual time in deterministic runs, the host clock in real-time runs.
- **Underruns.** A frame due while READ = WRITE is output as silence and counted in UNDERRUN.
- **Access ordering.** Every audio register access first emits all frames that are due, so a guest always sees an up-to-date position.
- **Determinism.** Emitted frames depend only on platform time and guest writes. Headless runs are therefore exactly reproducible.

## Guest discovery

A guest that uses audio must run on an audio-capable host. A v1-only host refuses 0x200 as unknown MMIO and stops the machine. There is no capability probe that a v1 host would survive.

## Host behaviour (reference emulator)

- `pyro32-sdl` sends the emitted frames to an SDL3 audio stream, which resamples to the device rate. `--volume PERCENT` scales the output after capture.
- `pyro32-run --audio-wav FILE` records every emitted frame, silence included. `--audio-hash` prints a checksum of all output. `--audio-trace` logs READ, WRITE, UNDERRUN and TIME at each present. `--no-audio` exposes the v1 platform only.

## Guest software

The device carries finished PCM only. Mixing, resampling and music synthesis are guest code, for example `emu/audio/guest/pcm.c` (ring helpers) and `emu/audio/guest/opl_music.c` (Doom's FM music); see `emu/audio/README.md`. No register is reserved for music.
