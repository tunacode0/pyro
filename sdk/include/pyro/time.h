/* SPDX-License-Identifier: MIT */
/* Pyro SDK: milliseconds and sleeping (TICKS and SLEEP registers). In
 * deterministic emulator runs time is virtual: cycles at 100 MHz plus sleeps. */
#ifndef PYRO_SDK_TIME_H
#define PYRO_SDK_TIME_H

#include <pyro/platform.h>

/* Monotonic milliseconds, modulo 2^32. */
static unsigned pyro_ticks_ms(void) { return pyro_read(PYRO_TICKS); }

/* Sleep, or advance virtual time, by ms milliseconds. */
static void pyro_sleep_ms(unsigned ms) { pyro_write(PYRO_SLEEP, ms); }

#endif
