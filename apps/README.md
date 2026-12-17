# Native Pyro-32 applications

From the repository root with the offline cache, build all C files in one directory with one `int main(void)`. Local headers and multiple translation units work. Outputs go to `build/apps/O<level>/<directory-name>.*`. The default is O9.

```sh
scripts/offline.sh run make -C emu pyro32-run
scripts/offline.sh run python3 apps/app.py --build apps/records -O9
emu/pyro32-run --strict-uninit build/apps/O9/records.hex
scripts/offline.sh run python3 apps/app.py --test
scripts/offline.sh run python3 apps/probe.py
```

## Results from 4df3cfd

All ten runs halted successfully with stack, null and uninitialized-read checks. The harness compares stdout and every output file to host Clang -O2 in separate temporary directories. Cycles include startup and output through halt. File operations use synchronous devices, so cycle counts exclude host disk latency.

| App and workload | O0 cycles | O9 cycles | O9 code bytes |
|---|---:|---:|---:|
| records · insertion sort and first-match binary search, 256 keys | 1,767,382 | 486,332 | 9,368 |
| text · whitespace, case, search and overlapping move | 21,194 | 6,978 | 10,452 |
| heap · grow a vector from 4 to 512 elements and verify prefix sums | 116,857 | 44,470 | 10,156 |
| matrix · transpose and multiply 16×16 integers | 472,952 | 212,820 | 9,256 |
| files · write, rename, reopen, seek, short read and EOF | 17,585 | 6,968 | 2,724 |

## Runtime gaps

The probe links individual function addresses at O9. **40/50** declarations linked across five local headers. This measures symbol availability only.

| Header | Linked | Missing exports |
|---|---:|---|
| stdio | 17/20 | feof, fileno, fscanf |
| stdlib | 9/11 | abort, getenv |
| string | 11/12 | memcmp |
| ctype | 2/4 | tolower, isprint |
| math | 1/3 | atan, sin |

**Audit reproducer** — `apps/probe.py` grows three initialized bytes to 64. The allocator copies 16 bytes including padding. Normal mode preserves the payload with four unwritten-read warnings. Strict mode stops in memcpy at cycle 222. The probe recognizes this known diagnostic. Track requested allocation size separately from block capacity.

Next prioritize memcmp, qsort/bsearch, stdin, line input and stream error/EOF state. There are 16 file slots. Use read or truncate/write modes. Pass a disposable `--data-dir` for writable storage. The files demo creates record.tmp and record.bin.

## Loading and command line

The [ABI](../docs/PLATFORM_SPEC.md) uses separate fixed-address ROM and RAM images. The host loads paired `.hex` and `.data.hex` at zero. The probe verified launch without a symbol map, status 23 propagation and rejection of missing data or malformed code. Keep this format for RTL tests. For distribution, prefer a single versioned container with ISA/ABI IDs, entry PC, code/data lengths, zero-fill size and checksum. Validate bounds before loading. ELF would also need Pyro-specific machine and relocation definitions.

Start with a host launcher that passes argc/argv and stdin to one fresh guest per command. Today startup calls main directly, the console transmits only and system has no shell. A resident guest shell would need a program replacement service because ordinary data stores cannot load instruction ROM.
