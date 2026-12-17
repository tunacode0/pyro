# Emulator portability notes

How the Pyro-32 emulator (`emu/`) was made native on Windows, Linux and macOS, what has been verified, and how the audio branch fits in. For build instructions, see [BUILDING.md](../BUILDING.md).

## Host dependencies that were removed or isolated

| was | where | now |
|---|---|---|
| `openat`, `O_NOFOLLOW`, `pread`/`pwrite`, `mkdirat`, `unlinkat`, `renameat`, `fstat` | `platform.c` storage device | `host.h`. `host_posix.c` keeps the same calls; `host_win32.c` re-implements the confinement with Win32. |
| `clock_gettime(CLOCK_MONOTONIC)` | `run.c` | `host_seconds()`; `QueryPerformanceCounter` on Windows |
| `nanosleep` / `usleep` | `platform.c`, `frontend_headless.c` | `host_sleep_ms()`; a high-resolution waitable timer on Windows |
| zlib (`-lz`) for `--dump-frame` PNGs | `run.c` | a built-in PNG writer using stored deflate blocks, so there is no library dependency; any PNG decoder reads it |
| `strcasecmp`, `strdup` | `platform.c`, `debug.c` | local helpers, ISO C only |
| text-mode `stdout` and trace files | `main.c`, `run.c` | binary mode (`_setmode` in `host_init`, `"wb"`), so guest console bytes and traces are identical on every host |
| ANSI code page paths | everything | an embedded manifest selects UTF-8 and long paths (`emu/windows/`) |
| hand-written Makefile and Homebrew paths | `emu/Makefile` | root `CMakeLists.txt` with MSVC, MinGW, GCC and Clang support; the Makefile remains for the Unix scripts |

Unchanged: the CPU core, the ISA, every MMIO register, guest error numbers (Linux numbering on all hosts), determinism of virtual time, the storage layout, and IWAD loading.

The Windows storage backend also refuses guest names that only Windows treats specially (`\`, `:`, `<>"|?*`, control characters, trailing dot or space, `CON`, `NUL`, `COM1` and similar), as `EACCES`, so a guest cannot reach a device or another drive. It never follows a final reparse point (`ELOOP`), which matches `O_NOFOLLOW`.

## Audio branch compatibility

Checked on 2026-12-17 by merging `origin/audio` 175b986 (dd353c9 before the e-mail rewrite) into this branch at 475e467, in a scratch worktree. No merge commit was made on any branch.

- **Portability of the audio code:** `emu/audio.c` (the PCM and OPL/FM devices) is ISO C with no OS calls. The SDL3 frontend uses only SDL3 audio streams (`SDL_OpenAudioDeviceStream`, `SDL_PutAudioStreamData`, `SDL_SetAudioStreamGain`, etc.), which work on every host. Nothing in audio output needs a host-specific backend.
- **Build support:** `CMakeLists.txt` on this branch already builds `emu/audio.c` into the platform library and adds the `audio-devices` CTest whenever that file exists. A merged tree therefore builds with CMake without further edits.
- **Merge conflicts and resolutions:**

  | file | resolution |
  |---|---|
  | `emu/platform.h` | take audio's `clock_us` field; the sleep comment says `host_sleep_ms` |
  | `emu/run.c`, includes | drop audio's `#define _DEFAULT_SOURCE`; keep `#include "audio.h"` |
  | `emu/run.c`, usage text | keep both. The audio options (`--no-audio`, `--audio-wav`, `--audio-hash`, `--audio-trace`) go with the general options; `--volume` goes under `pyro32-sdl:` |
  | `emu/run.c`, start of run | keep `frontend_volume(...)` from audio, then `start = host_seconds();` (not `clock_gettime`) |
  | `emu/run.c`, exit report | keep both blocks, audio summary and WAV header first, then the stack-peak and `--ram-dump` code from main |
  | `emu/frontend_sdl.c`, header comment | describe window, keyboard, controllers and audio; the texture format is `BGRX32`, main's byte-order-independent name |
  | `emu/frontend_sdl.c`, `struct frontend` | this branch's `keyboard`, `sent` and `pads` fields plus audio's `audio*`, `queued*` and `gain` fields; audio's `down` array is replaced by `keyboard` |
  | `emu/frontend_sdl.c`, `frontend_close` | audio's stream report and `SDL_DestroyAudioStream` first, then closing the controllers |
  | `emu/Makefile` | audio's `PLATFORM` list plus `host.h host_posix.c` in `CORE`; add `$(HOST)` and drop `-lz` from `pyro32-run` and `pyro32-sdl` |
  | `emu/README.md` | keep both additions |

- **Merge hazard that git does not report:** the `audio_test` Makefile rule merges cleanly but must also get `$(HOST)`. Without it the link fails, because `platform.c` now calls `host.h`.

**Results on the trial merge:**

- **macOS arm64, CMake, `-Werror`:** 21/21 CTest pass, including `audio-devices`.
- **Make build and `emu/audio/audio_check.py`:** all 33 checks pass. That covers tone, PCM mixing, FM music, WAD sound effects, and Doom with sound and music, and the audio hashes are deterministic.
- **SDL3 output path:** `pyro32-sdl --realtime` under SDL's `disk` audio driver, with controller support initialised, handed 75,776 frames of 44.1 kHz stereo to the device backend. The RMS was 4148, the expected tone pitch was present, and nothing failed. This proves samples reach SDL's device layer. It is not a listening test.
- **Windows x86-64, MinGW-w64 GCC 16 cross build, `-Werror`:** every executable, including `audio_test.exe` and `pyro32-sdl.exe` with static SDL3, builds. The bundled SDL3 compiles its WASAPI and DirectSound backends; on macOS, CoreAudio. Linux CI installs the ALSA, PulseAudio and PipeWire headers for the same purpose.

The release candidate integrates these resolutions and verifies the WAV capture with an independent PCM reader. See [release notes](../RELEASE_NOTES.md).

## Verification status of this branch

| host | build | runtime tests |
|---|---|---|
| macOS arm64 (Apple Clang, Homebrew SDL3 and bundled static SDL3) | verified, `-Werror` | verified: CTest 20/20; `scripts/offline.sh test` (459/459 RTL programs, Doom engine, platform checks); validation `quick` and ASan/UBSan `sanitize`; a real Cocoa window; the error dialog |
| Windows x86-64, MinGW-w64 GCC 16 (cross-compiled from macOS) | verified, `-Werror`; imports only system DLLs and the UCRT | **not run** on Windows |
| Windows x86-64, MSVC | **not verified** locally; built by CI | CI runs CTest |
| Linux x86-64, GCC and Clang | **not verified** locally; built by CI | CI runs CTest |

The CI workflow (`.github/workflows/emulator.yml`) separates the result of the build step from the result of the test step in each job's summary. A green build does not show that the emulator runs on that host.

### Not verified by hand

- **Controllers:** no physical controller was connected, so the mapping is compiled and reviewed but untested.
- **Fullscreen:** exercised only under the dummy video driver, not on a real display.
- **Error dialog:** checked on macOS (it appears when stderr is not a terminal, and not otherwise); not checked on Windows or Linux desktops.
- **Audio:** nothing was listened to on any host.

## Notes for other tools

Anything that compiles `emu/platform.c` directly must also compile `emu/host_posix.c` (or `host_win32.c` on Windows); zlib is no longer used. `pyro32emu` remains `main.c` plus `pyro32.c` only, which `pyro32/full_test.py` and `emu/difftest.py` rely on.
