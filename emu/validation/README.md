# Pyro platform validation

Run from the repository root with the offline cache present:

```sh
scripts/offline.sh run make -C emu all platform_devices_test
scripts/offline.sh run python3 pyro32/build_engine.py
scripts/offline.sh run python3 emu/validation/validate.py quick   # about 1 min
scripts/offline.sh run python3 emu/validation/validate.py         # everything, about 10 min
```

Groups include `runtime` (also in quick and all), `sanitize`, `quick`, `interfaces`, `timer`, `saveload`, `levels`, `attract`, `extended`, `overread`, `ramsize`.

## Method

- **Host reference.** [host_doom.c](host_doom.c) links the same DoomGeneric sources natively, with the guest's argv, CMAP256 at 320×200, the same virtual clock (`--frame-ms` per present plus sleeps), key injection and queue limit. Each engine scenario runs on Pyro and on the host.
- **Comparison.** Game state must match on every frame: tics, RNG indices, map, player health, kills, position and angle. Frame hashes must also match, apart from at most 2% of frames.
- **Checks on Pyro.** Every Pyro run uses `--debug`, which checks null-page accesses and the stack region and reports peak stack use. Runs count loads of never-written RAM. A final RAM dump is checked with a walk of `pyro32/heap.c`'s block list.
- **Native differential programs.** [files.c](files.c) tests stdio over the storage MMIO. [arith.c](arith.c) runs 50,719 vectors of FixedMul, FixedDiv and 64-bit integer operations. Both are compiled with the SDK at O0 and O9 and with host clang, and must print identical output.

## Expected difference: sprite post overread

The upstream renderer occasionally reads past the end of a sprite post: `(frac>>16)&127` wraps a slightly negative `frac` to texel 127. The byte read belongs to neighbouring zone memory. Its layout differs between the 64-bit host and the 32-bit guest, so a few pixels can differ while game state stays identical.

- The first case is attract-mode frame 338, at gametic 1136, pixels (86–87, 108). It is pinned by the `overread` group.
- To locate such cases, use `pyro32-run --trace-stores FRAME:ADDR:LEN`.

## Tools added to pyro32-run

- `--trace-stores F:ADDR:LEN` logs each store into the range while frame F renders, with its PC and call stack.
- `--watch NAME+OFF>OFF2` reads at an offset, and can follow a pointer.
- `--dump-ram FILE` writes guest RAM when the run ends.
- `--debug` now also reports peak stack use and peak call depth.
- The `--key` limit rose from 256 to 8192 events.
