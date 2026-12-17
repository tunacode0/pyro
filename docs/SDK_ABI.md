# Pyro-32 ABI (SDK 0.2)

The SDK 0.2 ABI follows the compiler's wasm32 scalar lowering and Pyro register convention. Mixed C and assembly tests run at O0 and O9. The machine and the existing ISA are described in [PLATFORM_SPEC.md](PLATFORM_SPEC.md).

ABI identifier (written to the image manifest): `pyro32-platform-v1`.

## Data types

ILP32, little-endian, two's complement.

| C type | size | align | notes |
|---|---|---|---|
| `char`, `signed char`, `unsigned char`, `_Bool` | 1 | 1 | `char` is signed |
| `short` | 2 | 2 | |
| `int`, `long`, pointers, `size_t`, `float` | 4 | 4 | |
| `long long`, `double` | 8 | 8 | low word at the lower address |
| `long double` | 16 | 16 | IEEE binary128 (clang wasm32); not supported by the compiler, avoid |

Halfword and word accesses must be naturally aligned, or the CPU faults (`docs/PLATFORM_SPEC.md`). Structures follow the clang wasm32 layout, which is the same as the usual ILP32 rules.

## Registers

| reg | alias | role | preserved across a call |
|---|---|---|---|
| r0 | `zero` | always reads 0; writes are discarded | — |
| r1 | | argument 1, return value (low word) | no |
| r2 | | argument 2, return value (high word) | no |
| r3–r5 | | arguments 3–5 | no |
| r6 | `sp` | stack pointer | **yes** ✔ |
| r7 | `lr` | link register (written by `call`/`callr`) | no |

There are no callee-saved registers apart from `sp`. A caller that needs a value after a call keeps it in its own frame; compiled C always does this. A callee may therefore use r1–r5 and r7 freely, as long as it restores `sp` and returns to the address that was in `lr` on entry. If it uses r7, it must save `lr` first; `enter` does that.

## Calling convention

**Calls.** `call f` and `callr rX` put the return address in r7. A function returns with `jr r7` (the `ret` pseudo-instruction).

**Fixed arguments** are assigned left to right:

1. A 4-byte argument (int, pointer, float, char and short widened to a word) takes the next free register, from r1 up to r5. ✔
2. An 8-byte argument (`long long`, `double`) takes a register pair `rN` (low word) and `rN+1` (high word), but only if `rN+1 ≤ r5`. ✔
3. As soon as one argument does not fit in the registers, it **and every argument after it** go on the stack, even any that would still fit in a register. ✔ For example, `f(int a, int b, int c, int d, long long e, int g)` puts a–d in r1–r4 and both `e` and `g` on the stack. r5 stays unused.

**Upper bits.** For `char` and `short` arguments and return values, the upper bits are unspecified. Code that needs the extended value must sign- or zero-extend it itself; compiled C does.

**Stack arguments.** The caller allocates an outgoing area, rounds its size up to a multiple of 16, lowers `sp` by that size just before the call, and raises it again right after. ✔ At entry to the callee, the first stack argument is at `0(sp)`. Later arguments follow in order at increasing addresses, each 4-aligned; 8-byte arguments are 8-aligned. The callee may read this area but must not keep pointers into it after it returns.

**Variadic arguments** (the `...` part) are always passed on the stack, never in registers. They are laid out as in the previous paragraph, starting at the first stack offset left after the fixed arguments. ✔ The fixed arguments of a variadic function follow the normal rules: `printf`'s format is in r1. `va_list` is a pointer into this area. A C example:

```
printf("%d %lld", 1, 2LL)   r1 = fmt; 0(sp) = 1; 8(sp) = 2 (low), 12(sp) = 0 (high)
```

**Return values.** A 4-byte value is returned in r1; an 8-byte value in r2:r1 (high:low). ✔ `void` functions leave r1 unspecified. `main`'s return value becomes the program's exit status (`HALT r1`).

