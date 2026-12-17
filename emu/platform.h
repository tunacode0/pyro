/* Host side of the Pyro-32 platform ABI v1 (docs/PLATFORM_SPEC.md): the
 * virtual peripherals behind the MMIO window. No display or OS input code
 * lives here; frontends supply those through pyro_host and the fields below. */
#ifndef PYRO_PLATFORM_HOST_H
#define PYRO_PLATFORM_HOST_H

#include "pyro32.h"
#include "host.h"
#include "../pyro32/include/pyro_platform.h"

#define PYRO_FB_WIDTH   640
#define PYRO_FB_HEIGHT  400
#define PYRO_FB_PITCH   2560            /* bytes per row, 0x00RRGGBB words */
#define PYRO_FB_BYTES   (PYRO_FB_PITCH * PYRO_FB_HEIGHT)
#define PYRO_NULL_GUARD 256             /* reserved bytes at data address 0 */
#define PYRO_KEY_QUEUE  256
#define PYRO_HANDLES    32
#define PYRO_PATH_LIMIT 1024            /* guest path bytes including NUL */

typedef struct {
    void *ctx;
    void (*console)(void *ctx, uint8_t byte);   /* NULL: write to stdout */
    uint32_t (*clock_ms)(void *ctx);            /* NULL: deterministic virtual time */
    uint64_t (*clock_us)(void *ctx);            /* optional finer real-time clock */
    void (*sleep)(void *ctx, uint32_t ms);      /* real-time sleep; NULL: host_sleep_ms */
} pyro_host;

typedef struct {
    pyro_machine *m;
    pyro_host host;

    /* Virtual time: ms = cycles / cycles_per_ms + slept_ms. */
    uint64_t cycles_per_ms, slept_ms;

    uint32_t keys[PYRO_KEY_QUEUE];
    unsigned key_head, key_count;
    uint64_t keys_dropped;

    uint64_t frames;          /* PRESENT writes so far */
    unsigned width, height;     /* last PRESENT dimensions */
    uint32_t frame_addr;      /* guest address of the last presented frame */
    int stop_on_present;      /* end pyro_run() with PYRO_STOPPED at each frame */
    char title[256];
    uint64_t titles;          /* TITLE writes so far */

    host_dir *dir;            /* data directory, NULL: no writable storage */
    char *iwad;               /* host file exposed read-only as doom1.wad */
    host_file *files[PYRO_HANDLES];
    uint32_t path, handle, offset, buffer, count;
    int32_t result;

    char error[256];          /* why the last access was refused */

    /* Optional extension registers at offsets [ext_first, ext_end), such as
     * audio (emu/audio.c). Without one these offsets are refused as in v1. */
    void *ext;
    uint32_t ext_first, ext_end;
    uint32_t (*ext_read)(void *ext, uint32_t off);
    void (*ext_write)(void *ext, uint32_t off, uint32_t v);
} pyro_platform;

/* Map the MMIO window into m. data_dir (created if missing) receives guest
 * writes; NULL makes storage read-only. iwad may be NULL. Returns 0, or -1
 * with p->error set. */
int pyro_platform_init(pyro_platform *p, pyro_machine *m, const char *data_dir, const char *iwad);
void pyro_platform_close(pyro_platform *p);

int pyro_platform_key(pyro_platform *p, int pressed, uint8_t doom_key); /* 0, or -1 if full */
uint32_t pyro_platform_ms(pyro_platform *p);
/* Platform time in microseconds; pyro_platform_ms() == this / 1000 in virtual time. */
uint64_t pyro_platform_us(pyro_platform *p);
/* Refuse the current MMIO access with a message (a bus error for the guest). */
void pyro_platform_refuse(pyro_platform *p, const char *fmt, ...);
/* Nonzero if [addr, addr + n) is RAM at or above PYRO_NULL_GUARD. */
int pyro_platform_ram(const pyro_platform *p, uint32_t addr, uint32_t n);

/* Doom key code for a name such as "enter", "up", "fire", "f1" or "a"; -1 if unknown. */
int pyro_doom_key(const char *name);

#endif
