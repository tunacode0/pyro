/* SPDX-License-Identifier: MIT */
/* Pyro SDK: keyboard events (KEY register). Codes are the platform's v1 set,
 * which is Doom's: ASCII for printable keys and the values below for others.
 * Note that Space arrives as PYRO_KEY_USE (0xa2), not ' '. */
#ifndef PYRO_SDK_INPUT_H
#define PYRO_SDK_INPUT_H

#include <pyro/platform.h>

#define PYRO_KEY_ENTER     13
#define PYRO_KEY_ESCAPE    27
#define PYRO_KEY_TAB       9
#define PYRO_KEY_BACKSPACE 0x7f
#define PYRO_KEY_USE       0xa2        /* Space */
#define PYRO_KEY_FIRE      0xa3        /* Ctrl */
#define PYRO_KEY_LEFT      0xac
#define PYRO_KEY_UP        0xad
#define PYRO_KEY_RIGHT     0xae
#define PYRO_KEY_DOWN      0xaf
#define PYRO_KEY_SHIFT     (0x80 + 0x36)
#define PYRO_KEY_ALT       (0x80 + 0x38)
#define PYRO_KEY_F1        (0x80 + 0x3b) /* F1..F10 are consecutive */
#define PYRO_KEY_F11       (0x80 + 0x57)
#define PYRO_KEY_F12       (0x80 + 0x58)
#define PYRO_KEY_PAUSE     0xff

typedef struct {
    int pressed;                        /* 1 down, 0 up */
    int key;                            /* code above, or lower-case ASCII */
} pyro_key_event;

/* Take the next event; returns 0 when none is queued. */
static int pyro_key_poll(pyro_key_event *event)
{
    unsigned v = pyro_read(PYRO_KEY);
    if (!(v & 0x80000000u))
        return 0;
    event->pressed = (int)(v >> 8 & 1);
    event->key = (int)(v & 0xff);
    return 1;
}

#endif
