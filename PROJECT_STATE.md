# Pyro-32 → DoomGeneric

**80/80 upstream engine units compile. The native guest image links with zero unresolved symbols.** Tested through the first IWAD open request. No WAD, game frame or interactive frontend was tested. CPU RTL and the 34-opcode ISA are unchanged. Git tag `pyro16-original` preserves Pyro-16. Claude's emulator commit `f532cdf` is merged.

## Offline development

See [OFFLINE_SETUP.md](OFFLINE_SETUP.md). Preserve the ignored `offline/` folder alongside this checkout. `scripts/offline.sh test` passed with macOS process networking denied in both the original and a clean restore. Cached Apple Clang 21, Python 3.9.6, Icarus 13 and SDL3 3.4.14 worked. Path-normalized offline builds produced identical images (989,172 code bytes, 408,084 static bytes) and symbol maps. The local shareware IWAD is separate from the boot fixture. No CPU or compiler implementation changes.

## Reproduce

The ignored checkout is `external/doomgeneric` from https://github.com/ozkl/doomgeneric at `e257a09527062bfb986b6e5e0780839b6cbd5b71`. Use Python 3.14, Clang 21 and Icarus from the repository root.

```sh
python3 pyro32/build_engine.py
python3 pyro32/survey.py
sh pyro32/test16.sh
python3 pyro32/test.py
python3 emu/difftest.py
python3 pyro32/full_test.py
```

The original non-normalized build writes ignored `build/doom.hex` (989,172 code bytes), `doom.data.hex` (408,180 static bytes including BSS) and `doom.map`. The engine list is Makefile SRC_DOOM excluding X11. Clang stops at freestanding -O0 LLVM IR using wasm32 for ILP32 layout. The Pyro backend emits native instructions. Text IR syntax remains compiler-version sensitive.

## Link closure from 5adfb13

- 29 runtime symbols — allocator and strings (malloc, free, calloc, realloc, strdup), conversions (atof, sscanf), formatting (printf, fprintf, vfprintf, snprintf, vsnprintf, putchar, puts), streams (stdout, stderr, fopen, fclose, fflush, fread, fwrite, fseek, ftell), filesystem (mkdir, remove, rename), errno, exit and system. The runtime covers engine formats and decimal config values. There is no shell, so system reports unavailable.
- Seven integer-implemented float helpers — __divsf3, __fixsfsi, __floatsisf, __ltdf2, __mulsf3, __subsf3 and __truncdfsf2. Verified with 50,000 host vectors and native C tests. Software integer division is unchanged.
- Seven guest platform entries — main and the six DG hooks in `pyro32/guest.c`. See [the shared ABI](docs/PLATFORM_SPEC.md) for host integration.

## Verification and next work

Compact mode retains the original 64 KiB fault tests. The four Pyro-16 benches print traces. Pyro-32 tests check the ISA, ABI and C harnesses including unmodified m_bbox, m_fixed, m_random, d_event, d_mode and m_argv. Differential tests compare emulator and RTL cycle traces for 445 programs.

Full mode tests verify data relocations, zero initialization above 64 KiB, stack and heap bounds, 6 MiB allocation, reuse, parsing and formatting. RTL boots the engine to console MMIO. The strict emulator reaches the doom1.wad open request with test callbacks. A separate probe exercises all nine storage commands and the DG hooks. Claude's next step is to map real host devices according to the spec. The standalone emulator stops at unmapped MMIO. Check packed accesses and stack usage on longer runs.

## Platform integration
Merged platform 70999da. Reproduced misaligned G_BuildTiccmd STORE at 79,289,106 cycles. Aligned phi scratch and frame bounds to eight bytes. Added scalar volatile access and ptrtoint literal arguments. All three regression cases pass RTL. The fixed engine presents the expected shareware title.

Native word memcpy/memset passed all source/destination byte lanes and lengths 0–13 on emulator and RTL. With 640×400 output, emu/bench.py measured 79.04 M cycles/frame for byte loops, 46.24 M for copy alone, 78.77 M for set alone and 45.97 M for both.
