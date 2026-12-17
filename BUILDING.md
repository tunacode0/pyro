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
- **`-DPYRO_FETCH_SDL3=ON`:** downloads the pinned SDL3 3.4.14 release tarball (SHA-256 checked) and links it statically, so `pyro32-sdl` needs no SDL3 DLL or shared library. On Linux this needs the X11 or Wayland and audio development headers. On Debian or Ubuntu that is `libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxtst-dev libxfixes-dev libxrender-dev libxkbcommon-dev libwayland-dev wayland-protocols libegl-dev libgl-dev libasound2-dev libpulse-dev libpipewire-0.3-dev libdbus-1-dev libudev-dev libdrm-dev libgbm-dev`.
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

Run any executable with no arguments to list its options (`pyro32-sdl` only does so if its settings file names no `image`).

### pyro32-sdl: display, controls, settings and saves

**Display.** The window starts at `--scale N` times 320×200 (default 2) and can be resized freely. `--integer-scale` restricts scaling to whole multiples for sharp pixels; otherwise the picture is letterboxed to fit. `--fullscreen` starts in borderless fullscreen, and Alt+Enter (Cmd+Enter on macOS) toggles it.

**Keyboard.** Keys are passed to the guest as Doom key codes:

- arrows to move and turn, Ctrl to fire, Space to use, Shift to run, Alt to strafe;
- Enter, Escape, Tab, Backspace, F1–F12 and Pause;
- Insert, Delete, Home, End, Page Up and Page Down;
- the keypad by position.

Letters and digits follow the active keyboard layout. A key whose character is not ASCII, such as Turkish ı and ş or German ö, sends the US character at the same position, so every key does something.

**Game controllers.** Any controller SDL recognises works; turn this off with `--no-gamepad`.

| control | Doom |
|---|---|
| D-pad, left stick up/down | move |
| left stick left/right | strafe |
| right stick left/right | turn |
| right trigger, X/□ (west) | fire |
| A/✕ (south) | use; select in menus |
| B/○ (east) | back in menus |
| Y/△ (north) | automap |
| LB / RB | strafe left / right |
| left trigger, left stick click | run |
| Start | menu |
| Back/Select | `y` (confirms "are you sure?" prompts) |

**Per-user directories.** These hold a settings file and saved games, so neither needs a path on every launch.

| host | directory |
|---|---|
| Windows | `%APPDATA%\Pyro-32` |
| macOS | `~/Library/Application Support/Pyro-32` |
| Linux | settings in `~/.config/pyro-32` (`$XDG_CONFIG_HOME`), data in `~/.local/share/pyro-32` (`$XDG_DATA_HOME`) |
| any host, with `PYRO32_HOME` set | that directory, for both. Use this for a self-contained install, e.g. on a USB stick. |

- **`--user-data NAME`:** keeps the guest's storage in the subdirectory `NAME` of the data directory, created on first use. For example, `--user-data doom` keeps Doom's saves there. It is an alternative to `--data-dir`, and both runners accept it.
- **Settings file:** `pyro32-sdl` reads `pyro32-sdl.cfg` from the settings directory, then the command line, which overrides it. `--config FILE` reads another file; `--no-config` reads none. The headless `pyro32-run` never reads a settings file, so its results depend only on its command line.
- **Settings file format:** one option per line, written without the leading `--`. The value is the rest of the line, so paths may contain spaces. `#` starts a comment, and relative paths are relative to the file. Files saved by Notepad (byte order mark, CRLF) work. With an `image` line, a double-click starts the game:

  ```
  # pyro32-sdl.cfg
  image  C:\Games\Pyro\doom.hex
  iwad   C:\Games\Pyro\doom1.wad
  user-data doom
  scale 3
  integer-scale
  ```

**Errors.** Errors are printed on stderr. When nobody is likely to read it, `pyro32-sdl` also shows a fatal error, or a guest crash together with the guest's last line of output, in a dialog. That means a program started from Explorer, Finder or a desktop launcher, whose console window closes when it exits. Set `PYRO32_NO_DIALOGS=1` to turn dialogs off; they are never shown under SDL's `dummy` or `offscreen` video drivers.

**Building guest programs** (`pyro32/cc.py`, the SDK and the Doom image `build/doom.hex`) still needs Python 3, Clang and the offline cache described in `OFFLINE_SETUP.md`. Today that is supported on macOS; see `PROJECT_STATE.md`.

## Tests

`ctest` runs the following without Python or a guest compiler:

- `devices`: every platform peripheral through its MMIO registers, including storage error codes and attempts to escape the data directory.
- `core-devices`: memory-mapped devices in the CPU core, resumable execution budgets, and detection of reads from never-written RAM.
- Runs of the prebuilt demo images in `emu/tests/images`, compared with `emu/tests/expected`:
  - console output
  - RAM sizing
  - deterministic virtual time
  - scripted keys
  - frame hashes and a PNG dump
  - storage round trip and read-only storage
  - the `--debug` null-page report
  - command-line errors
  - per-user storage (`--user-data`), and a check that the headless runner ignores settings files
  - the SDL3 frontend under SDL's `dummy` video driver, which must produce the same frame hashes as the headless runner, alone and with a settings file (Notepad-style, with fullscreen and integer scaling)

The expected frame hashes and console bytes are the same on every host; a difference means the emulation changed. To regenerate the images after changing `emu/demos` or the guest runtime, run:

```sh
scripts/offline.sh run python3 emu/tests/make_images.py
```

The full macOS regression (RTL comparison, Doom engine and save/load) is `scripts/offline.sh test`.

## Layout of the host code

- **`emu/host.h`:** every operating-system service the platform uses. That means the confined data directory, files, the monotonic clock, sleeping and the per-user directories. Any program that links `emu/platform.c` also links `host_posix.c` or `host_win32.c`; the bare CPU emulator (`main.c` and `pyro32.c`) needs neither.
- **`emu/host_posix.c`:** the macOS and Linux implementation.
- **`emu/host_win32.c`:** the native Windows implementation. It refuses guest path components that only Windows treats specially: `\`, `:`, reserved characters, trailing dots, and device names such as `CON` and `COM1`. It never follows a final symbolic link or junction.
- **`emu/frontend_headless.c` and `emu/frontend_sdl.c`:** the two frontends. Display and input live only in these.

The CPU core (`emu/pyro32.c`) and the devices (`emu/platform.c`) are plain ISO C11. Guest-visible behaviour, including error numbers, does not depend on the host.

The audio extension (`emu/audio.c`, on the `audio` branch) is also plain C. Its sound output uses SDL3 audio streams, which work on every host, and CMake builds it, with its `audio-devices` test, whenever the file is present. [docs/PORTABILITY.md](docs/PORTABILITY.md) records the host-dependency audit, how the audio branch merges, and what has been verified on each host.
