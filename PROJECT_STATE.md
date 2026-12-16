# Pyro → native DoomGeneric

**80/80 engine translation units compile independently.** The full link is blocked only by the seven guest platform entries. Only test harnesses have run on Pyro-32 RTL. The ISA remains at 34 opcodes. Git tag `pyro16-original` preserves Pyro-16.

## Compiler compatibility

- `pyro32/survey.py` reads SRC_DOOM from the pinned Makefile, excluding only doomgeneric_xlib.c. Counts include empty and data-only units. Pyro uses freestanding flags. Baseline 2 → target headers 4 → globals and layout 20 → ABI and memory helpers 36 → switch, phi and nested addresses 76 → software float lowering 80.
- The combined link check reports 988,496 bytes of instructions and 408,132 bytes of static data before missing dependencies. Both exceed the 64 KiB test memories. The linker resolves local symbols and pointer relocations. Successful builds emit code and a companion `.data.hex`.
- RTL harnesses exercise unmodified m_bbox.c, m_fixed.c, m_random.c, d_event.c, d_mode.c and m_argv.c. Tests cover multi-file linkage, structs, indirect and variadic calls, stack arguments, branching, memory and ASCII functions. Only float-to-double conversion and fabs have executed among the software float helpers. Seven other helpers have compile-only coverage.
- Compiler limits include Clang-specific text IR, naturally aligned memory accesses and a compact test profile with initial SP 65536. Compilation alone does not validate packed accesses, stack usage or execution of other engine paths.

## Reproduce from the repository root

The upstream checkout is local and ignored by Git. On a fresh checkout run

```sh
git clone https://github.com/ozkl/doomgeneric.git external/doomgeneric
git -C external/doomgeneric checkout e257a09527062bfb986b6e5e0780839b6cbd5b71
```

```sh
sh pyro32/test16.sh
python3 pyro32/test.py
python3 pyro32/survey.py
dg=external/doomgeneric/doomgeneric
python3 pyro32/cc.py -I "$dg" pyro32/tests/fixed.c "$dg/m_fixed.c" -o /tmp/fixed.hex
```

- All four legacy benches ran with expected printed traces. They lack assertions. Pyro-16 still masks signed six-bit immediates (`LI 99` becomes −29).
- Pyro-32 self-checks cover all 34 opcodes and five fault cases. C results were −370010 (arithmetic), −47 (narrow memory), 873 (loops and recursion) and 42 (all four upstream bounding-box extrema verified).
- The fixed-point harness passed 15 checks (44,206 cycles), including rounding, saturation and zero divisors. A second harness checks wide operations against Python integers and expects a CPU fault for unguarded wide division by zero. Upstream `abs(INT_MIN)` is undefined in C. Avoid assuming portable results for that input.
- Tested with Python 3.14, Apple Clang 21 and Icarus. `pyro32/cc.py` uses Clang's wasm32 **data layout only** for little-endian ILP32 LLVM IR at -O0. The Python backend resolves labels and emits native Pyro hex directly. No WebAssembly binary or guest CPU runs. The text parser depends on Clang's IR syntax.

## Design and source findings

- Pyro-16's separate 512-byte memories and seven writable registers make wide pointers and multiword arithmetic expensive. Pyro-32 keeps the single-cycle design, R0 zero, three read ports and opcode numbers 0–12. New encoding in `pyro32/isa.py` and `pyro32/pyro32.sv` uses 6-bit opcode, 3-bit registers and signed 20-bit offsets. PC and data addresses count bytes. Branches count words from PC+4. Direct jumps use 26-bit word targets. Images are incompatible with Pyro-16.
- Fixed arguments use R1–R5 low word first, then the stack. Variadic arguments use the stack with natural alignment. R1 returns scalars and R2:R1 returns i64. R6 is the descending stack pointer, R7 holds the return PC. Frames save R7 and spill temporaries. The testbench provides separate 64 KiB code and data memories, combinational reads and aligned little-endian accesses. Faults stop execution. No board timing verified.
- Upstream `i_system.c` defaults to a 6 MiB zone. `doomgeneric.c` allocates another 640 × 400 × 4 bytes by default. Budget 16 MiB of RAM initially, then measure stack, heap and static data separately. Stream the WAD via seek/read (`w_file_stdc.c`).
- `m_fixed.c` uses signed 16.16 values with 64-bit multiply, shift and division. `p_setup.c` decodes packed map fields. `w_file.c` calls through function pointers. `m_config.c` uses float conversion. Plan for software helpers, libc, allocation, strings, formatted I/O and file services. No specific host ISA required.

## Wide arithmetic

`pyro32/wide.py` lowers add/sub with carry or borrow, MUL/MULH cross-products, bitwise operations, shifts and comparisons on register pairs. `cc.py` handles i64 memory, casts, select, calls and returns. It links `runtime.c` on demand for signed/unsigned division and remainder. The 64-step loop is slow at -O0. SSA spills reserve eight bytes per value. Headers in `pyro32/include` cover only this subset. The compiler provides a leaf `abs` helper.

## Next increments

1. Use the survey's unresolved list to prioritize allocation, formatted and file I/O, and the remaining software float helpers. Declarations alone do not provide libc.
2. Set the memory map and initial SP for larger images. Check packed loads and stores, then link against the separately developed entry point and six DG platform hooks.

## Emulator integration

Merged f532cdf. Run `python3 emu/difftest.py` for the device checks and 445 RTL comparisons including initialized globals and the extended ABI. The original link gap was 29 runtime symbols, seven floating-point helpers and seven platform entries (main plus six DG hooks).

Full profile `--full` uses 4 MiB code, 16 MiB RAM and a 13 MiB coalescing heap. Run `python3 pyro32/full_test.py` for RTL and emulator checks of relocated globals, BSS beyond 64 KiB, stack location, allocation and reuse.

The target runtime implements engine integer formats, fixed decimal output and parsing, synchronous stream I/O, and exit via HALT. It has no host shell. Full tests include truncation, sscanf and decimal conversions.
