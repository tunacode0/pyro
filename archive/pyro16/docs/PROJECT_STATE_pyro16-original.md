# Pyro CPU — native DoomGeneric readiness

**Recommendation — preserve Pyro-16 as a tested reference and build a 32-bit Pyro core.** A 16-bit implementation could use register pairs for [Doom’s 16.16 arithmetic](https://github.com/ozkl/doomgeneric/blob/master/doomgeneric/m_fixed.h), but it would still need wider addresses, new control flow and a C toolchain. With only seven writable registers, multiword operations would add register pressure. The [default framebuffer](https://github.com/ozkl/doomgeneric/blob/master/doomgeneric/doomgeneric.h) alone takes 1,024,000 bytes (640 × 400 × 4). Widening the ALU alone leaves the main memory limit intact.

## Current implementation

- Single-cycle SystemVerilog core with 16-bit instructions and data, eight registers (R0 fixed at zero), an 8-bit PC and separate 256-word instruction and data memories (512 bytes each). Data addresses use only the low eight bits.
- Python two-pass assembler with labels and binary-text `program.hex` output. All 13 instructions have RTL support — LI, ADD, SUB, MUL (low half), unsigned DIV, AND, OR, XOR, absolute JMP, PC-relative BEQ/BNE and word LOAD/STORE.

## Verification

All four Icarus benches compiled and ran. Decoder, register file, datapath and top-level traces matched the examples, including ADD = 25 in the assembled program. Reassembly reproduced `program.hex`. The short image triggers a harmless warning about unused ROM words. Benches print traces without assertions. BNE and LOAD/STORE remain unverified.

The branch example counted down to zero, then loaded **−29 instead of 99**. The assembler silently masks LI values and branch offsets to six signed bits (−32…31).

## Next steps

1. Add self-checking regressions for branches, memory and arithmetic boundaries. Reject out-of-range operands and correct the loop example.
2. Choose the ISA before rewriting RTL. If compatibility is open, implement RV32IM on custom Pyro hardware to reuse GCC/LLVM. Keeping a unique ISA requires a compiler backend and ABI. Plan for 32-bit pointers, byte-addressable multi-MiB memory, byte/halfword/word accesses, shifts, signed and unsigned comparisons, full constants, calls and indirect returns.
3. Boot a compiled C test in RTL with startup code, linker script, stack, heap and runtime helpers. Verify fixed-point math and WAD reads.
4. Map display, timer and keyboard I/O. Implement the [DoomGeneric platform hooks](https://github.com/ozkl/doomgeneric/blob/master/doomgeneric/doomgeneric.h), then validate a first frame and input with the engine executing on Pyro.
