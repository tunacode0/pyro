# Pyro-32 → DoomGeneric

**Native shareware Doom runs in the Pyro-32 emulator with SDL3.** Platform branch `7c6fe48` merged into main. CPU RTL and the 34-instruction ISA are unchanged. Tag `pyro16-original` preserves Pyro-16; [archive/pyro16](archive/pyro16/README.md) keeps it documented and testable.

All 80 unmodified DoomGeneric engine units at `e257a095` compile independently. Clang 21 supplies freestanding ILP32 LLVM IR at -O0. The Pyro backend links the engine, runtime and guest adapter into 369,692 code bytes and 408,036 static bytes with zero unresolved symbols. Keep the ignored [offline cache](OFFLINE_SETUP.md) alongside the checkout.

## Run from the repository root

```sh
scripts/offline.sh run make -B -C emu all
scripts/offline.sh run python3 pyro32/build_engine.py
emu/pyro32-sdl --iwad offline/iwads/doom1.wad --data-dir build/doom-data build/doom.hex
```

Enter opens the menu. Use arrows to move, Ctrl to fire, Space to use, F2 to save and F3 to load. Saves live under `build/doom-data/.savegame/`.

## Pyro compiler

`build_engine.py` defaults to `-O9`. `cc.py` defaults to `-O0` and accepts the same levels. Clang emits -O0 IR throughout. Optimized builds zero automatic variables because upstream copies partially initialized input events. Pyro optimizes symbolic instructions before relocation. The ISA, upstream sources and host/guest rendering split are unchanged.

```sh
scripts/offline.sh test
scripts/offline.sh run python3 pyro32/build_engine.py -O0 -o build/reference.hex
scripts/offline.sh run python3 emu/bench.py --compiler
scripts/offline.sh run python3 emu/bench.py --sdl --realtime build/reference.hex build/doom.hex
```

## Apple Silicon measurements

Real-time SDL3, E1M1 frames 101–150, went from **16.88 to 44.59 FPS** and 9,778,044 to 3,847,421 cycles/frame. The optimized run advanced 34.78 game ticks/s. The engine can present more than once per tick.

The table adds one stage per row. The headless replay times frames 25–44 at 100 virtual ms/frame plus guest sleeps. FPS uses wall time. Compare cycles to isolate small changes.

| Level | Added pass | FPS | Cycles/frame |
|---|---|---:|---:|
| 0 | Original | 15.58 | 10,776,916 |
| 1 | Direct frame and data addressing, automatic initialization | 18.17 | 9,305,221 |
| 2 | Branch fallthrough | 18.37 | 9,148,116 |
| 3 | Copy forwarding and dead code elimination | 26.96 | 6,416,833 |
| 4 | Register allocation | 33.57 | 5,554,530 |
| 5 | Constant folding | 34.17 | 5,554,030 |
| 6 | Strength reduction | 37.82 | 4,933,964 |
| 7 | Extension and comparison peepholes | 40.92 | 4,456,123 |
| 8 | Common subexpressions | 42.34 | 4,439,887 |
| **9** | **Register copy coalescing** | **46.88** | **3,899,162** |
| 10 | Single-block loop hoisting | 46.24 | 3,899,162 |
| 11 | Small leaf inlining | 47.42 | 3,899,124 |

Levels 10 and 11 remain experimental. The cycle benefit was negligible. Timing varies with host load.

## Verification and next work

- Network-denied suite passed including 50,000 float vectors, 224 memory cases, 459/459 emulator–RTL matches over 206,272 cycles and full-memory RTL boot to console MMIO. Full gameplay runs on the emulator.
- Optimized and original E1M1 replays matched across 80 frames and all watched state. The 25,350-byte saves differed only at 96 code pointers resolving to identical symbols. Fresh optimized processes loaded both saves and matched for 300 more frames with strict memory and stack checks. Other levels and extended manual play remain untested.
- Gameplay-only samples put R_DrawSpan at 21.85%, R_DrawColumn at 18.45%, __pyro_div at 17.68%, pyro_expand at 10.46% and R_RenderSegLoop at 8.17%. Static instructions fell from 324 to 107 in R_DrawSpan and 265 to 91 in R_DrawColumn. Next investigate reducing live ranges across loops and optimizing constant-count multiword shifts.

## SDK 0.2

The `sdk-0.2` worktree descends from sanitized main `9f8aa61` through recovered SDK work `e88e1c3`. The SDK builds mixed C and assembly images with stable maps and manifests. Aggregate calls follow the [ABI rules](docs/SDK_ABI.md). The runtime adds dynamic formatting, binary32 and binary64 operations and comparisons, and qsort/bsearch. [SDK commands and runner configuration](docs/SDK_GUIDE.md) cover the optional AUD1 API.

- Apple Silicon macOS passed the offline suite, including 459 emulator–RTL comparisons, all 59 declared runtime links, seven base SDK examples at O0 and O9, host-differential compiler tests, and an independently built CMake runner. Linux and Windows execution remain unverified.
- The AUD1 runner from `175b986` produced exactly 64 expected stereo frames at 8 kHz and zero underruns at O0 and O9. Its WAV format tag needs a host-side correction for standard readers.
- The updated engine linked all 80 units with zero unresolved symbols (380,696 code bytes and 408,120 static bytes). Extended E1M1–E1M9 validation matched all 6,000 host game-state samples and frame hashes with no unwritten RAM reads. Cross-save validation passed with the existing sprite overread differences.


## Integrated release candidate

`release/rc` integrates SDK 0.2, portable CMake builds, native audio, the Pyro-16 archive and credits. The local CMake and offline suites, independent PCM WAV verification and 6,000-frame Doom replay passed. See [release notes](RELEASE_NOTES.md) for commits, commands and release gates.
