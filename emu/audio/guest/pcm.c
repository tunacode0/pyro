#include "pcm.h"

static short *ring;
static unsigned capacity, written;

int pcm_open(unsigned rate, short *buf, unsigned frames, unsigned prefill)
{
    if (pyro_read(PYRO_AUDIO_ID) != PYRO_AUDIO_MAGIC)
        return -1;
    pyro_write(PYRO_AUDIO_CTRL, 0);
    pyro_write(PYRO_AUDIO_CTRL, PYRO_AUDIO_RESET);
    pyro_write(PYRO_AUDIO_RATE, rate);
    pyro_write(PYRO_AUDIO_BUF, (unsigned)buf);
    pyro_write(PYRO_AUDIO_FRAMES, frames);
    ring = buf;
    capacity = frames;
    written = prefill;
    pyro_write(PYRO_AUDIO_WRITE, written);
    pyro_write(PYRO_AUDIO_CTRL, PYRO_AUDIO_RUN);
    return 0;
}

unsigned pcm_queued(void) { return written - pyro_read(PYRO_AUDIO_READ); }
unsigned pcm_space(void) { return capacity - pcm_queued(); }

/* FRAMES is a power of two (docs/AUDIO_SPEC.md), so a mask replaces the modulo. */
short *pcm_frame(unsigned n) { return ring + 2 * ((written + n) & (capacity - 1)); }
unsigned pcm_contiguous(void) { return capacity - (written & (capacity - 1)); }

void pcm_commit(unsigned n)
{
    written += n;
    pyro_write(PYRO_AUDIO_WRITE, written);
}

void pcm_write(const short *lr, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        short *f = pcm_frame(i);
        f[0] = lr[2 * i];
        f[1] = lr[2 * i + 1];
    }
    pcm_commit(n);
}

void pcm_drain(void)
{
    while (pcm_queued())
        pyro_write(PYRO_SLEEP, 1);
}

void pcm_close(void) { pyro_write(PYRO_AUDIO_CTRL, 0); }
