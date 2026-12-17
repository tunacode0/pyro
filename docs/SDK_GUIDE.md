# Pyro SDK 0.2 developer guide

The SDK builds native Pyro-32 programs from C, assembly or a mix of the two, and runs them on the virtual Pyro platform. The emulator runs the generated native Pyro-32 machine code. The other references are:

- [SDK_ABI.md](SDK_ABI.md): the calling convention and image format
- [SDK_ASSEMBLY.md](SDK_ASSEMBLY.md): the assembly language
- [PLATFORM_SPEC.md](PLATFORM_SPEC.md): the machine

## Requirements

Python 3.9 or newer and Clang with wasm32 LLVM IR support. The SDK finds Clang on PATH or uses `PYRO_CLANG`. `pyro.py doctor` checks the target and reports available runners.

Build and assemble use Python and Clang directly. To run an image, supply the separately built emulator. Set `PYRO_RUNNER` (headless), `PYRO_SDL` (window) or `PYRO_EMU_BUILD` (CMake binary directory). Discovery recognizes `Release` and `Debug` subdirectories, the `emu` source build, PATH, and the `.exe` suffix on Windows. RTL testing also uses Icarus Verilog and VVP on PATH. Set `PYRO_REQUIRE_RTL=1` in CI to require that comparison.

The optional macOS `scripts/offline.sh run` wrapper uses the pinned local tools. Execution has been verified on Apple Silicon macOS. Linux and Windows execution remain to be verified.

## Getting started

```sh
python3 sdk/pyro.py doctor
python3 sdk/pyro.py new myapp          # creates myapp/main.c
python3 sdk/pyro.py run myapp          # build and run headless
python3 sdk/pyro.py new myasm --asm    # main.c plus add3.s
```

The exit status of `pyro.py run` is the program's status: `main`'s return value, or a fault code from the emulator.

## Commands

| command | what it does |
|---|---|
| `pyro.py build SRC [-O N] [-o OUT.hex] [--env K=V]` | Compile a `.c`, `.s` or `.S` file, or every such file in a directory, into one image. The default level is `-O9`; `-O0` gives the least transformed code. Writes `.hex`, `.data.hex`, `.map` and `.manifest.json`. The default output is `build/apps/O<N>/NAME.hex`. |
| `pyro.py run SRC\|IMAGE.hex [--sdl] [--data-dir DIR] [--iwad WAD] [-- EMU ARGS]` | Build if needed, then run. `--sdl` opens a window with keyboard input and real time. `--data-dir` gives stdio file access to that directory only. Everything after `--` goes to the emulator, for example `--strict-uninit`, `--debug`, `--max-cycles N`, `--max-frames N`, `--key FRAME:KEY`, `--frame-hash` or `--profile`. Run `emu/pyro32-run` with no arguments for the full list. |
| `pyro.py as FILE.s -o OUT.hex [-I DIR] [-D NAME=V]` | Assemble a standalone image with no C runtime. Execution starts at address 0. |
| `pyro.py disasm IMAGE.hex [--map FILE]` | Disassemble with symbols. |
| `pyro.py new DIR [--asm]` | Create a new application. |
| `pyro.py test` | Run the SDK test suite (below). |
| `pyro.py doctor` | Check the LLVM target and show runner discovery. |
| `pyro.py version` | Print the SDK version and the toolchain fingerprint. |
| `pyro.py SRC [-O N] [-o OUT] [--run]` | The original form from before 0.1. It still works for scripts that use it. |

Two things about the build output:

- Builds are reproducible. The same sources and toolchain give byte-identical images, and `.manifest.json` records SHA-256 hashes of both images, the sources and a toolchain fingerprint.
- A build error is printed as `pyro: error: …` and gives exit status 2.

## Headers

Standard C headers come from `pyro32/include`, which covers stdio, stdlib, string, ctype, math, errno, assert, inttypes, unistd and fcntl. The SDK adds these:

