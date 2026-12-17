# Native Pyro-32 applications

From the repository root with the offline cache, build all C files in one directory with one `int main(void)`. Local headers and multiple translation units work. Outputs go to `build/apps/O<level>/<directory-name>.*`. The default is O9.

```sh
scripts/offline.sh run make -C emu pyro32-run
scripts/offline.sh run python3 sdk/pyro.py apps/records -O9
emu/pyro32-run --strict-uninit build/apps/O9/records.hex
scripts/offline.sh run python3 apps/app.py --test
scripts/offline.sh run python3 apps/probe.py
```

## SDK results

All ten runs halted successfully with stack, null and uninitialized-read checks. The harness compares stdout and every output file to host Clang -O2 in separate temporary directories. Cycles include startup and output through halt. File operations use synchronous devices, so cycle counts exclude host disk latency.

| App and workload | O0 cycles | O9 cycles | O9 code bytes |
|---|---:|---:|---:|
| records · insertion sort and first-match binary search, 256 keys | 1,768,339 | 486,728 | 10,316 |
| text · whitespace, case, search and overlapping move | 21,919 | 7,278 | 11,684 |
| heap · grow a vector from 4 to 512 elements and verify prefix sums | 117,782 | 44,787 | 11,188 |
| matrix · transpose and multiply 16×16 integers | 473,822 | 213,180 | 10,204 |
| files · write, rename, reopen, seek, short read and EOF | 17,768 | 6,991 | 3,600 |

The probe independently links 50/50 declarations across five headers. Its three-byte realloc reproducer now passes strict memory checks. See the [SDK guide](../sdk/README.md) for supported features and limitations.

## Loading and command line

The [ABI](../docs/PLATFORM_SPEC.md) uses separate fixed-address ROM and RAM images. The host loads paired `.hex` and `.data.hex` at zero. The probe verified launch without a symbol map, status 23 propagation and rejection of missing data or malformed code. Keep this format for RTL tests. For distribution, prefer a single versioned container with ISA/ABI IDs, entry PC, code/data lengths, zero-fill size and checksum. Validate bounds before loading. ELF would also need Pyro-specific machine and relocation definitions.

Start with a host launcher that passes argc/argv and stdin to one fresh guest per command. Today startup calls main directly, the console transmits only and system has no shell. A resident guest shell would need a program replacement service because ordinary data stores cannot load instruction ROM.
