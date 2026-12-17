# Pyro-32 assembly language (pyro-as, SDK 0.1)

`sdk/asm.py` is the Pyro-32 assembler and disassembler. Its instruction syntax is the same as the emulator's disassembly (`emu/debug.c`), so a trace or a `pyro.py disasm` listing assembles back into the same words. It adds labels, directives and a few pseudo-instructions on top. The top-level `assembler.py` targets the old 16-bit Pyro-16 and has nothing to do with this one.

It can be used in two ways:

- **Inside an application:** `.s` and `.S` files next to the `.c` files, or listed on the command line, are assembled into the same image as the C code. They link with it under `docs/SDK_ABI.md`.
- **Standalone:** `pyro.py as FILE.s -o OUT.hex` builds a bare image with no C runtime. Execution starts at the first instruction, at address 0.

## Source format

```
label:  mnemonic operand, operand, operand   ; comment
```

- **Comments:** `;` or `//` start a comment that runs to the end of the line. A line that begins with `#` is ignored; the preprocessor writes its line markers that way.
- **Mnemonics and registers** are not case-sensitive. The registers are `r0`–`r7`, plus the aliases `zero` (r0), `sp` (r6) and `lr` (r7).
- **Labels** match `[A-Za-z_.$][A-Za-z0-9_.$]*:`. A line can hold more than one label.
- **Numbers:** decimal, `0x…`, `0b…`, `0o…`, and character literals such as `'A'` or `'\n'`. C suffixes such as `u`, `l` and `ul` are ignored. A leading `0` does **not** mean octal; `010` is an error.
- **Expressions:** `+ - * / % << >> & | ^ ~`, unary minus and parentheses, over numbers and `.equ` constants. `/` and `%` truncate toward zero, as in C. Expressions cannot contain labels, except as `symbol±constant` operands where a symbol is allowed.

## Instructions

These are the 34 machine instructions, in the format the disassembler prints:

| form | instructions | meaning |
|---|---|---|
| `op rd, ra, rb` | `add sub mul mulh div sdiv rem srem and or xor shl shr sar slt sltu` | `rd = ra op rb` (`mulh` gives the high word of the signed product; `div`/`rem` are unsigned) |
| `addi rd, ra, imm` | | `rd = ra + imm` |
| `li rd, value` | | see below |
| `lui rd, imm` | | `rd = imm << 12`, with imm in 0…0xfffff or −524288…524287 |
| `load/lb/lbu/lh/lhu rd, imm(ra)` | | load from `ra + imm` |
| `store/sb/sh rd, imm(ra)` | | store `rd` at `ra + imm`; `(ra)` alone means an offset of 0 |
| `beq/bne rd, ra, target` | | branch if `rd ==`/`!= ra`; within ±2 MiB |
| `jmp target`, `call target` | | absolute jump; `call` sets `lr` |
| `jr ra`, `callr ra` | | jump to, or call, the address in a register |
| `halt rd` | | stop; `rd` becomes the exit status |

- **Immediates:** a signed 20-bit range, −524288…524287. Out-of-range values are an error; nothing is truncated silently.
- **`li rd, value`** accepts any 32-bit value, signed or unsigned. Values that fit in 20 bits become one `LI`; other values become `LUI` + `ADDI`. `li r1, 0xfffff800` is a single `LI -2048`.
- **Branch and jump targets** can be a label, `label±constant`, or an absolute address. A bare 8-digit hex token such as `00000040` is read as hex because that is how the disassembler prints targets. A label made of exactly 8 hex digits is therefore unusable as a target.

## Pseudo-instructions

