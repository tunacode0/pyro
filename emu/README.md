# Pyro-32 reference emulator

A C model of `pyro32/pyro32.sv`, inside the same machine as `pyro32/tb.sv`. It runs native hex images from `pyro32/cc.py` or `isa.Program.save`. One `pyro_step()` is one RTL clock cycle. The ISA, RTL and compiler are unchanged.

```sh
make -C emu                      # builds emu/pyro32emu
python3 pyro32/cc.py pyro32/tests/calls.c -o /tmp/calls.hex
emu/pyro32emu --data /tmp/calls.data.hex@0 /tmp/calls.hex     # result=00000369 cycles=1210, same line as tb.sv
python3 emu/difftest.py          # emulator against RTL; --fuzz N --seed S for more
```

Options: `--ram 16M` (default 64K, as in tb.sv), `--data FILE@ADDR` (preload RAM), `--max-cycles N`, `--trace FILE`, `--strict-uninit`, `--expect HEX`.

## Verification

`difftest.py` runs each program in the emulator and in `trace_tb.sv`, which wraps the unmodified RTL with tb.sv's memories and checks. Every cycle's PC, instruction, R1–R7, bus read and strobed write must match, and so must the final status and cycle count. Programs that halt are also run on `pyro32/tb.sv`, whose result and cycle count must match.

- The default run covers 445 programs and matches the RTL in every one. They include six C tests (DoomGeneric `m_bbox.c` among them), an edge-value matrix for all 16 register ops, immediates, every load and store lane, and control flow. Each fault cause, bus error, fetch error and timeout is also covered, plus 400 random programs. A 3000-program run with seed 7 also matched.
- Mutation check: planted bugs in sign extension, SAR, SLT, MULH, overflow division, branch operands, link value, R0, store lanes, alignment faults and bounds were all detected.
- `device_test.c` covers what the RTL cannot reach yet: memory-mapped devices, resumable run budgets and uninitialized-load detection.

## Findings

- Icarus wraps `INT_MIN / -1` to `INT_MIN` and gives `INT_MIN % -1 == 0`. Both are undefined in C, so the emulator special-cases them. Shift amounts use `Rb[4:0]`.
- Some encodings are easy to get wrong:
  - Branches compare **Rd** with **Ra**.
  - The 20-bit immediate overlaps the Rb field, so register ops ignore those bits.
  - JMP and CALL are absolute word targets with PC[31:28] = 0.
  - CALL and CALLR always link to R7, and CALLR reads Ra before overwriting it.
- Faults have four causes: illegal opcode 34–63, a JR/CALLR target that isn't a multiple of 4, a misaligned LOAD/STORE/LH/LHU/SH, and a zero divisor. On a fault nothing commits and the PC stays put. "Bad PC" (fetch outside the image) and "bad data address" (≥ 64 KiB) come from the bench, not the core. The emulator reports them as separate statuses.
- The `cycles` figure counts instructions retired before HALT.
- tb.sv RAM starts as X. The emulator tracks bytes that were never written and warns, or stops with `--strict-uninit`. Without `+zero`, a load of unwritten RAM appears as `x` in the RTL trace. The C tests make no such loads.
- Sub-word loads read the whole containing word, so a device read with side effects fires for any access width.
- Throughput is about 160 M instructions/s on this Mac. cc.py's -O0 code takes about 77 instructions per iteration of a loop that makes one call, so Doom-scale runs need the C core, not Python.
- `trace_tb.sv` reads `dut.regfile.registers`. Renaming either name in the RTL breaks it, not the emulator.

## Full profile

Use `--full image.hex` for 16 MiB RAM and automatic loading of image.data.hex. Compact mode still defaults to 64 KiB. The CLI has no MMIO handlers. See [the platform contract](../docs/PLATFORM_SPEC.md) and run `python3 pyro32/full_test.py` for the engine boot and synthetic device tests.

## Virtual platform

`pyro32-run` (headless) and `pyro32-sdl` (SDL3 window) run a platform image on the devices of the [platform contract](../docs/PLATFORM_SPEC.md), implemented in `platform.c`. Host code only emulates the CPU and peripherals. All guest code, DoomGeneric included, runs as Pyro-32 instructions.

