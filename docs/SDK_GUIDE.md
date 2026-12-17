# Pyro SDK 0.1: developer guide

The SDK builds native Pyro-32 programs from C, assembly or a mix of the two, and runs them on the virtual Pyro platform. It is not a cross-compiled host program: every instruction runs as Pyro-32 machine code inside the emulator. The other references are:

- [SDK_ABI.md](SDK_ABI.md): the calling convention and image format
- [SDK_ASSEMBLY.md](SDK_ASSEMBLY.md): the assembly language
- [PLATFORM_SPEC.md](PLATFORM_SPEC.md): the machine

## Requirements (macOS)

- **Apple clang** (Xcode Command Line Tools). It is used as the C front end (`-target wasm32`) and as the preprocessor for `.S` files.
- **python3**
- **A C compiler and make**, to build the emulator in `emu/`.
- **SDL3**, only for `--sdl`. Headless runs need no SDL.
- **iverilog**, only for the RTL agreement test in `pyro.py test`.

In this repository, prefix commands with `scripts/offline.sh run` to use the pinned offline toolchain. The examples below leave the prefix out.

## Getting started

```sh
make -C emu pyro32-run                 # once (pyro.py also builds it on first use)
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
| `<pyro/time.h>` | `pyro_ticks_ms()`, `pyro_sleep_ms(ms)`. Headless runs use deterministic virtual time. |
| `<pyro/input.h>` | `pyro_key_poll(&event)` and `PYRO_KEY_*` codes. These are Doom's key codes; Space is `PYRO_KEY_USE`. |

The platform delivers keys when a frame is presented. A program that waits for input must therefore keep calling `pyro_present`, as `sdk/examples/input` does. In headless runs, keys are scripted with `-- --key FRAME:KEY`.

## Examples

| example | shows |
|---|---|
| `sdk/examples/hello` | printf |
| `sdk/examples/asm_hello` | `main` written in assembly; calls `puts` and `printf` |
| `sdk/examples/mixed` | C calls a CRC-32 written in assembly, checked against a C version |
| `sdk/examples/graphics` | drawing, presenting, setting the title, timing |
| `sdk/examples/input` | polling keys; run `python3 sdk/pyro.py run sdk/examples/input --sdl` |
| `sdk/examples/files` | fopen, fprintf, fseek, fread, rename and remove under `--data-dir` |

For larger programs see `apps/` (records, text, heap, matrix, files) and the Doom port (`pyro32/build_engine.py`).

## Tests

`pyro.py test` runs three scripts:

- **`sdk/tests/asm_check.py`** (18 checks):
  - instruction encodings
  - the disassembler, compared with the emulator's own on 20,064 words
  - an assemble/disassemble round trip on 20,000 words
  - error reporting
  - a self-checking assembly program that covers all 34 instructions, on the emulator and cycle by cycle against the Verilog CPU
  - C↔assembly interop at -O0 and -O9 with `--strict-uninit`
  - symbol scoping, `.S` preprocessing, and header constants matching the platform
  - reproducible builds, the manifest, and every CLI command
- **`sdk/tests/examples_check.py`**: every example at -O0 and -O9, with expected output and status. The graphics frames must hash identically at both levels, and the files example must leave its data directory empty.
- **`sdk/tests/check.py`** (owned by Codex): libc compared with the host, and math precision.

## Limitations in 0.1

These come from the compiler (`pyro32/cc.py`) and libc, which Codex owns. Each was reproduced against this tree. The compiler reports an unsupported construct at build time; it never miscompiles one silently. The exception is the printf issue below.

| area | status | workaround |
|---|---|---|
| floating point | Float `* / -`, int↔float conversion and float↔double conversion work. **`float +` (`fadd`), double arithmetic, and float/double comparisons other than double `<` fail to build** (`unsupported IR: fadd …`); so does float negation (`fneg`). | Use integer or fixed-point arithmetic. |
| struct/union by value | Passing or returning one by value fails (`unsupported argument: … sret`). | Pass pointers. |
| `long double` | 128-bit in clang wasm32; not supported. | Use `double`. |
| inline assembly | `__asm__` fails (`unsupported IR: call void asm …`). | Write the function in a `.s` file. |
| `setjmp.h` | Missing. | — |
| printf `*` width and precision | **Wrong output, no error.** `printf("[%.*s] [%*d]\n", 2, "abcdef", 5, 42)` prints `[`, and the rest of that format string is lost. Later calls are not affected. | Write the width as a literal (`%.2s`), or copy into a buffer. |
| static data | Must fit below 1 MiB (the heap starts at `PYRO_HEAP_BASE`). | Use `malloc` for large buffers. |
| `main` | Only `int main(void)`; no argc or argv. | Use `--env` or files. |
| stack | 1 MiB, with no overflow detection. | Avoid large local arrays. |
| alignment | Objects aligned to more than 16 bytes are rejected. | — |

Limitations in the SDK itself:

- The assembler links through the C compiler's `compile_units`. `asm.install()` wraps that function at run time rather than `cc.py` offering a hook. The wrapper is harmless; a proper hook in `cc.py` would be cleaner.
- Assembly cannot use more than 4-byte alignment in `.text`. `.rodata` is not write-protected. A label made of exactly 8 hex digits cannot be a branch target.
- There is no separate object or library format. Every build compiles all of its sources at once, which takes seconds for SDK-sized programs.
- Debugging is limited to `--debug` (shadow call stack and backtrace on a fault), `--profile`, `--watch` and `pyro.py disasm` with the `.map` file. There is no source-level debugger.

## Requests for the compiler and libc owner (Codex)

In priority order for application developers:

1. **printf `*` width/precision** (`pyro32/format.c`). It loses output silently. Repro: `printf("[%.*s] [%*d]\n", 2, "abcdef", 5, 42)`; host output `[ab] [   42]`.
2. **`fadd`, `fneg`, double arithmetic and the full set of `fcmp` predicates** in `cc.py`, with soft-float helpers.
3. **Struct and union passing and return by value** (byval/sret). Once it lands, record the convention in `docs/SDK_ABI.md`.
4. **`setjmp`/`longjmp`.** With every register caller-saved, saving the context is just `sp`, `lr` and the return address. An assembly implementation in the runtime would be about 10 instructions.
5. **A supported hook in `cc.compile_units`** for non-C units, to replace the wrapper in `sdk/asm.py`.
6. **Inline assembly**, at least `asm volatile("")` barriers and simple single-instruction templates (optional).

None of these block the SDK 0.1 tools or Doom. Doom builds from the unchanged compiler.