| pseudo | expands to |
|---|---|
| `la rd, symbol[±k]` | `LUI` + `ADDI` with the linked address (code or data) |
| `mov rd, ra` | `addi rd, ra, 0` |
| `neg rd, ra` | `sub rd, zero, ra` |
| `nop` | `add r0, r0, r0` |
| `ret` | `jr lr` |
| `j target`, `b target` | `jmp target` |
| `beqz r, target`, `bnez r, target` | `beq/bne r, zero, target` |
| `enter N` | `addi sp, sp, -N`; `store lr, 0(sp)` (the C compiler's prologue) |
| `leave N` | `load lr, 0(sp)`; `addi sp, sp, N`; `jr lr` |

`N` must be a positive multiple of 16 so that `sp` stays 16-byte aligned. After `enter N`, the frame bytes from `4(sp)` to `N-1(sp)` are free for locals, and incoming stack arguments start at `N(sp)`.

## Directives

| directive | effect |
|---|---|
| `.text` | switch to code (the default) |
| `.data`, `.rodata`, `.bss` | switch to static data, aligned to 4. All three go to the same RAM section; `.rodata` is not write-protected and `.bss` is stored as explicit zeros. |
| `.global a, b` / `.globl` | export labels so that C and other files can see them |
| `.equ NAME, expr` / `.set` | assembly-time constant (not a symbol) |
| `.align N` | pad data to N bytes, where N is a power of two. In `.text`, only N ≤ 4 is accepted, which is always true. |
| `.word x, …` | 32-bit words. In `.data`, a `symbol[±k]` operand becomes a pointer the linker relocates. In `.text`, constant words are emitted inline. |
| `.half x, …` / `.short` | 16-bit values in data; they must be 2-aligned |
| `.byte x, …` | bytes |
| `.ascii "s"`, `.asciz "s"` / `.string` | strings with C escapes; `.asciz` appends a NUL |
| `.space n[, fill]` / `.zero` / `.skip` | n bytes |

- `.word` in data must be 4-aligned. Add `.align 4` after byte data if needed.
- Labels in `.data` are data objects. Labels in `.text` are code addresses.

## Symbols and scope

- Every label not named in `.global` is **local to its file**. The assembler renames it internally, so two `.s` files, or a `.s` file and a C file, can both define `.loop`, `helper` or `buffer` without a clash.
- Undefined names, such as `printf`, `memcpy` or a C global, are resolved at link time against C and the runtime. An undefined symbol is reported by name when the image is linked.
- `pyro.py as` assembles one file in *raw* mode, where names are not renamed and `.global` makes no difference.

## Preprocessed assembly (`.S`)

`.S` files go through `clang -E -x assembler-with-cpp` before assembly, with `-I` for `sdk/include` and `pyro32/include` (plus `-I` and `-D` from `pyro.py as`). `__ASSEMBLER__` is defined during this step, so `<pyro/platform.h>` gives plain constants:

```
#include <pyro/platform.h>
        .global beep_tx
beep_tx:                        ; void beep_tx(int c): write c to the console
        li    r2, PYRO_MMIO + PYRO_TX
        store r1, 0(r2)
        ret
```

Plain `.s` files are not preprocessed.

## Diagnostics

Errors stop the build and print as `file:line: reason`, for example `crc.s:12: immediate 600000 outside -524288..524287`. The checked errors include:

- wrong operand counts
- unknown registers, instructions and directives
- immediates out of range
- duplicate symbols
- instructions outside `.text`
- misaligned `.word` or `.half`
- invalid `enter`/`leave` sizes
- non-constant expressions
- division by zero in an expression
- branch targets out of range
- undefined symbols at link time

## Disassembler

`pyro.py disasm APP.hex` prints a listing with symbol labels and `<symbol>` call targets, using `APP.map` when it exists:

```
  00000008: 74000004  CALL 00000010  <main>
  0000000c: 7c800000  HALT r1
main:
  00000010: 376ffff0  ADDI r6, r6, -16
  00000014: 33e00000  STORE r7, 0(r6)
  00000018: 00800100  LI r1, 256
  0000001c: 74000336  CALL 00000cd8  <printf>
...
```

The text of every word comes from `asm.disasm()`, which is tested to be identical to `emu/debug.c` on 20,000 random words. Assembling the disassembly of any canonical word gives the same word back. A word is canonical when the fields its instruction does not use are zero.

## Example: an assembly function called from C

```c
/* main.c */
unsigned crc32_asm(const unsigned char *data, unsigned length);
```

```
; crc32.s: r1 = data, r2 = length; result in r1
        .global crc32_asm
crc32_asm:
        enter 16                    ; saves lr, so r7 is free as a scratch register
        li    r3, -1
.next:  beqz  r2, .end
        ...
.end:   li    r4, -1
        xor   r1, r3, r4
        leave 16
```

The complete programs are in `sdk/examples/mixed/`, `sdk/examples/asm_hello/` (where `main` itself is in assembly) and `sdk/tests/interop/`. `sdk/tests/interop/` uses callbacks, 64-bit values, stack arguments and calls to `printf`.