```sh
make -C emu                      # pyro32emu, pyro32-run, pyro32-sdl (SDL3 from Homebrew)
python3 pyro32/build_engine.py   # build/doom.hex, doom.data.hex, doom.map
emu/pyro32-sdl --iwad ~/doom1.wad --data-dir build/doom-data build/doom.hex
python3 emu/platform_check.py    # devices, demos, SDL smoke test, engine boot
```

- **RAM:** 16 MiB by default. `--ram` accepts more, up to the MMIO window; the ABI v1 memory map needs at least 16 MiB.
- **Timer:** virtual by default in `pyro32-run` (cycles / `--clock-mhz` + slept ms), so runs repeat exactly. `pyro32-sdl` uses the host clock. Override with `--virtual` or `--realtime`.
- **Keyboard:** a 256-event queue. SDL maps Ctrl to fire (0xa3), Space to use (0xa2), Shift to run, Alt to strafe, plus arrows, Esc, Enter, F-keys and printable keys. Headless runs script keys with `--key FRAME:[+|-]NAME`.
- **Present:** each PRESENT ends a run slice, so the frontends show the exact frame. `--frame-hash` and `--dump-frame N:FILE.png` capture it.
- **Storage:** paths are relative to `--data-dir`. Absolute paths and `..` get EACCES. `doom1.wad` maps read-only to `--iwad`. Without `--data-dir`, writes fail with EROFS. Results use Linux errno numbers on every host. Guest buffers and strings must be initialized RAM above the 256-byte null guard.
- **MMIO misuse** (byte stores, unmapped offsets, unterminated strings, frames outside RAM) stops the machine with a bus error that names the cause.
- **Debugging:** crash reports show the symbolized PC, registers and LR from `image.map`. `--debug` adds a shadow call stack and stops at null-page accesses or when SP leaves 0x00e00000–0x00f00000. `--profile` lists the hottest functions. `--console FILE` copies console output.
- **Demos** in `demos/`, built by `platform_check.py`: hello (console), clock (timer), keys (keyboard), plasma (framebuffer, keys and timer), files (storage and WAD directory), crash (debug report).

Platform findings:

- Without a WAD the engine prints its banner, runs Z_Init, V_Init and M_LoadDefaults, then stops with "IWAD file 'doom1.wad' not found!" and exit −1 after 6.0 M cycles. 89% of those cycles go to m_config.c's name lookup (`unit88.compare`, `SearchCollection`).
- **Compiler blocker (in cc.py, left unchanged here):** after the allocas, the phi-copy scratch area starts at `scratch = size` with no realignment. Any function with a local whose size isn't a multiple of 4 plus an `||`, `&&` or `?:` phi gets misaligned stores. With the shareware IWAD the engine initializes through ST_Init (79 M cycles), then faults at `G_BuildTiccmd+0x27ac: STORE r1, 4114(r6)`. Reproducer: `int f(int a, int b) { char buf[3]; buf[0] = a; return (a || b) + buf[0]; }`. Using `scratch = align(size, 8)` fixes it. Until then the engine-gameplay checks in `platform_check.py` fail.
- With that one line changed in a scratch copy of cc.py, the engine works end to end with the shareware IWAD:
  - It presents the title after 0.3 G cycles, which matches the golden hash in `platform_check.py`.
  - Scripted keys reach E1M1, walk and fire.
  - A game saved from the menu lands in `.savegame/` in the data directory.
  - 45 frames under `--debug` show no null-page or stack violations.
  - `pyro32-sdl` runs it in real time.
- In-game frames take about 80 M cycles, roughly 2 frames/s at the emulator's 160–180 MIPS. 85% of in-game cycles are `memcpy` (45%) and `cmap_to_fb` (40%): DoomGeneric's 320×200 → 640×400 palette scaling running on the runtime's byte-wise `memcpy`. The 3D renderer takes under 10%.
- plasma.c takes 21 M cycles per 640×400 frame at -O0, about 8 frames/s.
- cc.py rejects `(unsigned)"literal"` passed directly as a call argument (a ptrtoint constant expression), and volatile stores. The demos avoid both.
