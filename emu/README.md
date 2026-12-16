# Pyro-32 reference emulator

A C model of `pyro32/pyro32.sv` at 6722dc9, inside the same machine as `pyro32/tb.sv`. It runs native hex images from `pyro32/cc.py` or `isa.Program.save`. One `pyro_step()` is one RTL clock cycle. The ISA, RTL and compiler are unchanged.

```sh
make -C emu                      # builds emu/pyro32emu
python3 pyro32/cc.py pyro32/tests/calls.c -o /tmp/calls.hex
emu/pyro32emu /tmp/calls.hex     # result=00000369 cycles=1210, same line as tb.sv
python3 emu/difftest.py          # emulator against RTL; --fuzz N --seed S for more
```

Options: `--ram 16M` (default 64K, as in tb.sv), `--data FILE@ADDR` (preload RAM), `--max-cycles N`, `--trace FILE`, `--strict-uninit`, `--expect HEX`.

## Verification

`difftest.py` runs each program in the emulator and in `trace_tb.sv`, which wraps the unmodified RTL with tb.sv's memories and checks. Every cycle's PC, instruction, R1–R7, bus read and strobed write must match, and so must the final status and cycle count. Programs that halt are also run on `pyro32/tb.sv`, whose result and cycle count must match.

- The default run covers 443 programs and matches the RTL in every one. They include the four C tests (DoomGeneric `m_bbox.c` among them), an edge-value matrix for all 16 register ops, immediates, every load and store lane, and control flow. Each fault cause, bus error, fetch error and timeout is also covered, plus 400 random programs. A 3000-program run with seed 7 also matched.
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

## Device integration

The data bus mirrors the core's ports. A `pyro_device` claims a word-aligned range outside RAM. It receives word reads, and writes with the RTL's own `wdata`/`wstrb`, so a device written for the emulator maps one-to-one onto an RTL peripheral. No addresses exist yet: define them in the RTL and bench first, then call `pyro_map()` with the same values. A frontend runs slices and services the host between them:

```c
while ((s = pyro_run(&m, 100000)) == PYRO_RUNNING) { poll_keys(); present(m.ram + fb); }
```

- **Framebuffer:** either RAM-backed (the frontend reads `m.ram` between slices) or a device with its own buffer.
- **Keyboard:** a FIFO register; a read pops one event.
- **Timer:** derive time from `m.cycles` for reproducible runs, or from the host clock when interactive.
- **WAD storage:** a device with offset, length and RAM-address registers that copies straight into `m.ram` and sets `m.ram_init`. That covers `w_file_stdc.c`'s seek/read.
