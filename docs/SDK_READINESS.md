# Pyro SDK readiness audit

This audit covers main `9f8aa61` ("…add the native SDK with host differential tests") and the unmerged `audio` branch, read only. Uncommitted work in progress on main at the time (in `scan.c`, `sdk/`, `apps/` and validation) was not audited.

**ISA status.** The ISA is treated as provisionally frozen. Nothing below requires an ISA or RTL change: every gap is in software.

## Summary

| Component | State | SDK 1.0 verdict |
|---|---|---|
| Native C compiler `pyro32/cc.py` | Runs Doom, 24 unit tests, 459/459 RTL differential programs and host-differential app and libc tests | **Reuse.** Close the language gaps listed below. |
| Optimizer `pyro32/opt.py` | Levels 0–11; default 9 (`coalesce`); measured in PROJECT_STATE | **Reuse as is** |
| Linker (`isa.Program.link` inside `compile_c`) | Links the whole program; runtime units are pulled in by unresolved symbol | **Reuse.** No object files or libraries in 1.0. |
| Assembler | **None for Pyro-32.** `assembler.py` is the legacy 13-opcode Pyro-16 tool. `isa.py` encodes instructions from Python only. | **New:** `pyro-as` on top of `isa.py` |
| Runtime and libc `pyro32/*.c` | About 60 functions in 12 headers, tested against host libc | **Reuse.** Fill the gaps below. |
| App builder `sdk/pyro.py`, `apps/app.py` | Builds a file or directory and runs it with `--strict-uninit` | **Reuse** as the core of the `pyro` CLI |
| Executable format (`.hex` + `.data.hex` + `.map`) | Loaded by the emulator and the RTL testbench | **Keep for 1.0**, plus a manifest |
| Emulator `emu/pyro32-run`, `pyro32-sdl` | About 190 MIPS; deterministic virtual time; SDL3 | **Reuse as is** |
| Devices: platform ABI v1, plus audio extension v1 (audio branch) | Specified in `docs/PLATFORM_SPEC.md` and `docs/AUDIO_SPEC.md` | **Reuse.** Wrap them in C APIs. |
| Debugging | Symbolized crashes, shadow stack, null and stack guards, uninit tracking, profiler, watches, store tracing, RAM dump | **Reuse.** Interactive debugging is future work. |
| Tests and offline build | `scripts/offline.sh` (network-guarded), RTL difftest, platform, validation, apps, SDK and audio checks | **Reuse.** Add one top-level SDK test entry point. |

## Compiler: `pyro32/cc.py`

**Pipeline.**
1. Clang (the version in the offline cache) compiles each `.c` file at -O0 to text LLVM IR, using the freestanding `wasm32` target for its ILP32 little-endian layout.
2. `cc.py` parses the IR with regular expressions and lowers it to symbolic Pyro instructions. 64-bit operations go through `wide.py`.
3. `opt.py` optimizes, and `Program.link` resolves labels into one image.
4. Statics are scoped per translation unit.

**Working:**
- All 80 DoomGeneric units
- 64-bit integer arithmetic, varargs, `switch`, function pointers and recursion
- Static initializers
- Multiple translation units, with local headers

**Gaps.** Probed on `9f8aa61` with small programs at -O9:

| Gap | Effect | Example error |
|---|---|---|
| `float`/`double` add, and most FP ops | Only the soft-float helpers Doom needs exist: int↔float conversion, `mul`/`div`/`sub` single, `fptrunc`/`fpext`, double `<` | `unsupported IR: fadd float` |
| Struct by value (parameter `byval`, return `sret`) | Common C idioms fail to compile | `unsupported argument: ptr … sret(%struct.P)` |
| Inline assembly | No escape hatch for special code | `unsupported IR: call i32 asm …` |
| `<setjmp.h>` / `setjmp`/`longjmp` | No header and no runtime | clang error |
| Static data over 1 MiB (minus 256 bytes) | Large arrays must go on the heap | `full image exceeds ROM or static RAM` |
| Constant pointer arithmetic in initializers | Found while writing the audio guest; worked around | `ptrtoint` constant expression rejected |
| Volatile `memcpy`/`memset` intrinsics | Refused | `volatile memory intrinsic` |
| Whole-program only | No separate compilation, archives or prebuilt libraries. Doom builds in about 5 s, so build time is acceptable for 1.0. | — |

## Runtime and libc

Headers in `pyro32/include`:
- `assert`, `ctype`, `errno`, `fcntl`, `inttypes`, `math`, `stdio`, `stdlib`, `string`, `strings`, `sys/stat`, `sys/types`, `unistd`, `pyro_platform`
- Clang's freestanding headers supply `stdint`, `stddef`, `stdarg` and `stdbool`.

`cc.py` pulls in each runtime unit only when the program references one of its symbols. The pieces:
- **stdio** (`io.c`, `format.c`, `scan.c`, `parse.c`):
  - Files over the storage MMIO, with 16 slots
  - The `printf` family, `sscanf` and `fscanf`
  - `stdin` is declared, but the platform has no console input device.
- **Heap** (`heap.c`): 13 MiB with 16-byte alignment and tracked request lengths.
- **Strings** (`strings.c`, `memory.c`): word-optimized `memcpy` and `memset`.
- **Math** (`trig.c`): `sin`, `atan` and `fabs` only.
- **Integer division helpers** (`runtime.c`).
- **Environment** (`env.c`): a build-time table via `sdk/pyro.py --env`.
- **Process** (`abort.c`): `abort` and `assert`; `exit` halts.

