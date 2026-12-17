# Pyro SDK 0.2

Build a C or assembly file, or a directory of sources, from the checkout root.

```sh
python3 sdk/pyro.py doctor
python3 sdk/pyro.py build apps/records
python3 sdk/pyro.py run apps/records -- --strict-uninit
python3 sdk/pyro.py test
```

Set `PYRO_CLANG` or `PYRO_RUNNER` to select executables. Use `PYRO_EMU_BUILD` to point to a separate CMake build. The macOS offline wrapper is optional. See the [developer guide](../docs/SDK_GUIDE.md), [calling convention](../docs/SDK_ABI.md), and [assembler reference](../docs/SDK_ASSEMBLY.md).

Default output is `build/apps/O9/<name>.hex` with matching `.data.hex` and `.map`. Keep both hex files together. The map supports symbolic debugging. Run an existing image with `emu/pyro32-run --debug --strict-uninit build/text.hex`. File writes require a data directory. Repeated `--env NAME=value` options embed guest environment entries in the image. Avoid secrets. The default environment is empty.

## Supported subset

- Freestanding little-endian ILP32 C, static multi-file linkage, globals, arrays, structs, pointers, function pointers, variadic calls, integer operations through 64 bits and selected software float operations. See the [ABI](../docs/PLATFORM_SPEC.md). Use `-O0` for comparison and `-O9` for normal builds. Clang emits IR. Unsupported IR fails compilation.
- [Headers](../pyro32/include) define the API. Heap allocation, byte and string operations, ASCII character classification, decimal conversion, formatted console/file output and seekable files are available. The heap holds 13 MiB including allocator metadata.
- File modes are r, rb, w and wb. Up to 16 files, signed 32-bit positions, synchronous writes. Test `feof` after a short read. Successful seeks clear EOF. `errno` is global and uses guest error numbers. Check a function's failure result before inspecting it.
- `fscanf` supports decimal integers, octal, hex, automatic base, decimal f/e/g, c, s, scansets, n, literal percent, widths and suppression. Use bounds for strings. Decimal fields are limited to 127 characters. No wide characters, hex floats or locale support. `sscanf` handles integer fields only. Output formatting supports dynamic fields, integer formats through long long and binary64 fixed decimal output. Exponential output remains unsupported.
- `sin` and `atan` use native integer CORDIC and binary64 bit patterns. They are approximations without a correctly rounded guarantee. `sin` of infinity sets EDOM. Scalar binary64 arithmetic and comparisons are available. There is no floating-point environment.
- Standard descriptors are 0–2. stdout and stderr share the console. There is no terminal driver, stdin byte source, shell, process model or signal delivery. `isatty` distinguishes ENOTTY from EBADF. stdin reads and non-null `system` requests report ENOSYS. `abort` and failed assertions print diagnostics and halt with status 134.

See [examples and benchmarks](../apps/README.md). The offline suite includes API, application and link regressions. [Extended validation](../emu/validation/README.md) compares the engine with host C.
