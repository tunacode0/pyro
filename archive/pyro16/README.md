# Pyro-16: the original Pyro processor (archive)

Pyro-16 is the first Pyro CPU: a single-cycle, 16-bit processor written in SystemVerilog, with a small Python assembler and Icarus Verilog testbenches. Everything in this project grew out of it. The modern 32-bit Pyro-32, which runs Doom, still reuses two of its modules.

This directory preserves Pyro-16 as it was found, in a layout that can still be used. You don't need to read any Pyro-32 code to understand it.

Each statement below is marked by its source:

- **[src]**: read from the surviving source code.
- **[sim]**: observed in simulation during archival (Icarus Verilog 13.0, 2026-12-17).
- **[doc]**: from the original documentation (`docs/TESTING.md`, written in Turkish).
- **[assumption]**: not established by the sources.

## Provenance

| | |
|---|---|
| Original sources | Imported into git in **50e3200** (tag **`pyro16-original`**, 2026-12-16), "Preserve original Pyro-16 source, tests and program image". There is no earlier git history. The working-copy file dates are 2026-09-09 and 2026-09-10 (`instruction_decoder.sv`). |
| First modern change | **6722dc9** made `alu.sv` and `register_file.sv` take a `WIDTH` parameter (default 16) so that Pyro-32 could reuse them, and added `pyro32/test16.sh` to keep running the Pyro-16 benches. |
| Archival | Branch `archive-pyro16`. Files were moved here with `git mv`, so `git log --follow` traces them back to 50e3200. Every original file in this directory is byte-identical to the tag (see [docs/MIGRATION.md](docs/MIGRATION.md)). |

**Purpose [assumption].** No surviving document states the design goals. The sources suggest a learning or hobby CPU that was built up one feature at a time:

- Every comment and message is in Turkish.
- `rtl/test.sv` prints "Pyro Denemesi 1" ("Pyro attempt 1").
- TESTING.md is organised as "how to test each new feature" and calls the 6-bit immediate "a design limit not yet solved (to be solved later by widening the immediate)".
- A comment in `instruction_memory.sv` mentions hand-written instructions that were removed.

There is no evidence that it was ever synthesized for an FPGA. Only simulation material survives.

## Architecture

### Overview [src]

- **Single-cycle, Harvard architecture.** Instruction memory and data memory are separate. Each instruction completes in one clock cycle; registers, data memory and the PC update on the rising edge.
- **16-bit data and 16-bit instructions.** There is an 8-bit program counter.
- **Reset.** `rst` is asynchronous, active high, and clears the PC and all registers. Data memory is not reset; it is zeroed only by its simulation `initial` block.
- **No HALT, interrupts, I/O, stack or call/return.** Execution never stops (see the control-flow section).

### Registers [src]

- **Eight 16-bit registers, R0–R7.** **R0 always reads as 0**, and writes to it are ignored. R1–R7 are general purpose.
- **No special-purpose registers.** There is no stack pointer, link register, flags or status register. The ALU computes a `zero_flag`, but the datapath leaves it unconnected and no instruction uses it.
- **Three combinational read ports.** One of them (`rbranch`) reads the register named in the *destination* field. BEQ/BNE use it for their first operand, and STORE uses it for the data to store.

### Memory and addressing [src]

| memory | size | access |
|---|---|---|
| Instruction memory | 256 × 16-bit words | read asynchronously at the PC. It is loaded by `$readmemb("program.hex")` **relative to the simulator's working directory**; words the file does not cover are 0. |
| Data memory | 256 × 16-bit words | word-addressed. Reads are asynchronous; writes happen on the rising edge. Initialized to 0 in simulation. |

- LOAD and STORE use **register-indirect addressing only**: the address is the low 8 bits of the base register, with no offset.
- There are no byte or halfword accesses.
- Instruction addresses count instructions (words), not bytes.

### Instruction encoding [src]

Every instruction is one 16-bit word with the opcode in bits 15:12.

```
 15   12 11    9 8     6 5     3 2     0
+-------+-------+-------+-------+-------+
|opcode |  rd   |  rs1  |  rs2  |  000  |   R-type: ADD SUB MUL DIV AND OR XOR
|opcode |  rd   |  000  |     imm6      |   LI
|opcode |  ra   |  rb   |    off6       |   BEQ BNE   (compare ra with rb)
|opcode |  r    | base  |    000000     |   LOAD (r = destination), STORE (r = data)
|opcode | 0000      |     addr8         |   JMP       (bits 11:8 ignored)
+-------+-------+-------+-------+-------+
```