**Aggregates.** Clang can lower a wrapper around one scalar as that scalar. Otherwise an aggregate by-value parameter occupies one pointer slot. The callee copies from that pointer into its own frame before the body. Assembly callees must preserve the source object. An indirect aggregate result uses a hidden destination pointer as the first fixed argument (r1), shifting user arguments by one. The caller supplies storage. The callee writes the result there and returns via r7. The caller does not read a result from r1:r2. When calling compiled C from assembly, retain the argument storage until return.

## Stack and frames

- The stack grows down from `PYRO_STACK_TOP` (`0x00f00000`). Programs built by the SDK use the full platform memory map, which leaves 1 MiB below `PYRO_STACK_TOP` before `PYRO_HEAP_END`. Nothing checks for stack overflow.
- `sp` is 16-byte aligned at every call boundary. ✔
- A compiled C function has one fixed frame:

```
        addi  sp, sp, -FRAME      ; FRAME is a multiple of 16
        store lr, 0(sp)           ; saved return address
        ...                       ; locals and spill slots at 4(sp) .. FRAME-1(sp)
        load  lr, 0(sp)
        addi  sp, sp, FRAME
        jr    lr
```

  Incoming stack arguments are then at `FRAME+0(sp)` and up. Assembly writes the same frame with `enter FRAME` and `leave FRAME` (`docs/SDK_ASSEMBLY.md`). A leaf function that never touches r7 or the stack needs no frame at all.
- There is no frame pointer and no unwind information. Debuggers and the emulator's `--debug` backtrace symbolize program counters through the `.map` file.
- `alloca` and local variables aligned to more than 16 bytes are not supported by the compiler.

## Program startup and exit

Code built with `pyro.py build` begins at address 0 with a three-instruction stub:

```
        li/lui+addi  sp, PYRO_STACK_TOP
        call  main
        halt  r1
```

- `main` takes no arguments; `int main(void)` is the only supported form. Reaching the end of `main` stops the CPU with r1 as the exit status, which the emulator returns as its process status.
- `exit(n)` halts at once with status `n`: no `atexit` handlers run. Console output is written to the TX register as it is produced, so it is not lost.
- `.data` memory is loaded from `.data.hex` before the first instruction runs. Reading RAM that was never written is undefined behaviour: the emulator warns, and with `--strict-uninit` it stops (the SDK tests always pass it; add it with `pyro.py run APP -- --strict-uninit`). Static data with no initializer is explicitly zeroed in `.data.hex`.
- `pyro.py as` builds a **standalone** image instead. Its entry is the first instruction of the file at address 0, and it has no stub, no C runtime and no `sp` setup. The program sets `sp` itself.

## Symbols and linking

- C external symbols keep their C names, with no leading underscore. Assembly refers to `printf`, `memcpy` or a C global `c_value` by those names. ✔
- C `static` names and assembly labels not declared `.global` are private to their translation unit. Two files can each use `.loop` or a local `helper` without clashing. ✔
- `.global` labels in assembly are visible to C as functions (code labels) or objects (labels in `.data`). ✔
- Runtime and libc units are linked on demand when a symbol is still unresolved. An assembly call to `printf` pulls in the formatter just as a C call does. ✔
- Taking the address of code (`.word func`, or a C function pointer) gives a byte address in ROM that `callr` can use. ✔

## Images

`pyro.py build` writes the following files:

| file | content |
|---|---|
| `NAME.hex` | ROM: one 32-bit word per line, address 0 first |
| `NAME.data.hex` | initial RAM image of the static data, one word per line |
| `NAME.map` | `code ADDRESS NAME` / `data ADDRESS NAME` lines |
| `NAME.manifest.json` | `format: pyro-image-1`, `sdk`, `abi`, `isa`, `entry`, sizes, SHA-256 of code and data, `extensions: []`, `sources`, optimization level, toolchain fingerprint |

A given source tree and toolchain always produce byte-identical images and manifests. `sdk/tests/asm_check.py` checks this. Static data is placed between 0 and 1 MiB; the first 256 bytes are reserved so that a null pointer never aliases an object.

## Stability

- Within `pyro32-platform-v1` the rules above do not change. Anything that does change them (for example, adding callee-saved registers or register-passed varargs) gets a new ABI identifier.
- SDK 0.2 defines the aggregate rules above for types that Clang lowers using byval and sret.
