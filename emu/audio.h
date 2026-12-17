/* Host side of the Pyro audio extension (docs/AUDIO_SPEC.md): a PCM ring in
 * guest RAM drained at RATE frames per second of platform time. The guest
 * produces every sample; the host only receives finished frames. */
#ifndef PYRO_AUDIO_HOST_H
#define PYRO_AUDIO_HOST_H

#include "platform.h"
#include "audio/pyro_audio.h"

#define PYRO_AUDIO_CHUNK 1024   /* frames per sink call at most */

typedef struct {
    pyro_platform *p;
    /* Receives every emitted frame (silence included) after VOLUME, as
     * interleaved left/right samples. May be NULL. */
    void (*sink)(void *ctx, const int16_t *lr, uint32_t frames, uint32_t rate);
    void *ctx;

    uint32_t ctrl, rate, buf, frames, write, read, volume, underrun, time;
    uint64_t start_us;          /* platform time when RUN was set */
    uint64_t emitted;           /* frames output since RUN (64-bit TIME) */
    uint64_t total, total_underrun, uninit;  /* whole run, for reports */
    int16_t chunk[2 * PYRO_AUDIO_CHUNK];
} pyro_audio;

/* Attach to p's extension window (offsets PYRO_AUDIO..PYRO_AUDIO_END). */
void pyro_audio_init(pyro_audio *a, pyro_platform *p);
/* Emit every frame due by the current platform time. Call often in real time. */
void pyro_audio_sync(pyro_audio *a);

#endif
