/* Guest helpers for the Pyro audio ring (docs/AUDIO_SPEC.md). Native Pyro code. */
#ifndef PYRO_PCM_H
#define PYRO_PCM_H

#include <pyro_platform.h>
#include "../pyro_audio.h"

/* Configure and start: stereo s16 ring of `frames` (a power of two) frames at `ring`.
 * Returns -1 when the host has no audio device (ID mismatch). The first
 * `prefill` frames already in the ring are queued before RUN. */
int pcm_open(unsigned rate, short *ring, unsigned frames, unsigned prefill);
unsigned pcm_space(void);              /* frames the guest may write now */
unsigned pcm_queued(void);             /* frames written but not yet played */
short *pcm_frame(unsigned n);          /* ring slot of the n-th frame from WRITE */
unsigned pcm_contiguous(void);         /* frames from WRITE to the end of the ring */
void pcm_commit(unsigned n);           /* publish n frames written via pcm_frame */
void pcm_write(const short *lr, unsigned n);  /* copy and publish n <= pcm_space() frames */
void pcm_drain(void);                  /* sleep until everything written was played */
void pcm_close(void);                  /* stop; the ring may be reused */

#endif
