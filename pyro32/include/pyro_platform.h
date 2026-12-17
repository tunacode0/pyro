/* SPDX-License-Identifier: MIT */
#ifndef PYRO_PLATFORM_H
#define PYRO_PLATFORM_H
#define PYRO_ROM_SIZE   0x00400000u
#define PYRO_RAM_SIZE   0x01000000u
#define PYRO_HEAP_BASE  0x00100000u
#define PYRO_HEAP_END   0x00e00000u
#define PYRO_STACK_TOP  0x00f00000u
#define PYRO_FB_BASE    0x00f00000u
#define PYRO_MMIO       0xf0000000u
#define PYRO_TX         0x00
#define PYRO_TICKS      0x04
#define PYRO_SLEEP      0x08
#define PYRO_KEY        0x0c
#define PYRO_PRESENT    0x10
#define PYRO_TITLE      0x14
#define PYRO_PRESENT_320 0x18
#define PYRO_STORAGE    0x100
#define PYRO_CMD        0x100
#define PYRO_PATH       0x104
#define PYRO_HANDLE     0x108
#define PYRO_OFFSET     0x10c
#define PYRO_BUFFER     0x110
#define PYRO_COUNT      0x114
#define PYRO_RESULT     0x118
#define PYRO_OPEN_R     1
#define PYRO_OPEN_W     2
#define PYRO_CLOSE      3
#define PYRO_SIZE       4
#define PYRO_READ       5
#define PYRO_WRITE      6
#define PYRO_REMOVE     7
#define PYRO_RENAME     8
#define PYRO_MKDIR      9

// Guest-only functions emitted by the linker. Offsets are relative to PYRO_MMIO.
unsigned pyro_read(unsigned offset);
void pyro_write(unsigned offset, unsigned value);
#endif
