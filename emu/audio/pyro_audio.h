/* Pyro platform audio extension v1 (docs/AUDIO_SPEC.md). Shared by the host
 * device (emu/audio.c) and native guests. Offsets are from PYRO_MMIO. */
#ifndef PYRO_AUDIO_H
#define PYRO_AUDIO_H

#define PYRO_AUDIO          0x200   /* first audio register */
#define PYRO_AUDIO_END      0x300   /* reserved for audio */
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

#define PYRO_AUDIO_MAGIC    0x31445541u /* "AUD1" */
#define PYRO_AUDIO_RUN      1u
#define PYRO_AUDIO_RESET    2u
#define PYRO_AUDIO_RATE_MIN 4000
#define PYRO_AUDIO_RATE_MAX 48000
#define PYRO_AUDIO_FRAMES_MAX 65536
#define PYRO_AUDIO_UNITY    256         /* VOLUME for unity gain */

#endif
