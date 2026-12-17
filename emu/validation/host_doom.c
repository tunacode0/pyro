/* Host-native DoomGeneric reference with the Pyro guest's observable contract:
 * same argv, CMAP256 320x200 palette expansion, virtual time (only --frame-ms per
 * present plus guest sleeps), key injection after each present, FNV-1a frame hashes.
 * Used only to compare frames with the emulated engine; it never runs inside Pyro.
 *
 *   host_doom DATA_DIR FRAME_MS MAX_FRAMES [FRAME:[+|-]KEY ...]
 * DATA_DIR must hold doom1.wad. Prints "frame N HASH" and common.STATE "watch" lines on stderr.
 */
#include "doomgeneric.h"
#include "doomstat.h"
#include "d_player.h"
#include "i_video.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int pyro_doom_key(const char *name);   /* emu/platform.c */
extern int gametic, rndindex, prndindex;
static unsigned long long frames, max_frames, slept, frame_ms;

/* Same names as the emulator's --watch specs in common.STATE (wasm32 offsets). */
static void state(void)
{
    const player_t *pl = &players[0];
    const mobj_t *mo = pl->mo;
    long long f = (long long)frames;
    fprintf(stderr, "watch %lld gametic %u\nwatch %lld leveltime %u\nwatch %lld prndindex %u\n"
            "watch %lld rndindex %u\nwatch %lld gameepisode %u\nwatch %lld gamemap %u\n"
            "watch %lld gamestate %u\nwatch %lld usergame %u\nwatch %lld players+40 %u\n"
            "watch %lld players+212 %u\n",
            f, gametic, f, leveltime, f, prndindex, f, rndindex, f, gameepisode, f, gamemap,
            f, (unsigned)gamestate, f, (unsigned)usergame, f, (unsigned)pl->health,
            f, (unsigned)pl->killcount);
    if (mo)
        fprintf(stderr, "watch %lld players>12 %u\nwatch %lld players>16 %u\n"
                "watch %lld players>32 %u\n", f, (unsigned)mo->x, f, (unsigned)mo->y, f, (unsigned)mo->angle);
}

typedef struct { unsigned long long frame; int mode, code; } key_event; /* mode: 0 up, 1 down, 2 tap */
static key_event keys[4096];
static size_t nkeys;
static unsigned queue[256], qhead, qcount;
static uint32_t out[320 * 200];

static void push(int pressed, int code)
{
    if (qcount == 256) return;  /* platform drops when full */
    queue[(qhead + qcount++) % 256] = 0x80000000u | (unsigned)pressed << 8 | (unsigned)code;
}

static void inject(unsigned long long frame)
{
    for (int pressed = 1; pressed >= 0; pressed--)
        for (size_t k = 0; k < nkeys; k++)
            if (keys[k].frame == frame && keys[k].mode != !pressed)
                push(pressed, keys[k].code);
}

void DG_Init(void) {}

void DG_DrawFrame(void)
{
    const unsigned char *px = (const unsigned char *)DG_ScreenBuffer;
    for (int i = 0; i < 320 * 200; i++)
        memcpy(&out[i], &colors[px[i]], 4);
    frames++;
    uint64_t h = 0xcbf29ce484222325ull;
    const uint8_t *b = (const uint8_t *)out;
    for (size_t i = 0; i < sizeof out; i++)
        h = (h ^ b[i]) * 0x100000001b3ull;
    fprintf(stderr, "frame %llu %016llx\n", frames, (unsigned long long)h);
    state();
    char *dump = getenv("HOST_DOOM_DUMP");     /* DIR: raw XRGB frames for diffing */
    if (dump) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%llu.raw", dump, frames);
        FILE *f = fopen(path, "wb");
        if (f) { fwrite(out, 1, sizeof out, f); fclose(f); }
    }
    inject(frames);
    slept += frame_ms;
    if (frames >= max_frames) { fflush(stdout); exit(0); }
}

void DG_SleepMs(uint32_t ms) { slept += ms; }
uint32_t DG_GetTicksMs(void) { return (uint32_t)slept; }
void DG_SetWindowTitle(const char *title) { (void)title; }

int DG_GetKey(int *pressed, unsigned char *key)
{
    if (!qcount) return 0;
    unsigned e = queue[qhead];
    qhead = (qhead + 1) % 256, qcount--;
    *pressed = (e >> 8) & 1;
    *key = e & 255;
    return 1;
}

int main(int argc, char **argv)
{
    static char *args[] = {"pyro", "-iwad", "doom1.wad", NULL};
    if (argc < 4 || chdir(argv[1])) {
        fprintf(stderr, "usage: host_doom DATA_DIR FRAME_MS MAX_FRAMES [FRAME:[+|-]KEY ...]\n");
        return 2;
    }
    frame_ms = strtoull(argv[2], NULL, 10);
    max_frames = strtoull(argv[3], NULL, 10);
    for (int i = 4; i < argc && nkeys < 4096; i++) {
        char *end, *name;
        key_event k = {strtoull(argv[i], &end, 10), 2, -1};
        name = end + 1;
        if (*name == '+' || *name == '-') k.mode = *name++ == '+';
        if (*end != ':' || (k.code = pyro_doom_key(name)) < 0) {
            fprintf(stderr, "bad key %s\n", argv[i]);
            return 2;
        }
        keys[nkeys++] = k;
    }
    inject(0);
    setvbuf(stdout, NULL, _IOLBF, 0);
    doomgeneric_Create(3, args);
    for (;;) doomgeneric_Tick();
}
