# Pyro-32 → DoomGeneric

**Native shareware Doom runs in the Pyro-32 emulator with SDL3.** Platform branch `70999da` merged into main. CPU RTL and the 34-instruction ISA are unchanged. Tag `pyro16-original` preserves Pyro-16.

All 80 unmodified DoomGeneric engine units at `e257a095` compile independently. Clang 21 supplies freestanding ILP32 LLVM IR at -O0. The Pyro backend links the engine, runtime and guest adapter into 988,724 code bytes and 408,036 static bytes with zero unresolved symbols. Keep the ignored [offline cache](OFFLINE_SETUP.md) alongside the checkout.

## Run from the repository root

```sh
scripts/offline.sh run make -B -C emu all
scripts/offline.sh run python3 pyro32/build_engine.py
emu/pyro32-sdl --iwad offline/iwads/doom1.wad --data-dir build/doom-data build/doom.hex
```

Enter opens the menu. Use arrows to move, Ctrl to fire, Space to use, F2 to save and F3 to load. Saves live under `build/doom-data/.savegame/`.

## Verification

- Reproduced the misaligned `G_BuildTiccmd` store at cycle 79,289,106. Aligned phi scratch to eight bytes and included padding in the frame. Added scalar volatile access and literal address casts in call arguments.
- `scripts/offline.sh test` passed with networking denied. Includes legacy benches, compiler and RTL cases, 50,000 float comparisons, full-memory boot and 448/448 emulator–RTL matches over 203,467 cycles. Native memcpy/memset passed 224 length and alignment cases on both models.
- RTL boots to console MMIO. The emulator verified the title, E1M1 movement and fire against control replays, and a 25,350-byte save. F3 restored level time from 88 to 55, then play advanced to 95. A fresh process loaded the save and ran for 300 frames with stack, null and uninitialized-read checks enabled.
- Default video uses CMAP256 and a backwards Pyro palette loop. All rendering remains native. SDL scales finished 320×200 pixels. Both [present registers](docs/PLATFORM_SPEC.md) work. All 44 hashes matched within each resolution. Frames 1, 25, 32, 40 and 44 matched the 640×400 baseline pixel for pixel after 2× scaling.

## Performance on Apple Silicon

```sh
scripts/offline.sh run python3 emu/bench.py --matrix
scripts/offline.sh run python3 emu/bench.py --sdl --realtime build/doom.hex
```

The matrix times E1M1 frames 25–44 with 100 virtual ms per frame plus guest sleeps. FPS uses elapsed wall time. Cycles count guest instructions per frame.

| Memory | Guest video | FPS | Cycles/frame |
|---|---|---:|---:|
| Byte loops | 640×400 | 2.240 | 79,041,019 |
| Word memcpy | 640×400 | 3.873 | 46,240,768 |
| Word memset | 640×400 | 2.238 | 78,768,952 |
| Both | 640×400 | 3.887 | 45,968,701 |
| Both | 320×200 upstream conversion | 7.023 | 25,268,901 |
| Both | 320×200 Pyro palette loop | 16.083 | 10,776,916 |

The real-time SDL window measured **16.95 FPS, 9,771,667 cycles/frame** over frames 101–150. Real-time game ticks depend on host speed. Input was scripted. Longer play and other levels remain unverified.

Next target is compiler output for R_DrawSpan and R_DrawColumn. Use the fixed replay to check guest cycle counts and pixels before accepting speedups.

## Compiler optimization in progress

`-O0` reproduces the original image. Address folding and branch cleanup reduce the fixed replay to 9.27 M and 9.11 M cycles/frame with identical hashes. Combine `--profile` with `--bench-after 24` to sample only the timed interval.
Private stack copy forwarding and dead code elimination reached 6.41 M cycles/frame. Interference coloring reached 5.55 M. Optimized and original C tests pass RTL.
Constant folding, cheaper arithmetic, byte/branch peepholes and common expressions reduced the same interval to 4.44 M cycles/frame. All variants matched 44 baseline hashes.