**Missing for a general C SDK:**
- `qsort`, `bsearch`, `strtol`/`strtoul`/`strtod`
- Most of `math.h`: `sqrt`, `cos`, `floor`, `pow`, …
- `time.h`: `clock` and `time` from TICKS
- `setjmp`
- Line input from a console; this needs a device.

## ABI and executable

`docs/PLATFORM_SPEC.md` specifies:
- ILP32 little-endian, with aligned word and halfword accesses.
- R0 = 0. Arguments in R1–R5, low word first. A value that does not fit, and every later argument, goes on the stack. Variadic arguments always go on the stack.
- Returns in R1, or R2:R1.
- R6 = SP, 16-byte aligned. R7 = return PC.
- Exit is HALT with the status in R1.

**Undocumented but enforced.** `opt.py`'s `flow()` treats CALL as clobbering R1–R5 and R7. Every general register is therefore caller-saved, and only SP survives a call. Assembly code must follow this, so the SDK ABI document has to state it.

**Startup.** Reset PC 0 runs a three-instruction stub: set SP, `CALL main`, `HALT`. `main` takes no `argc`/`argv`. The data image includes BSS, so there is no zeroing loop.

**Images.**
- `name.hex` is the ROM, one 32-bit word per line, loaded at 0.
- `name.data.hex` is the static RAM image, loaded at 0.
- `name.map` lists the code and data symbols.
- There is no version, entry-point, checksum or device-requirement field. `apps/README.md` already proposes a container format.

**Memory map:**

| Region | Range |
|---|---|
| Code ROM | 4 MiB |
| Static data (first 256 bytes reserved) | 0–1 MiB |
| Heap | 1–14 MiB |
| Stack | 14–15 MiB |
| Framebuffer reservation | 15–16 MiB |
| MMIO | 0xf0000000–0xf0001000 |

## Devices

| Interface | Registers | Gap for an SDK |
|---|---|---|
| Console | TX 0x00, output only | No input |
| Timer | TICKS 0x04 (ms), SLEEP 0x08 | None |
| Input | KEY 0x0c: one event per read; pressed flag; **Doom key codes** | No published key-code table beyond Doom's; no mouse or gamepad |
| Video | PRESENT 0x10 (640×400) and PRESENT_320 0x18 (320×200), both 0x00RRGGBB; TITLE 0x14 | No indexed hardware mode (palettes are converted by the guest); no C API |
| Storage | 0x100–0x118: open, create, close, size, read, write, remove, rename, mkdir | No directory listing or metadata beyond size; already wrapped by stdio |
| Audio (audio branch) | 0x200–0x224: PCM ring, rate, volume, underrun, time | Guest helpers live in `emu/audio/guest/pcm.c`, not in an SDK include path |

## Debugging and profiling

**Emulator:**
- Symbolized crash reports with registers and LR
- `--debug`: shadow call stack, null-page and stack-region checks, peak stack and call depth
- `--strict-uninit`
- `--profile`: per-function PC samples
- `--watch NAME[+OFF][>OFF2]`, `--trace-stores`, `--dump-ram`
- `--frame-hash`, `--dump-frame`
- `--audio-wav`, `--audio-hash`, `--audio-trace`

**Hardware level.** RTL simulation runs through iverilog (`tb/`, `pyro32/test16.sh`), and `emu/difftest.py` compares the emulator with the RTL cycle by cycle.

**Missing:**
- Breakpoints and single-stepping
- A GDB remote stub
- Source line tables: `.map` holds function and data symbols only.
- A standalone disassembler CLI: `pyro_disasm` exists in `emu/debug.c` but is used only for reports.

## Build and test infrastructure

**Suites:**

| Command | Coverage |
|---|---|
| `scripts/offline.sh test` | Legacy Pyro-16, compiler unit tests and survey, the engine build, full-memory RTL boot, emulator–RTL difftest, platform and engine checks |
| `make -C emu validate` | Validation against host-native DoomGeneric |
| `apps/app.py --test` and `apps/probe.py` | Apps compared with host Clang |
| `sdk/tests/check.py` | libc and trig compared with host libc |
| `emu/audio/audio_check.py` | Audio branch |

**Gaps:**
- `offline.sh test` does not run the app, SDK, validation or audio suites, so there is no single gate.
- No reproducible-build check: two builds are never compared, and the toolchain is not fingerprinted in the outputs.

## Blocking issues for SDK 1.0, by priority

1. **No assembler.** Assembly development is a stated SDK goal, and inline asm is unsupported.
2. **Floating point** covers only Doom's needs. General C programs that use `float` fail to compile.
3. **Struct by value** is unsupported in parameters and returns.
4. **The caller-saved register convention** is unwritten. It is required before anyone writes assembly.
5. **Headers are split:** platform constants are in `pyro32/include`, the audio constants and PCM helpers in `emu/audio`. There is no `pyro/*.h` API layer for video, input, time or audio.
6. **No single SDK test gate,** and no reproducibility check.
7. **The audio branch is unmerged.** A trial merge onto `9f8aa61` hits three textual conflicts; see `docs/AUDIO_FINAL_REPORT.md`.
