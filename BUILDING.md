# Building the Pyro-32 emulator

The emulator and virtual platform (`emu/`) build natively with CMake. The supported hosts are:

- **Windows 10/11 x86-64:** MSVC, clang-cl or MinGW-w64. WSL is not needed.
- **Linux x86-64:** GCC or Clang.
- **macOS on Apple Silicon:** Apple Clang.

The build has no dependencies apart from a C11 compiler and CMake 3.21 or later. SDL3 is needed only for the windowed frontend.

| executable | what it is |
|---|---|
| `pyro32-run` | Headless platform. Frames go to `--frame-hash` and `--dump-frame`, keys come from `--key` scripts, and time is deterministic by default. |
| `pyro32-sdl` | The same platform in an SDL3 window, with keyboard input and real time. Built only when SDL3 is available. |
| `pyro32emu` | The bare CPU with no devices. It writes the per-cycle traces used for RTL comparison. |

## Quick start

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The executables are written to `build/`; with Visual Studio and other multi-config generators they go to `build/Release/`. Nothing in the source tree needs editing.

## SDL3 (for `pyro32-sdl`)

CMake uses an installed SDL3 package when it finds one. If it doesn't, it prints a warning and builds everything except `pyro32-sdl`. You can get SDL3 in three ways:

| host | install | configure |
|---|---|---|
| macOS | `brew install cmake sdl3` | `cmake -S . -B build` |
| Windows, Visual Studio + vcpkg | `vcpkg install sdl3:x64-windows` | `cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake` |
| Windows, MSYS2 UCRT64 | `pacman -S mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,sdl3}` | `cmake -S . -B build -G Ninja` |
| Linux (distribution with SDL3) | e.g. `apt install libsdl3-dev` | `cmake -S . -B build` |
| any host, no SDL3 package | — | `cmake -S . -B build -DPYRO_FETCH_SDL3=ON` |

- **SDL3 in a non-standard location:** pass `-DSDL3_DIR=<prefix>/lib/cmake/SDL3` or add the prefix to `CMAKE_PREFIX_PATH`.
- **`-DPYRO_FETCH_SDL3=ON`:** downloads the pinned SDL3 3.4.14 release tarball (SHA-256 checked) and links it statically, so `pyro32-sdl` needs no SDL3 DLL or shared library. On Linux this needs the X11 or Wayland and audio development headers. On Debian or Ubuntu that is `libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxkbcommon-dev libwayland-dev wayland-protocols libegl-dev libgl-dev libasound2-dev libpulse-dev libpipewire-0.3-dev libdbus-1-dev libudev-dev`.
- **Windows with a shared SDL3** (vcpkg): `SDL3.dll` is copied next to `pyro32-sdl.exe` automatically.

Other options:

- `-DPYRO_SDL=OFF`: never build the SDL3 frontend.
- `-DPYRO_WARNINGS_AS_ERRORS=ON`: treat warnings as errors (used in CI).

## Running

Platform images are text hex files written by the Pyro toolchain: `NAME.hex`, `NAME.data.hex` and optionally `NAME.map`. They are the same on every host, so an image built on one machine runs anywhere.

```sh
build/pyro32-run emu/tests/images/hello.hex
build/pyro32-sdl --iwad doom1.wad --data-dir doom-data build/doom.hex
```

On Windows: `build\Release\pyro32-sdl.exe --iwad doom1.wad --data-dir doom-data build\doom.hex`.

- **Paths:** UTF-8 everywhere, including names that aren't ASCII. The Windows executables embed a manifest that selects the UTF-8 code page (Windows 10 1903 or later) and enables long paths.
- **Guest storage:** the guest can only access `--data-dir`, which is created if it doesn't exist, and the IWAD, which it sees read-only as `doom1.wad`.

Run any executable with no arguments to list its options.

**Building guest programs** (`pyro32/cc.py`, the SDK and the Doom image `build/doom.hex`) still needs Python 3, Clang and the offline cache described in `OFFLINE_SETUP.md`. Today that is supported on macOS; see `PROJECT_STATE.md`.

## Tests

`ctest` runs the following without Python or a guest compiler:

- `devices`: every platform peripheral through its MMIO registers, including storage error codes and attempts to escape the data directory.
- `core-devices`: memory-mapped devices in the CPU core, resumable execution budgets, and detection of reads from never-written RAM.
- Twelve runs of the prebuilt demo images in `emu/tests/images`, compared with `emu/tests/expected`:
  - console output
  - RAM sizing
  - deterministic virtual time
  - scripted keys
  - frame hashes and a PNG dump
  - storage round trip and read-only storage
  - the `--debug` null-page report
  - command-line errors
  - the SDL3 frontend under SDL's `dummy` video driver, which must produce the same frame hashes as the headless runner

The expected frame hashes and console bytes are the same on every host; a difference means the emulation changed. To regenerate the images after changing `emu/demos` or the guest runtime, run:

```sh
scripts/offline.sh run python3 emu/tests/make_images.py
```

The full macOS regression (RTL comparison, Doom engine and save/load) is `scripts/offline.sh test`.

## Layout of the host code

- **`emu/host.h`:** every operating-system service the platform uses. That means the confined data directory, files, the monotonic clock and sleeping.
- **`emu/host_posix.c`:** the macOS and Linux implementation.
- **`emu/host_win32.c`:** the native Windows implementation. It refuses guest path components that only Windows treats specially: `\`, `:`, reserved characters, trailing dots, and device names such as `CON` and `COM1`. It never follows a final symbolic link or junction.
- **`emu/frontend_headless.c` and `emu/frontend_sdl.c`:** the two frontends. Display and input live only in these.

The CPU core (`emu/pyro32.c`) and the devices (`emu/platform.c`) are plain ISO C11. Guest-visible behaviour, including error numbers, does not depend on the host.

The audio extension (`emu/audio.c`, on the `audio` branch) is also plain C. Its sound output uses SDL3 audio streams, which work on every host, and CMake builds it, with its `audio-devices` test, whenever the file is present. [docs/PORTABILITY.md](docs/PORTABILITY.md) records the host-dependency audit, how the audio branch merges, and what has been verified on each host.
