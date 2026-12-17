/* SPDX-License-Identifier: MIT */
/* Pyro SDK: memory map and MMIO registers (docs/PLATFORM_SPEC.md), usable from
 * C and from preprocessed assembly (.S). C gets pyro32/include/pyro_platform.h,
 * including pyro_read and pyro_write; assembly gets the same numbers as plain
 * constants. sdk/tests/asm_check.py keeps the two lists equal. */
#ifndef PYRO_SDK_PLATFORM_H
#define PYRO_SDK_PLATFORM_H

#ifdef __ASSEMBLER__
#define PYRO_ROM_SIZE    0x00400000
#define PYRO_RAM_SIZE    0x01000000
#define PYRO_HEAP_BASE   0x00100000
#define PYRO_HEAP_END    0x00e00000
#define PYRO_STACK_TOP   0x00f00000
#define PYRO_FB_BASE     0x00f00000
#define PYRO_MMIO        0xf0000000
#define PYRO_TX          0x00
#define PYRO_TICKS       0x04
#define PYRO_SLEEP       0x08
#define PYRO_KEY         0x0c
#define PYRO_PRESENT     0x10
#define PYRO_TITLE       0x14
#define PYRO_PRESENT_320 0x18
#define PYRO_STORAGE     0x100
#else
#include <pyro_platform.h>
#endif

#endif
