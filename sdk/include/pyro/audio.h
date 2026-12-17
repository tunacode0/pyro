/* SPDX-License-Identifier: MIT */
#ifndef PYRO_SDK_AUDIO_H
#define PYRO_SDK_AUDIO_H

#include <pyro/platform.h>

// AUD1 extension. Calling these helpers requires an audio-capable emulator.
#define PYRO_AUDIO_ID       0x200
#define PYRO_AUDIO_CTRL     0x204
#define PYRO_AUDIO_RATE     0x208
#define PYRO_AUDIO_BUF      0x20c
#define PYRO_AUDIO_FRAMES   0x210
#define PYRO_AUDIO_WRITE    0x214
#define PYRO_AUDIO_READ     0x218
#define PYRO_AUDIO_VOLUME   0x21c
#define PYRO_AUDIO_UNDERRUN 0x220
#define PYRO_AUDIO_TIME     0x224
#define PYRO_AUDIO_MAGIC    0x31445541u
#define PYRO_AUDIO_RUN      1u
#define PYRO_AUDIO_RESET    2u
#define PYRO_AUDIO_RATE_MIN 4000
#define PYRO_AUDIO_RATE_MAX 48000
#define PYRO_AUDIO_FRAMES_MAX 65536
#define PYRO_AUDIO_UNITY    256

#ifndef __ASSEMBLER__
typedef struct {
    unsigned *ring;
    unsigned capacity, written;
} pyro_audio_ring;

static inline unsigned pyro_audio_stereo(short left, short right) {
    return (unsigned short)left | ((unsigned)(unsigned short)right << 16);
}

// Reset one device ring while stopped. The ring must be in guest RAM.
static inline int pyro_audio_init(pyro_audio_ring *audio, unsigned *ring,
                                  unsigned capacity, unsigned rate) {
    unsigned addr = (unsigned)ring;
    if (!capacity || (capacity & (capacity-1)) || capacity > PYRO_AUDIO_FRAMES_MAX ||
        rate < PYRO_AUDIO_RATE_MIN || rate > PYRO_AUDIO_RATE_MAX ||
        addr < 256 || (addr & 3) || addr > PYRO_RAM_SIZE-capacity*4) return 0;
    if (pyro_read(PYRO_AUDIO_ID) != PYRO_AUDIO_MAGIC) return 0;
    pyro_write(PYRO_AUDIO_CTRL,0);
    pyro_write(PYRO_AUDIO_CTRL,PYRO_AUDIO_RESET);
    pyro_write(PYRO_AUDIO_RATE,rate);
    pyro_write(PYRO_AUDIO_BUF,addr);
    pyro_write(PYRO_AUDIO_FRAMES,capacity);
    pyro_write(PYRO_AUDIO_VOLUME,PYRO_AUDIO_UNITY);
    audio->ring = ring;
    audio->capacity = capacity;
    audio->written = 0;
    return 1;
}

static inline unsigned pyro_audio_queue(pyro_audio_ring *audio, const unsigned *data,
                                        unsigned count) {
    unsigned free = audio->capacity-(audio->written-pyro_read(PYRO_AUDIO_READ));
    if (count > free) count = free;
    for (unsigned i=0; i<count; ++i)
        audio->ring[(audio->written+i)&(audio->capacity-1)] = data[i];
    audio->written += count;
    if (count) pyro_write(PYRO_AUDIO_WRITE,audio->written);
    return count;
}

static inline void pyro_audio_play(void) { pyro_write(PYRO_AUDIO_CTRL,PYRO_AUDIO_RUN); }
static inline void pyro_audio_stop(void) { pyro_write(PYRO_AUDIO_CTRL,0); }
#endif

#endif
