/* Reads Doom sound effects from doom1.wad through the storage registers,
 * decodes the DMX lumps and mixes four panned voices on Pyro at 11025 Hz. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../guest/pcm.h"

#define RATE 11025
#define RING 4096
static short ring[2 * RING];

typedef struct { unsigned char *data; unsigned length; } sound;
typedef struct { const sound *s; unsigned start; int left, right; } voice;

static unsigned u32(const unsigned char *b) { return b[0] | b[1] << 8 | b[2] << 16 | (unsigned)b[3] << 24; }

static int load(FILE *wad, const unsigned char *dir, unsigned lumps, const char *name, sound *out)
{
    for (unsigned i = 0; i < lumps; i++) {
        const unsigned char *e = dir + 16 * i;
        if (strncmp((const char *)e + 8, name, 8))
            continue;
        unsigned size = u32(e + 4);
        unsigned char *d = malloc(size);
        if (!d || fseek(wad, (long)u32(e), SEEK_SET) || fread(d, 1, size, wad) != size)
            return -1;
        unsigned length = u32(d + 4);
        if (size < 8 || d[0] != 3 || length > size - 8 || length <= 48)
            return -1;
        out->data = d + 8 + 16;            /* DMX skips the first and last 16 samples */
        out->length = length - 32;
        printf("%s: %u samples at %u Hz\n", name, out->length, d[2] | d[3] << 8);
        return 0;
    }
    return -1;
}

static voice voices[4];
static unsigned frame;

static void next_frame(short *f)
{
    int l = 0, r = 0;
    for (int v = 0; v < 4; v++) {
        const voice *x = &voices[v];
        if (frame >= x->start && frame - x->start < x->s->length) {
            int s = x->s->data[frame - x->start] - 128;
            l += s * x->left;
            r += s * x->right;
        }
    }
    f[0] = (short)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
    f[1] = (short)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
    frame++;
}

int main(void)
{
    unsigned char header[12];
    FILE *wad = fopen("doom1.wad", "rb");
    if (!wad || fread(header, 1, 12, wad) != 12 || strncmp((const char *)header, "IWAD", 4)) {
        printf("cannot read doom1.wad\n");
        return 1;
    }
    unsigned lumps = u32(header + 4);
    unsigned char *dir = malloc(16 * lumps);
    fseek(wad, (long)u32(header + 8), SEEK_SET);
    fread(dir, 16, lumps, wad);
    sound pistol, shotgun;
    if (load(wad, dir, lumps, "DSPISTOL", &pistol) || load(wad, dir, lumps, "DSSHOTGN", &shotgun)) {
        printf("missing sound lumps\n");
        return 1;
    }
    fclose(wad);
    voice v[4] = {{&pistol, 0, 254, 0}, {&shotgun, RATE, 0, 254},
                  {&pistol, 2 * RATE, 127, 127}, {&shotgun, 2 * RATE + 2000, 127, 127}};
    memcpy(voices, v, sizeof v);
    unsigned total = 2 * RATE + 2000 + shotgun.length + RATE / 4;

    for (unsigned i = 0; i < RING; i++)
        next_frame(&ring[2 * i]);
    if (pcm_open(RATE, ring, RING, RING)) {
        printf("no audio device\n");
        return 1;
    }
    while (frame < total) {
        unsigned space = pcm_space(), n = 0;
        if (!space) {
            pyro_write(PYRO_SLEEP, 5);
            continue;
        }
        for (; n < space && frame < total; n++)
            next_frame(pcm_frame(n));
        pcm_commit(n);
    }
    pcm_drain();
    pcm_close();
    printf("mixed %u frames, underrun %u\n", total, pyro_read(PYRO_AUDIO_UNDERRUN));
    return 0;
}
