/* SPDX-License-Identifier: MIT */
/* Pyro SDK: presenting frames. Pixels are 32-bit 0x00RRGGBB in guest RAM;
 * presenting copies nothing until the host draws, so keep the buffer intact
 * until the next present. 8-bit images are expanded through a palette by the
 * guest (there is no indexed hardware mode). */
#ifndef PYRO_SDK_VIDEO_H
#define PYRO_SDK_VIDEO_H

#include <pyro/platform.h>

#define PYRO_SCREEN_W 320               /* PRESENT_320 */
#define PYRO_SCREEN_H 200
#define PYRO_WIDE_W   640               /* PRESENT at the framebuffer reservation */
#define PYRO_WIDE_H   400

#define PYRO_RGB(r, g, b) ((unsigned)(r) << 16 | (unsigned)(g) << 8 | (unsigned)(b))

/* The 1 MiB reservation at 0x00f00000: room for one 640x400 or 320x200 frame. */
static unsigned *pyro_framebuffer(void) { return (unsigned *)PYRO_FB_BASE; }

/* Show a 320x200 frame from any 4-byte aligned RAM buffer. */
static void pyro_present(const unsigned *pixels) { pyro_write(PYRO_PRESENT_320, (unsigned)pixels); }

/* Show a 640x400 frame. */
static void pyro_present_wide(const unsigned *pixels) { pyro_write(PYRO_PRESENT, (unsigned)pixels); }

/* Window title; the host copies the string during the call. */
static void pyro_set_title(const char *title) { pyro_write(PYRO_TITLE, (unsigned)title); }

/* out[i] = palette[in[i]] for n pixels. */
static void pyro_palette_expand(unsigned *out, const unsigned char *in, const unsigned *palette, unsigned n)
{
    for (unsigned i = 0; i < n; i++)
        out[i] = palette[in[i]];
}

#endif