| opcode | assembly | operation |
|---|---|---|
| 0000 | `LI rd, imm` | rd ← sign-extend(imm6), range −32…31 |
| 0001 | `ADD rd, rs1, rs2` | rd ← rs1 + rs2 (mod 2¹⁶) |
| 0010 | `SUB rd, rs1, rs2` | rd ← rs1 − rs2 |
| 0011 | `MUL rd, rs1, rs2` | rd ← low 16 bits of rs1 × rs2 |
| 0100 | `DIV rd, rs1, rs2` | rd ← rs1 / rs2, **unsigned**. Dividing by zero writes `x` in simulation [sim]; there is no fault. |
| 0101 | `AND rd, rs1, rs2` | rd ← rs1 & rs2 |
| 0110 | `OR rd, rs1, rs2` | rd ← rs1 \| rs2 |
| 0111 | `XOR rd, rs1, rs2` | rd ← rs1 ^ rs2 |
| 1000 | `JMP target` | PC ← addr8 (absolute) |
| 1001 | `BEQ ra, rb, target` | if ra = rb: PC ← PC + 1 + sign-extend(off6) |
| 1010 | `BNE ra, rb, target` | if ra ≠ rb: PC ← PC + 1 + sign-extend(off6) |
| 1011 | `LOAD rd, [rb]` | rd ← DMEM[rb & 0xff] |
| 1100 | `STORE rs, [rb]` | DMEM[rb & 0xff] ← rs |
| 1101–1111 | — | Undefined. The decoder raises no control signals, so these execute as no-ops [src, sim]. |

- There are 13 instructions in all.
- The ALU operation is `opcode[2:0]`: 000 passes B, 001–111 are ADD…XOR.
- There are no shift or compare instructions, and no signed division.
- Equality is the only branch condition.

### Control flow [src, sim]

- **Sequential execution.** The PC advances by 1 every cycle and **wraps from 255 to 0**.
- **JMP** is absolute: it can reach any of the 256 instructions.
- **BEQ/BNE** are relative to the next instruction, with a range of −32…+31.
- **Falling off the end of a program.** The zero words that follow decode as `LI R0, 0`, which does nothing. The CPU executes them until the PC wraps, then **runs the program again from address 0** [sim]. Benches stop the simulation after a fixed number of cycles.

## Assembler (`assembler.py`)

It is a two-pass Python 3 assembler with no dependencies. It reads `program.pyro` and writes `program.hex`, both **in the current directory**. The file names are fixed [src].

```sh
cd archive/pyro16
python3 assembler.py            # program.pyro -> program.hex
```

**Syntax [src, sim]:**

- One instruction per line. `//` starts a comment.
- Operands are separated by commas or spaces.
- Mnemonics and register names are not case-sensitive.
- A label must be **alone on its line**, as `name:`. `loop: ADD …` is rejected as an unknown instruction.
- Numbers are **decimal only**; `0x10` is rejected.
- Branch and jump targets may be labels or decimal addresses.
- LOAD and STORE are written `LOAD R2, [R1]` and `STORE R3, [R1]`.

**Output.** One instruction per line in binary, with `_` between fields, for example `0001_011_001_010_000`. This is what `$readmemb` reads.

**Error handling (historical behaviour).**

- **Silent truncation.** Values out of range are **masked without warning** [sim]:
  - `LI R1, 40` assembles to −24.
  - Branch offsets are masked to 6 bits.
  - `JMP 300` becomes `JMP 44`.
- **Crashes.** Unknown mnemonics, unknown registers and undefined labels stop it with a Python exception (`ValueError` or `KeyError`). The messages are in Turkish.

## Running it

Requirements: Python 3 and Icarus Verilog. On macOS, `brew install icarus-verilog`; TESTING.md gives the original `apt-get` command.

```sh
cd archive/pyro16
scripts/check.sh        # everything, self-checking (about 2 s)
sh scripts/test16.sh    # the four original benches, printing their traces
```

The original commands in [docs/TESTING.md](docs/TESTING.md) still work as written: the directory it calls `pyro/` is now `archive/pyro16/`, with the same `rtl/`, `tb/`, `assembler.py` and `program.*` layout. For example, a full-system simulation of `program.hex`:

```sh
cd archive/pyro16
iverilog -g2012 -s pyro_top_tb -o /tmp/top.vvp tb/pyro_top_tb.sv rtl/*.sv
vvp /tmp/top.vvp          # run from here: program.hex is read from the working directory
```

To try a different program, write it into `program.pyro` and run `python3 assembler.py`, then the simulation above. The tracked `program.hex` belongs to the tracked `program.pyro`, and `scripts/check.sh` checks that they match, so restore both afterwards with `git checkout -- program.pyro program.hex`.

## Contents

| path | what | origin |
|---|---|---|
| `rtl/pyro_top.sv` | top level: PC, instruction memory, datapath | original |
| `rtl/pyro_datapath.sv` | decoder, register file, ALU, data memory, branch logic | original |
| `rtl/instruction_decoder.sv`, `program_counter.sv`, `instruction_memory.sv`, `data_memory.sv` | units | original |
| `rtl/alu.sv`, `rtl/register_file.sv` | ALU and register file **as of 50e3200** | archival copy (see below) |
| `rtl/test.sv` | "Pyro Denemesi 1" hello-world module | original |
| `tb/*.sv` | decoder, register-file, datapath and top-level benches. They print traces and have **no assertions**. | original |
| `assembler.py`, `program.pyro`, `program.hex` | the assembler and the program image it produces (LI 15, LI 10, ADD) | original |
| `examples/examples_branch_loop.pyro` | countdown loop using BEQ and JMP | original |
| `docs/TESTING.md` | original test instructions (Turkish) | original |
| `docs/PROJECT_STATE_pyro16-original.md` | assessment of Pyro-16 written when it was imported, the record of the decision to build Pyro-32 | copy of `PROJECT_STATE.md` at 50e3200 |
| `scripts/test16.sh` | runs the four benches | moved from `pyro32/test16.sh` (6722dc9), unchanged |
| `scripts/check.sh`, `tests/trace_tb.sv`, `tests/coverage.pyro`, `tests/golden/` | self-checking regression | archival additions, 2026-12-17 |

