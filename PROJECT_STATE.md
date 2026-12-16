# Pyro → native DoomGeneric

**First milestone reached.** A custom Pyro-32 core runs C in Icarus RTL simulation, including unmodified DoomGeneric `M_ClearBox` and `M_AddToBox`. The full game has not been built. Git tag `pyro16-original` preserves the original implementation. Pyro-16 still defaults to 16 bits and shares its parameterized ALU and register file with Pyro-32.

## Reproduce from the repository root

The upstream checkout is local and ignored by Git. On a fresh checkout run

```sh
git clone https://github.com/ozkl/doomgeneric.git external/doomgeneric
git -C external/doomgeneric checkout e257a09527062bfb986b6e5e0780839b6cbd5b71
```

```sh
sh pyro32/test16.sh
python3 pyro32/test.py
python3 pyro32/cc.py pyro32/tests/calls.c -o /tmp/calls.hex
```

- All four legacy benches ran with expected printed traces. They lack assertions. Pyro-16 still masks signed six-bit immediates (`LI 99` becomes −29).
- Pyro-32 self-checks cover all 34 opcodes and five fault cases. C results were −370010 (arithmetic), −47 (narrow memory), 873 (loops and recursion) and 42 (all four upstream bounding-box extrema verified).
- Tested with Python 3.14, Apple Clang 21 and Icarus. `pyro32/cc.py` uses Clang's wasm32 **data layout only** for little-endian ILP32 LLVM IR at -O0. The Python backend resolves labels and emits native Pyro hex directly. No WebAssembly binary or guest CPU runs. The text parser depends on Clang's IR syntax.

## Design and source findings

- Pyro-16's separate 512-byte memories and seven writable registers make wide pointers and multiword arithmetic expensive. Pyro-32 keeps the single-cycle design, R0 zero, three read ports and opcode numbers 0–12. New encoding in `pyro32/isa.py` and `pyro32/pyro32.sv` uses 6-bit opcode, 3-bit registers and signed 20-bit offsets. PC and data addresses count bytes. Branches count words from PC+4. Direct jumps use 26-bit word targets. Images are incompatible with Pyro-16.
- R1–R3 pass arguments, R1 returns values, R6 is the descending stack pointer, R7 holds the return PC. Frames save R7 and spill temporaries. The testbench provides separate 64 KiB code and data memories, combinational reads and aligned little-endian accesses. Faults stop execution. No board timing verified.
- Upstream `i_system.c` defaults to a 6 MiB zone. `doomgeneric.c` allocates another 640 × 400 × 4 bytes by default. Budget 16 MiB of RAM initially, then measure stack, heap and static data separately. Stream the WAD via seek/read (`w_file_stdc.c`).
- `m_fixed.c` uses signed 16.16 values with 64-bit multiply, shift and division. `p_setup.c` decodes packed map fields. `w_file.c` calls through function pointers. `m_config.c` uses float conversion. Plan for software helpers, libc, allocation, strings, formatted I/O and file services. No specific host ISA required.

## Next increments

1. Compile upstream `m_fixed.c` with minimal target headers. Lower wide products via MUL/MULH and add signed wide division helpers. Test signs, overflow saturation and zero divisors.
2. Extend the current scalar/pointer/array C subset with globals, data images, structs, indirect calls, more arguments, switch and runtime support. Add memory wait states and expand RAM before integrating WAD reads.
3. Implement `DG_Init`, `DG_DrawFrame`, `DG_GetKey`, `DG_GetTicksMs`, `DG_SleepMs` and `DG_SetWindowTitle` over display, input and timer devices. Link the engine without the X11 backend, call `doomgeneric_Create` then `doomgeneric_Tick` repeatedly, and check the first frame and input.
