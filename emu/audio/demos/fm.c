/* Native FM music on Pyro: a short built-in MUS score (looped), then the
 * first 100 s of D_E1M1 (it loops at 96 s) and all of D_INTROA from doom1.wad, synthesised by
 * guest/opl_music.c at 11025 Hz and streamed through the audio ring.
 *
 * Built with -DHOST_REFERENCE it renders the same frames on the host to
 * stdout instead; the tests use that only to check the Pyro output. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../guest/opl_music.h"

#define RATE 11025
#define BLOCK 256

/* Instrument 0 piano on channel 0, 33 bass on channel 1, percussion on 15:
 * a solo piano C (MUS note 60) for 35 ticks, then notes with velocities, a
 * pitch bend, a volume change and all-notes-off; 245 ticks. */
static const unsigned char events[] = {
    0x40, 0, 0,   0x41, 0, 33,   0x40, 3, 120,   0x90, 0x80 | 60, 100, 35,
    0x00, 60,   0x10, 64,   0x11, 0x80 | 36, 110,   0x9f, 0x80 | 36, 127, 35,
    0x00, 64,   0x10, 67,   0x9f, 42, 35,
    0x00, 67,   0x10, 69,   0x20, 160,   0x9f, 0x80 | 38, 90, 35,
    0x20, 128,   0x00, 69,   0x10, 72,   0x10, 76,   0x10, 79,   0x40, 3, 80,   0x9f, 36, 70,
    0x30, 11,   0x01, 36,   0xd0, 35,
    0x60,
};

static int mix[2 * BLOCK];
static short out[2 * BLOCK];

#ifdef HOST_REFERENCE
static const char *wad_path;
static void emit(const short *lr, unsigned n) { fwrite(lr, 4, n, stdout); }
#define report(...) fprintf(stderr, __VA_ARGS__)
#else
#include "../guest/pcm.h"
#define RING 4096
static short ring[2 * RING];
static const char *wad_path = "doom1.wad";
static unsigned staged;                         /* frames placed in the ring before RUN */
static void emit(const short *lr, unsigned n)
{
    for (; n && staged < RING; n--, lr += 2, staged++) {
        ring[2 * staged] = lr[0], ring[2 * staged + 1] = lr[1];
        if (staged == RING - 1 && pcm_open(RATE, ring, RING, RING)) {
            printf("no audio device\n");
            exit(1);
        }
    }
    while (n) {
        unsigned k = pcm_space();
        if (!k) {
            pyro_write(PYRO_SLEEP, 5);
            continue;
        }
        if (k > n)
            k = n;
        pcm_write(lr, k);
        lr += 2 * k, n -= k;
    }
}
#define report(...) printf(__VA_ARGS__)
#endif

static unsigned u32(const unsigned char *b) { return b[0] | b[1] << 8 | b[2] << 16 | (unsigned)b[3] << 24; }

static unsigned char *lump(const char *name, unsigned *size)
{
    unsigned char header[12];
    FILE *wad = fopen(wad_path, "rb");
    unsigned char *d = NULL;
    if (!wad || fread(header, 1, 12, wad) != 12)
        return NULL;
    unsigned n = u32(header + 4);
    unsigned char *dir = malloc(16 * n);
    fseek(wad, (long)u32(header + 8), SEEK_SET);
    fread(dir, 16, n, wad);
    for (unsigned i = 0; i < n && !d; i++)
        if (!strncmp((const char *)dir + 16 * i + 8, name, 8)) {
            *size = u32(dir + 16 * i + 4);
            d = malloc(*size);
            fseek(wad, (long)u32(dir + 16 * i), SEEK_SET);
            fread(d, 1, *size, wad);
        }
    free(dir);
    fclose(wad);
    return d;
}

static unsigned total;

static void render(unsigned frames)
{
    while (frames) {
        unsigned n = frames > BLOCK ? BLOCK : frames;
        memset(mix, 0, sizeof mix);
        mus_render(mix, n);
        for (unsigned i = 0; i < 2 * n; i++) {
            int v = mix[i];
            out[i] = (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        emit(out, n);
        frames -= n, total += n;
    }
}

static void stats(const char *name)
{
    report("score %s frames %u ticks %u events %u loops %u notes %u stolen %u voice_frames %u\n",
           name, total, mus_stats.ticks, mus_stats.events, mus_stats.loops, mus_stats.notes,
           mus_stats.stolen, mus_stats.voice_frames);
}

int main(int argc, char **argv)
{
    unsigned size;
#ifdef HOST_REFERENCE
    if (argc < 2)
        return 2;
    wad_path = argv[1];
#else
    (void)argc, (void)argv;
#endif
    unsigned char *genmidi = lump("GENMIDI", &size);
    if (!genmidi || mus_init(genmidi, size)) {
        report("cannot load GENMIDI\n");
        return 1;
    }
    static unsigned char score[16 + sizeof events];
    memcpy(score, "MUS\x1a", 4);
    score[4] = sizeof events & 255, score[5] = sizeof events >> 8;
    score[6] = 16, score[8] = 3;
    memcpy(score + 16, events, sizeof events);
    unsigned e1m1_size, intro_size;
    unsigned char *e1m1 = lump("D_E1M1", &e1m1_size), *intro = lump("D_INTROA", &intro_size);
    if (!e1m1 || !intro) {
        report("cannot load D_E1M1 and D_INTROA\n");
        return 1;
    }
    mus_volume(100);
    mus_play(score, sizeof score, 1);
    render(RATE * 4);                           /* 4 s: two loops and a bit */
    stats("builtin");

    mus_play(e1m1, e1m1_size, 1);
    total = 0, mus_stats.voice_frames = mus_stats.notes = mus_stats.stolen = 0;
    render(RATE * 100);
    stats("D_E1M1");

    mus_play(intro, intro_size, 0);
    total = 0, mus_stats.voice_frames = mus_stats.notes = mus_stats.stolen = 0;
    while (mus_playing() && total < RATE * 60)
        render(BLOCK);
    stats("D_INTROA");
    render(RATE);                               /* release tails */
#ifndef HOST_REFERENCE
    pcm_drain();
    pcm_close();
    printf("underrun %u\n", pyro_read(PYRO_AUDIO_UNDERRUN));
#endif
    return 0;
}
