# Pyro-32 platform ABI v1

`pyro32/include/pyro_platform.h` defines the constants. The engine, runtime and `pyro32/guest.c` are already linked. Claude's host implementation supplies MMIO callbacks in the emulator. There is no host CPU translation.

## Boot and memory

Separate instruction and data buses, byte addresses, little-endian ILP32, aligned word/halfword accesses. R0 is zero. Fixed arguments use R1–R5 low word first. A value that does not fit and all subsequent arguments use the stack. Variadic arguments always use the stack, naturally aligned. R1 returns one word, R2:R1 returns two. R6 is SP, R7 is the return PC. Stack frames are 16-byte aligned. Exit halts with status in R1.

| Bus | Half-open interval | Purpose |
|---|---|---|
| Code | 0–0x00400000 | 4 MiB ROM, reset PC 0 |
| Data | 0–0x00100000 | Static image including BSS, first 256 bytes reserved |
| Data | 0x00100000–0x00e00000 | 13 MiB heap, 16-byte alignment |
| Data | 0x00e00000–0x00f00000 | Descending stack, initial SP 0x00f00000 |
| Data | 0x00f00000–0x01000000 | Framebuffer reservation |
| Data | 0xf0000000–0xf0001000 | MMIO, aligned 32-bit accesses only |

Build with `python3 pyro32/build_engine.py`. Initialize a fresh machine with `pyro_init(&m, PYRO_RAM_SIZE)`. Load `build/doom.hex` using `pyro_load_hex(&m,path,0,0)` and `build/doom.data.hex` using `pyro_load_hex(&m,path,1,0)`. Each line is one 32-bit hex word. Check return codes. `doom.map` lists byte addresses by bus. Reload both images for a cold restart. The stack boundary is a software limit.

## Host callbacks

Register a `pyro_device` via `pyro_map` before execution, base `PYRO_MMIO`, size 4096. The offsets below are relative to that base. Writes use strobes 15. The guest already implements `int main(void)` with argv `pyro -iwad doom1.wad`, calls Create once and Tick repeatedly. Match the following signatures from upstream `doomgeneric.h`.

```c
uint32_t read_reg(pyro_machine *m, void *ctx, uint32_t offset);
void write_reg(pyro_machine *m, void *ctx, uint32_t offset, uint32_t data, unsigned strobes);

void DG_Init(void);
void DG_DrawFrame(void);
void DG_SleepMs(uint32_t ms);
uint32_t DG_GetTicksMs(void);
int DG_GetKey(int *pressed, unsigned char *key);
void DG_SetWindowTitle(const char *title);
```

| Offset | Access | Contract |
|---|---|---|
| 0x00 | W | Console byte in low 8 bits, stdout and stderr share this stream |
| 0x04 | R | Monotonic milliseconds modulo 2^32 |
| 0x08 | W | Sleep milliseconds, or advance virtual time synchronously |
| 0x0c | R | Pop one event. Empty returns 0. Bit 31 valid, bit 8 pressed, low byte Doom key code |
| 0x10 | W | Present framebuffer address 0x00f00000. DG_Init redirects DG_ScreenBuffer here. 640×400, 2560 bytes/row, 0x00RRGGBB |
| 0x14 | W | Guest pointer to NUL-terminated title, copy during callback |
| 0x18 | W | Present a 320×200 framebuffer at the supplied RAM address, 1280 bytes/row, 0x00RRGGBB |

Both present registers take an aligned address. The engine uses 0x00f00000. Pyro converts indexed pixels with the current palette before presenting. SDL only scales the finished image with nearest-neighbor sampling.

## Storage

Write arguments, then CMD. Finish synchronously before the next read of RESULT. Positive handles start at 1. Negative results are minus errno. File offsets and sizes are limited to INT_MAX.

| Offset | Register | Meaning |
|---|---|---|
| 0x100 | CMD W | 1 open read, 2 create/truncate write, 3 close, 4 size, 5 read, 6 write, 7 remove, 8 rename, 9 mkdir |
| 0x104 | PATH W | NUL-terminated guest path for open, remove, rename or mkdir |
| 0x108 | HANDLE W | Open handle for close, size, read or write |
| 0x10c | OFFSET W | Absolute byte offset for read/write |
| 0x110 | BUFFER W | RAM destination for read, source for write, new path for rename |
| 0x114 | COUNT W | Requested bytes |
| 0x118 | RESULT R | Open returns handle, size returns bytes, transfers return actual bytes (0 at EOF), other successes return 0 |

Validate guest ranges and string termination. Mark bytes copied into RAM in `m->ram_init`. Confine paths to the chosen data directory. Expose a user-supplied IWAD as `doom1.wad`. Return errors for unsupported operations. `emu/platform_test.c` is a test fixture with synthetic data. The standalone CLI has no MMIO devices.
