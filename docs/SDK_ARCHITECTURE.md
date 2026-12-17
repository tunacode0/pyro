# Pyro SDK 1.0 architecture proposal

**Scope.** This proposal covers bare-metal, single-application development for the virtual Pyro computer: no operating system, no ISA or RTL changes. It builds on what already works (see `SDK_READINESS.md`) and adds only what an SDK user cannot do today.

## Principles

1. **The ISA and platform ABI v1 are fixed.** Everything new is software, or an optional MMIO extension behind its own spec and ID register, as audio did.
2. **Keep the whole-program build model for 1.0.**
   - C and assembly sources join one `Program` and link once.
   - Object files and libraries are deferred: nothing in 1.0 needs them, and they would require a relocation format.
3. **Every tool is a thin wrapper over the existing modules:** `cc.py`, `opt.py`, `isa.py`, `sdk/pyro.py` and the emulator. There are no forks.
4. **Every SDK feature is accepted by a differential test:** against host Clang or libc, against the RTL, or against a golden hash.
5. **Builds are reproducible and offline,** with the toolchain pinned by the offline cache.

## Layout

```
sdk/
  pyro.py               CLI: build, run, test, disasm, profile (grows from today's sdk/pyro.py)
  as.py                 pyro-as: Pyro-32 assembler on isa.py (new)
  include/              libc headers (today pyro32/include) and:
    pyro/platform.h       memory map and MMIO constants (today pyro_platform.h)
    pyro/video.h          present 320x200 / 640x400, title, 8-bit palette helper
    pyro/input.h          key events and the key-code table (KEY register)
    pyro/time.h           ticks_ms, sleep_ms
    pyro/audio.h          PCM ring API (today emu/audio/guest/pcm.h + pyro_audio.h)
    pyro/storage.h        raw storage commands (stdio stays the main file API)
  lib/                  C sources of the above, compiled per application as today's runtime units are
  examples/             hello, files, graphics, input, tone, music, asm-from-C
  tests/                SDK gate: libc, ABI, assembler, examples
docs/SDK_ABI.md         the normative ABI (new; see below)
```

`cc.py` and the runtime sources stay where they are in `pyro32/`. `sdk/include` either re-exports or becomes the canonical copy, whichever the guest runtime prefers; the choice must be made once, in milestone S1.

## Toolchain flow

```
app/*.c ──clang -O0 (pinned)──▶ LLVM IR ──cc.py──▶ symbolic code ─┐
app/*.s ──────────pyro-as────────────────────────▶ symbolic code ─┼─▶ opt.py ─▶ Program.link ─▶ app.hex
runtime + sdk/lib (on unresolved symbols) ─────────────────────────┘                          app.data.hex
                                                                                              app.map, app.manifest.json
```

**Assembly units.** These emit the same symbolic instructions as `cc.py`, so C can call assembly and assembly can call C.
- They obey the ABI: arguments in R1–R5, the result in R1 (or R2:R1), and only SP preserved.
- `opt.py` treats them as opaque functions; there is no cross-unit optimization.
- Inline asm stays unsupported in 1.0. Separate `.s` functions cover the need.

## ABI: `docs/SDK_ABI.md`, normative

Consolidate the rules from `PLATFORM_SPEC.md` and the compiler's actual behaviour:
- **Types.** ILP32 little-endian. `char` is signed, `long` is 32-bit, `long long` 64-bit, `double` 64-bit (IEEE, soft-float).
- **Registers.**
  - R0 = 0.
  - R1–R5 carry arguments and are caller-saved. R1 (and R2:R1) carries the result.
  - R6 = SP, callee-preserved, 16-byte aligned at calls.
  - R7 = return address, caller-saved.
- **Arguments.** Pass in registers low word first, then the stack. Varargs always go on the stack.
- **Structs.** Struct by value, once supported, follows Clang's wasm32 IR lowering: `byval` copies go on the stack, and `sret` takes the first register.
- **Startup and exit.** Startup stub at PC 0, then `int main(void)`. Exit is HALT with the status in R1. `abort` exits with 134.
- **Images.** The `.hex`/`.data.hex` pair loads at 0 on separate buses.
- **Manifest.** `app.manifest.json` records:
  - ABI version 1 and ISA `pyro32-v1`
  - Code and data sizes
  - SHA-256 of both images
  - Required extensions (for example `audio-v1`)
  - The toolchain fingerprint: Clang version, plus hashes of `cc.py`/`opt.py`/runtime
- **Loading.** Loaders that do not understand the manifest ignore it, so the RTL testbench is unaffected.

## Platform APIs

These are small C layers over the existing registers. No new hardware is needed.

| Header | API sketch | Backed by |
|---|---|---|
| `pyro/video.h` | `pyro_present(const uint32_t *xrgb, int w, int h)` for 320×200 or 640×400; `pyro_palette_expand(const uint8_t *idx, const uint32_t pal[256], uint32_t *out, n)`; `pyro_set_title` | PRESENT, PRESENT_320, TITLE |
| `pyro/input.h` | `int pyro_key_poll(pyro_key_event *e)`; `PYRO_KEY_*` codes (the existing Doom-compatible set, published as v1) | KEY |
| `pyro/time.h` | `uint32_t pyro_ticks_ms(void)`; `void pyro_sleep_ms(uint32_t)` | TICKS, SLEEP |
| `pyro/audio.h` | `pcm_open/space/queued/frame/contiguous/commit/write/drain/close`; `pyro_audio_present()` | Audio extension v1 (moved from `emu/audio/guest`) |
| `stdio.h` | Files, as today | Storage |

**Detecting audio.** A v1-only host stops the machine at 0x200, so an app cannot probe for audio safely. Instead the manifest declares `audio-v1`, and `pyro run` refuses to start the app on a host without it. No new register is needed.