**The two shared modules.** Pyro-32 instantiates `alu` and `register_file` with `WIDTH=32` from the active `rtl/` directory, so those files stay there. This archive keeps the exact 50e3200 versions, making it self-contained and historically exact. Inside the repository, `scripts/check.sh` also runs every Pyro-16 simulation against the active copies and requires identical output. A Pyro-32 change that would alter Pyro-16 behaviour therefore fails the offline suite (`scripts/offline.sh test`, which runs `check.sh`).

## Tests and what they establish

`scripts/check.sh` checks, all verified on 2026-12-17:

1. `assembler.py` reproduces the tracked `program.hex` from `program.pyro`.
2. The four original benches produce exactly their outputs from before archival (`tests/golden/*_tb.out`).
3. Full-system traces of `program.pyro`, the branch-loop example and `tests/coverage.pyro` match `tests/golden/trace_*.out`.
4. `tests/coverage.pyro` ends with `R1=10 R2=42 R3=42 R4=0 R5=65535 R6=7 R7=1 MEM[10]=42`. These values were worked out by hand from the RTL semantics above, not copied from a simulation.
5. In the repository, the active shared modules give identical results.

Historical gaps closed by this archive: the original benches never exercised MUL, DIV, AND, OR, XOR, BNE, LOAD or STORE, and the original assessment noted "BNE and LOAD/STORE remain unverified". `coverage.pyro` now checks all of them, including a backward BNE loop and a STORE→LOAD round trip.

The golden files record behaviour; they do not judge it. If an output changes, the behaviour changed. Regenerate them only on purpose, with `PYRO16_RECORD=1 scripts/check.sh`, and review the diff.

## Known historical limitations

- **6-bit immediates and branch offsets (−32…31), masked silently by the assembler [doc, sim].** The branch example ends with `LI R4, 99` as "proof we left the loop". It actually loads **−29** (65507), as the golden trace records. This behaviour is kept as it is, not fixed.
- **Small address space:** 256 instructions and 256 data words; there is no way to load a 16-bit constant in one instruction.
- **No subroutines** (no call or return, no indirect jump) and **no HALT**; programs run forever and wrap around.
- **No ordered comparisons or shifts.** DIV is unsigned only, and divide by zero gives undefined (`x`) results.
- **Testing:** the original benches have no assertions. `pyro_datapath_tb` leaves the `pc` port unconnected, which is harmless because it never branches.
- **Simulation details:** `$readmemb` depends on the working directory, and Icarus warns that `program.hex` has fewer than 256 words. The warning is harmless.
- **Tooling quirks:** TESTING.md's section 4 example says `cd pyro && vvp …` after already changing into `pyro`; this is a slip in the original. The assembler's file names are fixed, and it has no range checks.
- **Pre-git artifacts.** In the original working copy, ignored files `pyro_sim`, `pyro_full_sim`, `dec_sim`, `rf_sim`, `test` and `rtl/pyro_sim` are compiled Icarus images from 2026-09-09. They were built only from the files archived here. `pyro_sim` and `pyro_full_sim` do not include `data_memory.sv`, so they predate LOAD/STORE. They are generated outputs and were not archived.

## Relationship to Pyro-32

Pyro-32 (`pyro32/`, `emu/`, `sdk/`) replaced Pyro-16 for the Doom port. `docs/PROJECT_STATE_pyro16-original.md` records the reasons: the address space, constants, calls and a C toolchain. What carried over, verified against `pyro32/isa.py` and `pyro32/pyro32.sv`:

- the same eight registers with R0 fixed at zero
- the `alu` and `register_file` modules, widened through the `WIDTH` parameter
- **the first 13 opcodes, in the same order and with the same mnemonics**: LI ADD SUB MUL DIV AND OR XOR JMP BEQ BNE LOAD STORE (then ADDI … CALLR, 34 in all)
- ALU operation selection from the low three opcode bits for the first eight

What changed:

- 32-bit instructions with a 6-bit opcode, 20-bit immediates, LUI for full constants
- byte addressing with byte, halfword and word accesses, and offset addressing
- shifts and compares, signed division
- CALL, JR, CALLR and HALT
- a C compiler and SDK

**The two architectures are not binary- or assembly-compatible.** Pyro-16 programs must be assembled with this `assembler.py`. The Pyro-32 assembler (`sdk/asm.py` on the `sdk` branch) does not accept them.
