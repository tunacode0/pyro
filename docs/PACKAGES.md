# Standalone Pyro SDK and emulator

Extract the archive for your operating system and architecture. Open a terminal
in the extracted directory. Install Python 3.9 or later and Clang on the host.
Use LLVM for Windows or Linux, or the Xcode command-line tools on macOS. The
SDK finds Clang on PATH. Set `PYRO_CLANG` to the executable path if needed.
Use `python3` on systems where `python` is unavailable, or `py -3` on Windows.

```text
python sdk/pyro.py doctor
python sdk/pyro.py new sample --asm
python sdk/pyro.py run sample -- --strict-uninit
```

The sample prints `sample: add3(1, 2, 3) = 6`. The SDK also provides `build`
for guest images and `run sample --sdl` for windowed runs. The standalone emulator
executables are in `bin/`. Run without arguments for usage.

## Build and verify a package

Use CMake 3.21+, Python 3.9+, a host C toolchain and SDL3's host development dependencies.
On Windows use the Visual Studio x64 generator (`-A x64`); on macOS use
Apple Clang from an arm64 shell. Linux graphical packages need the
X11/Wayland, input and audio development libraries listed in the repository's
`BUILDING.md` and emulator workflow. SDL3 is linked statically and uses the
operating system's graphics and audio services at runtime. The Linux CI build
targets Ubuntu 24.04 x64. Windows MSVC builds may require Microsoft's x64
Visual C++ Redistributable. Minimum macOS versions below the build host are
unverified.

```text
cmake -S . -B build/package -DPYRO_PACKAGE=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build/package --config Release --parallel
ctest --test-dir build/package -C Release --output-on-failure
cpack --config build/package/CPackConfig.cmake -C Release -B build/packages
python scripts/check_package.py build/packages
```

The default SDL fetch verifies the archive SHA-256 declared in CMake. For an
offline build pass `-DFETCHCONTENT_SOURCE_DIR_SDL3=/path/to/SDL3-3.4.14`
at configure time using a source tree verified against that archive.

## Distribution and notices

Keep `LICENSING.md`, `CREDITS.md` and `LICENSES/` with the package. The SDK
tools and emulator are GPL-3.0-only. The guest runtime and headers are MIT.
See the additional permission in `LICENSING.md` for emitted startup code and
generated project templates. SDL 3.4.14 retains its own notices in
`LICENSES/SDL3/`. Python and Clang are host dependencies obtained separately.

When distributing binaries, offer the exact corresponding Pyro and SDL source
alongside the archive, including any build or source changes. Associate the
archive with the exact Pyro build commit. CI records it in `SOURCE.txt`.
For local distribution builds, pass `-DPYRO_PACKAGE_REVISION=<commit>` when
configuring a clean checkout. The Pyro source comes from
<https://github.com/tunacode0/pyro>. The pinned SDL source and its full upstream
notices are available at
<https://github.com/libsdl-org/SDL/releases/tag/release-3.4.14>.
Standalone archives exclude Doom images, adapters, sources, IWADs and offline
caches.