## CLI

| Command | Function | Builds on |
|---|---|---|
| `pyro build DIR\|FILE [-O N] [-o OUT] [--env K=V]` | Compile and link C and `.s`; write image, map and manifest | `sdk/pyro.py`, `apps/app.py` |
| `pyro run IMAGE [--sdl] [emulator flags]` | Run headless or windowed; check the manifest's extensions | `pyro32-run`, `pyro32-sdl` |
| `pyro test` | The SDK gate | `sdk/tests`, `apps`, audio checks |
| `pyro disasm IMAGE [--map]` | Symbolized listing | logic from `emu/debug.c` `pyro_disasm` |
| `pyro profile IMAGE` | `--profile` with a sorted function table | emulator |
| `pyro rtl IMAGE` | Run in the iverilog RTL for small programs | `tb/`, `difftest.py` |

## Scope split

| SDK 1.0, mandatory | Future |
|---|---|
| C compiler with the gaps closed: full soft-float `float`/`double`, struct by value, constant pointer initializers | Object files, static libraries, ELF or a container loader |
| `pyro-as` assembler and C↔asm calls | Inline assembly |
| libc additions: `qsort`, `bsearch`, `strtol`/`strtoul`/`strtod`, `setjmp`/`longjmp`, core `math.h` (`sqrt`, `floor`, `ceil`, `fmod`, `cos`, `pow`, `exp`, `log`), `time.h` from TICKS | Locale, wide characters, `stdin` line input (needs a console RX extension), threads |
| `pyro/*.h` APIs for video, input, time, audio and storage | Hardware palette or blitter (needs an RTL or spec change), mouse, gamepad |
| Normative `SDK_ABI.md`; manifest with extensions and toolchain fingerprint | Versioned container with checksum and entry point |
| `pyro build/run/test/disasm/profile` | Interactive debugger, GDB stub, source line tables from `!dbg` IR |
| Examples with golden frame and audio hashes; getting-started guide for macOS | Package manager, Linux and Windows packaging |
| One offline test gate and a reproducible-build check | Any operating system, multitasking or program loading at runtime |

## Roadmap

Each milestone lists its dependencies, risks and acceptance test. "Unchanged" means the Doom golden and frame hashes, 459/459 emulator–RTL matches, and the existing suites still pass.

| # | Milestone | Depends on | Risks | Acceptance |
|---|---|---|---|---|
| S0 | **Integrate the audio branch.** Resolve 3 textual conflicts; add `audio_check` to the gate. | — | Conflicts in `run.c`/`frontend_sdl.c` exit reporting; main's in-progress work | The merged tree passes the offline suite, audio checks, SDK, apps and validation (trial done; see `AUDIO_FINAL_REPORT.md`) |
| S1 | **ABI and layout freeze.** `SDK_ABI.md`, `sdk/include` layout, `pyro/platform.h`, manifest writer. | S0 | Ownership of headers (guest runtime); breaking include paths for Doom | ABI tests (`pyro32/tests/abi.c`, `calls.c`) cite the document; Doom and apps build unchanged; manifest hashes match the images |
| S2 | **Compiler gaps:** soft-float add and all predicates and conversions for `float`/`double`; `byval`/`sret`; constant pointer expressions. | S1 | Regex IR parsing breaks on new IR forms; soft-float cost; changes to the compiler | Host-differential vectors per operation (extend the 50,000 float vectors to double) at O0 and O9; struct tests against host Clang; unchanged |
| S3 | **`pyro-as`:** the `emu/debug.c` disassembly syntax, labels, `.text/.data/.word/.half/.byte/.ascii/.align/.global`, `li`/`la`/`call` pseudo-ops, linked into `Program`. | S1 | Diverging encodings between `isa.py` and the RTL | Round trip `disasm(asm(x)) == x` for all 34 opcodes and immediate edges; asm↔C ABI tests; assembled programs match the RTL in `difftest` |
| S4 | **libc completion** (the 1.0 list above), `setjmp`/`longjmp` written in `pyro-as`. | S2, S3 | Math accuracy; code size | `sdk/tests/check.py` host-differential: exact results for integer and string functions; documented ULP bounds for math |
| S5 | **Platform APIs and examples:** `pyro/*.h`, PCM helpers moved from `emu/audio/guest`, 7 examples. | S1, S0 | API churn; audio is optional on hosts | Each example runs headless with a golden frame or audio hash and via SDL with dummy drivers; the audio example is refused cleanly by a `--no-audio` host through the manifest |
| S6 | **CLI, gate and reproducibility:** `pyro` subcommands; `pyro test` runs every suite; two clean builds compared. | S3–S5 | Runtime of the gate (~15 min with validation); host Clang drift | Identical `.hex`/`.data.hex`/manifest from two clean checkouts; the gate passes offline with the network denied |
| S7 | **Release:** docs (getting started on macOS, ABI, API reference, limitations), version 1.0.0, changelog. | S6 | Stale docs | A new user builds and runs every example from the docs alone, in a clean clone with the offline cache |

**Ordering.** S2 and S3 can proceed in parallel after S1. S5 can start after S1, before the compiler work lands, because its APIs use only integers.

**Cross-cutting risks:**
1. **Clang IR fragility.** `cc.py` parses text IR, so the Clang version is part of the ABI. Pin it, and fingerprint it in the manifest.
2. **Ownership.** S2 and S4 change compiler- and runtime-owned files. Agree on who implements, and land them behind the differential tests.
3. **Soft-float speed.** It is slow, so document that integer or fixed-point code is preferred for real-time work, as Doom and the audio synthesiser do.
4. **Doom key codes as the input ABI.** They are fixed in v1. Publishing them is cheaper than changing them.
