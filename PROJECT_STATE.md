# Pyro → native DoomGeneric

**Engine compilation milestone.** Pyro-32 runs unmodified DoomGeneric `FixedMul`, `FixedDiv`, `M_ClearBox` and `M_AddToBox` in Icarus RTL simulation. The ISA remains at 34 opcodes. The full game has not been built. Git tag `pyro16-original` preserves the original implementation. Pyro-16 still defaults to 16 bits and shares its parameterized ALU and register file with Pyro-32.

## Reproduce from the repository root

The upstream checkout is local and ignored by Git. On a fresh checkout run

```sh
git clone https://github.com/ozkl/doomgeneric.git external/doomgeneric
git -C external/doomgeneric checkout e257a09527062bfb986b6e5e0780839b6cbd5b71
```

```sh
sh pyro32/test16.sh
python3 pyro32/test.py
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

## Engine compatibility

Run `python3 pyro32/survey.py` for the upstream Makefile SRC_DOOM list excluding the X11 entry point, using Pyro freestanding flags. Counts include data-only and empty units. These are independent compiler passes with external references allowed, **not linked or executed**. Baseline 2/80 → target declarations 4/80 → globals and layout 20/80 → ABI and memory helpers 36/80 → switch, phi and nested addresses 76/80. Floating-point lowering brings compilation to **80/80**. Combined link blocked by 54 symbols (see survey). Clang accepts all sources. Header declarations do not provide libc.

The linker resolves file-local symbols, global data and pointer relocations. Load both the instruction hex and companion `.data.hex` in the testbench. RTL verified two-file static isolation, initialized structs, external BSS and upstream `m_random.c` including wraparound. RTL also verified indirect and variadic calls, stack arguments, narrow values, memcpy/memmove/memset/strlen and upstream d_event.c queue operations. The flow harness covers switch fallthrough, short circuiting, conditional expressions, nested fields and d_mode.c. Large tables can compile independently even if they exceed test RAM.

Floating-point operations use software helper calls with raw IEEE words. RTL verified float-to-double conversion (including a subnormal) and fabs. Seven arithmetic/conversion helpers are compile-only external references. No engine execution claimed. The combined image exceeds both testbench memories.

## Next increments

1. Resolve runtime symbols listed by the survey. Add memory wait states and expand RAM before integrating WAD reads.
2. Implement `DG_Init`, `DG_DrawFrame`, `DG_GetKey`, `DG_GetTicksMs`, `DG_SleepMs` and `DG_SetWindowTitle` over display, input and timer devices. Link the engine without the X11 backend, call `doomgeneric_Create` then `doomgeneric_Tick` repeatedly, and check the first frame and input.