| header | contents |
|---|---|
| `<pyro/platform.h>` | Memory map and MMIO register numbers. In C it also gives `pyro_read` and `pyro_write`; in `.S` files, plain constants. |
| `<pyro/video.h>` | `pyro_framebuffer()`, `pyro_present(pixels)` (320×200 XRGB), `pyro_present_wide(pixels)` (640×400), `pyro_set_title`, `pyro_palette_expand`, `PYRO_RGB` |
| `<pyro/audio.h>` | Optional AUD1 extension. Configure and feed a stereo PCM ring using `pyro_audio_init`, `pyro_audio_queue`, `pyro_audio_play` and `pyro_audio_stop`. Use an audio-capable runner. |
| `<pyro/time.h>` | `pyro_ticks_ms()`, `pyro_sleep_ms(ms)`. Headless runs use deterministic virtual time. |
| `<pyro/input.h>` | `pyro_key_poll(&event)` and `PYRO_KEY_*` codes. These are Doom's key codes; Space is `PYRO_KEY_USE`. |

Scripted keys are injected on presentation (or before the first frame for frame zero). A program that waits for input must therefore keep calling `pyro_present`, as `sdk/examples/input` does. In headless runs, keys are scripted with `-- --key FRAME:KEY`.

## Examples

| example | shows |
|---|---|
| `sdk/examples/hello` | printf |
| `sdk/examples/asm_hello` | `main` written in assembly; calls `puts` and `printf` |
| `sdk/examples/mixed` | C calls a CRC-32 written in assembly, checked against a C version |
| `sdk/examples/graphics` | drawing, presenting, setting the title, timing |
| `sdk/examples/input` | polling keys; run `python3 sdk/pyro.py run sdk/examples/input --sdl` |
| `sdk/examples/search` | qsort and bsearch with guest callbacks |
| `sdk/examples/audio` | AUD1 buffers, playback and timing |
| `sdk/examples/files` | fopen, fprintf, fseek, fread, rename and remove under `--data-dir` |

For larger programs see `apps/` (records, text, heap, matrix, files) and the Doom port (`pyro32/build_engine.py`).

## Tests

`pyro.py test` runs the assembler, examples, libc and compiler checks.

- **`sdk/tests/asm_check.py`** checks:
  - instruction encodings
  - the disassembler, compared with the emulator's own on 20,064 words
  - an assemble/disassemble round trip on 20,000 words
  - error reporting
  - a self-checking assembly program that covers all 34 instructions, on the emulator and cycle by cycle against the Verilog CPU
  - C↔assembly interop at -O0 and -O9 with `--strict-uninit`
  - symbol scoping, `.S` preprocessing, and header constants matching the platform
  - reproducible builds, the manifest, and every CLI command
- **`sdk/tests/examples_check.py`**: the base platform examples at -O0 and -O9, with expected output and status. The graphics frames must hash identically at both levels, and the files example must leave its data directory empty.
- **`sdk/tests/check.py`** (owned by Codex): libc compared with the host, and math precision.

- **`sdk/tests/compiler_check.py`** compares dynamic formatting, aggregates and floating-point operations with native Clang at O0 and O9.
- **`sdk/tests/audio_check.py PATH_TO_AUDIO_RUNNER`** checks stereo PCM at both levels against the AUD1 emulator from the audio branch.

## Compiler and runtime coverage

The C subset uses ILP32 and supports structs/unions by value, scalar binary32/binary64 addition, subtraction, multiplication, division, negation, ordered and unordered comparisons, and conversions with 32-bit integers. Floating-point arithmetic uses round-to-nearest-even. NaN payloads and a floating-point environment are outside this ABI. Inline assembly, setjmp/longjmp, long double, and general unaligned packed field access are outside the supported subset. For strict memory diagnostics, initialize any padding that will be copied with an aggregate.

The formatter supports dynamic width and precision, decimal fixed-point binary64 output, and long-long integers. It remains a subset, including conversion and flag limitations such as no exponential output. The existing seekable-file, allocator and string functions are supplemented by qsort and bsearch. The host provides storage, video, input and time through the existing platform contract. An AUD1 guest requires an AUD1 host. Run it explicitly through `PYRO_RUNNER` or `PYRO_SDL`. The tested audio branch emits correct PCM bytes and currently labels the WAV format as 2 instead of PCM format 1. Some WAV readers reject that capture.

Images include an address-based symbol map and a reproducibility manifest. Source-level debug information and separately linked object files are outside this release. Startup takes `int main(void)`. Static storage fits below 1 MiB and the stack is 1 MiB.
