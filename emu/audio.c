/* Pyro audio extension v1: PCM ring playback (docs/AUDIO_SPEC.md). */
#include "audio.h"

#include <string.h>

static int16_t gain(int16_t s, uint32_t volume)
{
    return (int16_t)(((int32_t)s * (int32_t)volume) >> 8);  /* |s*256| >> 8 fits */
}

static void flush(pyro_audio *a, uint32_t n)
{
    if (n && a->sink)
        a->sink(a->ctx, a->chunk, n, a->rate);
}

void pyro_audio_sync(pyro_audio *a)
{
    if (!(a->ctrl & PYRO_AUDIO_RUN))
        return;
    uint64_t now = pyro_platform_us(a->p);
    uint64_t due = now > a->start_us ? (now - a->start_us) * a->rate / 1000000 : 0;
    const pyro_machine *m = a->p->m;
    uint32_t n = 0;
    while (a->emitted < due) {
        int16_t *out = a->chunk + 2 * n;
        if (a->read != a->write) {
            uint32_t at = a->buf + 4 * (a->read % a->frames);
            const uint8_t *b = m->ram + at, *init = m->ram_init + at;
            if (!(init[0] & init[1] & init[2] & init[3]))
                a->uninit++;
            out[0] = gain((int16_t)(b[0] | b[1] << 8), a->volume);
            out[1] = gain((int16_t)(b[2] | b[3] << 8), a->volume);
            a->read++;
        } else {
            out[0] = out[1] = 0;
            a->underrun++;
            a->total_underrun++;
        }
        a->emitted++;
        a->time++;
        a->total++;
        if (++n == PYRO_AUDIO_CHUNK) {
            flush(a, n);
            n = 0;
        }
    }
    flush(a, n);
}

static uint32_t audio_read(void *ctx, uint32_t off)
{
    pyro_audio *a = ctx;
    pyro_audio_sync(a);
    switch (off) {
    case PYRO_AUDIO_ID:       return PYRO_AUDIO_MAGIC;
    case PYRO_AUDIO_CTRL:     return a->ctrl;
    case PYRO_AUDIO_RATE:     return a->rate;
    case PYRO_AUDIO_BUF:      return a->buf;
    case PYRO_AUDIO_FRAMES:   return a->frames;
    case PYRO_AUDIO_WRITE:    return a->write;
    case PYRO_AUDIO_READ:     return a->read;
    case PYRO_AUDIO_VOLUME:   return a->volume;
    case PYRO_AUDIO_UNDERRUN: return a->underrun;
    case PYRO_AUDIO_TIME:     return a->time;
    default:
        pyro_platform_refuse(a->p, "read of audio offset 0x%03x, which is not a register", off);
        return 0;
    }
}

static void audio_write(void *ctx, uint32_t off, uint32_t v)
{
    pyro_audio *a = ctx;
    pyro_platform *p = a->p;
    pyro_audio_sync(a);
    int running = a->ctrl & PYRO_AUDIO_RUN;
    switch (off) {
    case PYRO_AUDIO_CTRL:
        if (v & ~(PYRO_AUDIO_RUN | PYRO_AUDIO_RESET)) {
            pyro_platform_refuse(p, "audio CTRL %08x sets undefined bits", v);
        } else if (v & PYRO_AUDIO_RESET) {
            if (running || (v & PYRO_AUDIO_RUN))
                pyro_platform_refuse(p, "audio RESET is only allowed while stopped, without RUN");
            else
                a->write = a->read = a->underrun = a->time = 0;
        } else if ((v & PYRO_AUDIO_RUN) && !running) {
            if (!pyro_platform_ram(p, a->buf, 0) || a->buf % 4 || !a->frames ||
                !pyro_platform_ram(p, a->buf, 4 * a->frames)) {
                pyro_platform_refuse(p, "audio RUN with ring %08x of %u frames outside RAM",
                                     a->buf, a->frames);
                return;
            }
            a->ctrl = PYRO_AUDIO_RUN;
            a->start_us = pyro_platform_us(p);
            a->emitted = 0;
            a->time = 0;
        } else {
            a->ctrl = v;
        }
        return;
    case PYRO_AUDIO_RATE: case PYRO_AUDIO_BUF: case PYRO_AUDIO_FRAMES:
        if (running) {
            pyro_platform_refuse(p, "audio offset 0x%03x written while running", off);
        } else if (off == PYRO_AUDIO_RATE) {
            if (v < PYRO_AUDIO_RATE_MIN || v > PYRO_AUDIO_RATE_MAX)
                pyro_platform_refuse(p, "audio RATE %u outside %u-%u", v,
                                     PYRO_AUDIO_RATE_MIN, PYRO_AUDIO_RATE_MAX);
            else
                a->rate = v;
        } else if (off == PYRO_AUDIO_BUF) {
            if (v % 4 || !pyro_platform_ram(p, v, 4))
                pyro_platform_refuse(p, "audio BUF %08x is not aligned RAM", v);
            else
                a->buf = v;
        } else {
            if (!v || v > PYRO_AUDIO_FRAMES_MAX || (v & (v - 1)))
                pyro_platform_refuse(p, "audio FRAMES %u is not a power of two up to %u", v,
                                     PYRO_AUDIO_FRAMES_MAX);
            else
                a->frames = v;
        }
        return;
    case PYRO_AUDIO_WRITE:
        if (v - a->read > a->frames)
            pyro_platform_refuse(p, "audio WRITE %u overruns: READ %u, ring of %u frames",
                                 v, a->read, a->frames);
        else
            a->write = v;
        return;
    case PYRO_AUDIO_VOLUME:
        if (v > PYRO_AUDIO_UNITY)
            pyro_platform_refuse(p, "audio VOLUME %u above %u", v, PYRO_AUDIO_UNITY);
        else
            a->volume = v;
        return;
    default:
        pyro_platform_refuse(p, "write of audio offset 0x%03x, which is not writable", off);
    }
}

void pyro_audio_init(pyro_audio *a, pyro_platform *p)
{
    memset(a, 0, sizeof *a);
    a->p = p;
    a->rate = 11025;
    a->volume = PYRO_AUDIO_UNITY;
    p->ext = a;
    p->ext_first = PYRO_AUDIO;
    p->ext_end = PYRO_AUDIO_END;
    p->ext_read = audio_read;
    p->ext_write = audio_write;
}
