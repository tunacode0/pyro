# Pyro SDK 0.2 release candidate

## Changes

- Native C and assembly SDK with reproducible images, floating-point operations, by-value aggregates, dynamic printf fields and symbol maps. Instructions and registers follow the existing 34-instruction Pyro-32 ISA and platform ABI v1.
- CMake emulator builds with platform backends for Windows, Linux and macOS. SDL3 supports window modes, controllers and per-user settings. Optional AUD1 adds native PCM, Doom sound effects and FM music. WAV captures now identify the payload as PCM format 1.
- The Pyro-16 archive is under `archive/pyro16/`. Its golden traces also check the active shared RTL modules. See [credits](CREDITS.md) and the [third-party inventory](docs/THIRD_PARTY.md).

## Integration

| Component | Source | Integration |
|---|---|---|
| SDK 0.2 and recovered work | `621d9e0`, `a59ffd4`, `e88e1c3` | Fast-forward from sanitized main `9f8aa61` |
| Platform portability | `6e534a4` | `75c939d` |
| Audio | `175b986` | `34ba0f9` |
| Pyro-16 archive | `7c7d80f` | `fd5d922` |
| Credits | `af2e1d4` | `3966f09` and `aed729e` |
| Validation and software compatibility | `c18d622`, `9898a72` | Already ancestors of sanitized main |

## Build and verify

Use Python 3.9+, LLVM Clang with the wasm32 target, CMake 3.21+ and a native C compiler. Configure SDL3 and host dependencies as described in [BUILDING.md](BUILDING.md). From the RC root:

```sh
cmake -S . -B build/emu -DCMAKE_BUILD_TYPE=Release -DPYRO_FETCH_SDL3=ON -DPYRO_WARNINGS_AS_ERRORS=ON
cmake --build build/emu --config Release --parallel
ctest --test-dir build/emu -C Release --output-on-failure
python3 sdk/pyro.py doctor
python3 sdk/pyro.py run sdk/examples/mixed -- --strict-uninit
python3 sdk/tests/audio_check.py
```

For an offline equivalent, verify and extract the cached SDL3 3.4.14 source, then add `-DCMAKE_DISABLE_FIND_PACKAGE_SDL3=ON` and `-DFETCHCONTENT_SOURCE_DIR_SDL3=<absolute extracted path>`. The SHA-256 in `CMakeLists.txt` also identifies the cached archive. The fallback binary layout is `build/emu/Release/` on multi-config generators. Use `PYRO_EMU_BUILD` for other CMake build directories.

On a prepared Apple Silicon host, use the [offline cache](OFFLINE_SETUP.md) to run the full regression and build a local Doom image with audio:

```sh
scripts/offline.sh test
scripts/offline.sh run make -C emu all audio_test
scripts/offline.sh run python3 emu/audio/audio_check.py
scripts/offline.sh run python3 emu/validation/validate.py extended saveload interfaces sanitize
scripts/offline.sh run python3 emu/audio/build_doom.py
emu/pyro32-sdl --no-config --iwad offline/iwads/doom1.wad --data-dir build/doom-data build/doom-audio.hex
```

## Verification and release gates

| Check | Result |
|---|---|
| Published portability CI at `6e534a4` | 5/5 successful jobs with build and CTest on Windows MSVC and MinGW, Linux GCC and Clang, and macOS Apple Clang. [Run 50049228569](https://github.com/tunacode0/pyro/actions/runs/50049228569) |
| Final integrated tree on macOS arm64 | 21/21 CTest with both installed and pinned static SDL3 under warnings-as-errors. SDK found the CMake runner and executed mixed C/assembly and PCM capture. |
| Windows x64 RC cross-build | MinGW-w64 built the emulator, audio tests and SDL3 frontend with static SDL3 and warnings-as-errors. Runtime execution was unavailable. |
| Network-denied regressions | Passed Pyro-16 archive golden suite, compiler, seven SDK examples at O0/O9, 59 runtime links, 459/459 RTL differential programs, application checks and the 80-frame optimized/unoptimized Doom comparison. |
| Runtime and extended Doom | 50,719 arithmetic vectors at each optimization level, stdio comparisons, ASan/UBSan smoke, cross-save and reload passed. All 6,000 extended frames and state samples across E1M1–E1M9 matched the host. |
| Audio | 33/33 audio checks, including deterministic Doom effects and music. The standard Python WAV reader verified 64 exact 8 kHz stereo frames at O0 and O9, with no underruns. |
| Repository | No original local author/committer addresses in RC ancestry. The CPU RTL, shared ALU/register file and execution core match sanitized main. No proprietary IWAD or offline bundle appears in the release tree. |

The hosted matrix for the RC itself is pending publication approval. The portability run above predates integration. Local equivalents ran against the merged code on macOS, with a Windows cross-build. Final native Windows and Linux execution require the hosted matrix.

Known limits include inline assembly, setjmp/longjmp, long double and general unaligned packed fields. Some host-reference frames differ because the upstream sprite renderer can read beyond a sprite post. Audio capture uses a single WAV rate. The SDL runtime checks use virtual or dummy devices and cover no physical controller or listening test.

Before publishing, confirm the first-party licensing decision, approve a push of the RC branch, and require all native CI jobs on that exact commit. Review the artifacts and source notices before creating a release tag. Exclude the offline cache, legacy Git bundle and shareware IWAD from release assets. Leave main and existing tags in place until the RC is approved.
