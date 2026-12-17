# Pyro

Pyro is a family of custom processors with their own instruction set, toolchain and emulator. It is complete enough to run the shareware release of Doom.

**Pyro was created by Tuna Büyükpınar, who owns and maintains the project.** Parts were implemented with AI coding assistants (Claude Code and OpenAI Codex) under Tuna Büyükpınar's direction; [CREDITS.md](CREDITS.md) describes who did what.

## What is here

| part | what it is | where |
|---|---|---|
| **Pyro-16** | The original Pyro CPU: a single-cycle, 16-bit processor in SystemVerilog with a Python assembler and simulation testbenches. Archived as found, and still testable. | [`archive/pyro16/`](archive/pyro16/README.md) |
| **Pyro-32** | The current 32-bit CPU and its 34-instruction ISA, written in SystemVerilog. It reuses Pyro-16's ALU and register file. | [`pyro32/pyro32.sv`](pyro32/pyro32.sv), [`rtl/`](rtl/) |
| **Emulator and virtual platform** | A C reference emulator of Pyro-32 plus a virtual computer around it. The computer has a framebuffer, keyboard, timer, console, confined file storage and an optional audio device. It runs headless or in an SDL3 window on Windows, Linux and macOS. | [`emu/`](emu/README.md), [BUILDING.md](BUILDING.md) |
| **Compiler and SDK** | A C compiler backend (Clang front end, Pyro code generation and optimizer), an assembler and linker, and a small C library and runtime. A command-line tool builds and runs applications. | [`pyro32/`](pyro32/), [`sdk/`](sdk/README.md), [docs/SDK_GUIDE.md](docs/SDK_GUIDE.md) |
| **Doom port** | DoomGeneric compiled by the Pyro toolchain and run as a Pyro-32 program, with native sound effects and FM music. | [PROJECT_STATE.md](PROJECT_STATE.md), [`emu/audio/`](emu/audio/README.md) |

## Emulation, not physical hardware

Pyro-32 exists as SystemVerilog RTL and as a C emulator. It has **not** been built as physical hardware: no FPGA or silicon implementation is part of this repository. What has been checked:

- **RTL:** the RTL runs in simulation (Icarus Verilog) with testbenches.
- **Emulator against RTL:** the emulator executes the same instructions as the RTL. A differential test compares their traces on 459 programs, cycle by cycle.
- **Doom:** Doom runs on the **emulator**. It has not been run on the RTL in simulation, which would be far too slow, or on real hardware.
- **Virtual devices:** the framebuffer, keyboard, storage and audio are specified in [docs/PLATFORM_SPEC.md](docs/PLATFORM_SPEC.md) and [docs/AUDIO_SPEC.md](docs/AUDIO_SPEC.md). They exist only in the emulator.

## Doom status

- **On the emulator:** shareware Doom boots, plays, saves and loads, with sound effects and music.
- **In this repository:** the Doom source is not included. The build fetches a pinned DoomGeneric snapshot.
- **The game data file:** `doom1.wad` is proprietary to id Software. It is not included and must never be added.
- **Builds:** building a Doom image currently needs the macOS offline setup described in [OFFLINE_SETUP.md](OFFLINE_SETUP.md).
- **Prebuilt Doom images are not distributed.** Their licensing questions are still open; see [LICENSING.md](LICENSING.md#open-questions-before-distributing-a-doom-image).

## Quick start (emulator)

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
build/pyro32-run emu/tests/images/hello.hex
```

This works on Windows (MSVC or MinGW, no WSL), Linux and macOS. See [BUILDING.md](BUILDING.md) for SDL3, the windowed frontend, controllers and settings. To build your own Pyro programs, read [docs/SDK_GUIDE.md](docs/SDK_GUIDE.md).

## Status

- **Version:** the current integrated version is the SDK 0.2 release candidate; see [RELEASE_NOTES.md](RELEASE_NOTES.md).
- **Continuous integration:** every push builds the emulator natively and runs its tests on five configurations: Windows with MSVC and with MinGW, Linux with GCC and Clang, and macOS on Apple Silicon.
- **Full regression:** the complete suite covers RTL comparison, the Doom engine and validation. It currently runs on Apple Silicon with the offline cache.

## License

Pyro's licenses depend on the component:

- **GPL-3.0-only:** the hardware description, emulator and tools.
- **MIT:** the guest runtime and headers that go into Pyro applications, so applications can use any license.
- **Third-party components** keep their own licenses.

See [LICENSING.md](LICENSING.md) for details.
