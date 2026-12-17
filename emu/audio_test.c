/* Device-level tests of the audio extension (docs/AUDIO_SPEC.md) through the
 * MMIO callbacks, with a controllable microsecond clock. */
#define _DEFAULT_SOURCE
#include "audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "audio_test:%d: %s\n", __LINE__, #c); failures++; } } while (0)

static pyro_machine m;
static pyro_platform p;
static pyro_audio a;
static uint64_t now_us;
static int16_t out[2 * 200000];
static uint32_t nout, calls, max_call, last_rate;

static uint64_t clock_us(void *ctx) { (void)ctx; return now_us; }
static uint32_t clock_ms(void *ctx) { (void)ctx; return (uint32_t)(now_us / 1000); }
static void sink(void *ctx, const int16_t *lr, uint32_t frames, uint32_t rate)
{
    (void)ctx;
    calls++;
    if (frames > max_call) max_call = frames;
    last_rate = rate;
    for (uint32_t i = 0; i < 2 * frames && nout < sizeof out / sizeof *out; i++)
        out[nout++] = lr[i];
}

static pyro_device *dev(void) { return &m.dev[m.ndev - 1]; }
static uint32_t rd(uint32_t off) { return dev()->read(&m, dev()->ctx, off); }
static void wr(uint32_t off, uint32_t v) { dev()->write(&m, dev()->ctx, off, v, 15); }
static int refused(void) { int r = m.device_signal == PYRO_DEVICE_REFUSE; m.device_signal = PYRO_DEVICE_OK; return r; }
static int ok(void) { return !refused(); }

static void setup(int with_audio)
{
    static int ready;
    if (ready) {
        pyro_platform_close(&p);
        pyro_free(&m);
    }
    ready = 1;
    CHECK(pyro_init(&m, PYRO_RAM_SIZE) == 0);
    CHECK(pyro_platform_init(&p, &m, NULL, NULL) == 0);
    p.host.clock_ms = clock_ms;
    p.host.clock_us = clock_us;
    if (with_audio) {
        pyro_audio_init(&a, &p);
        a.sink = sink;
    }
    now_us = 0;
    nout = calls = max_call = last_rate = 0;
}

/* Frame n of the test ring: left = n, right = -n (as stored, before VOLUME). */
static void put_frame(uint32_t buf, uint32_t frames, uint32_t n, int16_t l, int16_t r)
{
    uint8_t *b = m.ram + buf + 4 * (n % frames);
    b[0] = (uint8_t)l, b[1] = (uint8_t)((uint16_t)l >> 8);
    b[2] = (uint8_t)r, b[3] = (uint8_t)((uint16_t)r >> 8);
    memset(m.ram_init + buf + 4 * (n % frames), 1, 4);
}

static void ring(uint32_t rate, uint32_t buf, uint32_t frames)
{
    wr(PYRO_AUDIO_RATE, rate); CHECK(ok());
    wr(PYRO_AUDIO_BUF, buf); CHECK(ok());
    wr(PYRO_AUDIO_FRAMES, frames); CHECK(ok());
}

static void test_v1_compatibility(void)
{
    setup(0);
    rd(PYRO_AUDIO_ID);
    CHECK(refused() && strstr(p.error, "0x200"));      /* v1 host: unknown offset */
    wr(PYRO_AUDIO_CTRL, 1);
    CHECK(refused());
    CHECK(rd(PYRO_TICKS) == 0 && ok());                /* v1 registers unaffected */
    setup(1);
    CHECK(rd(PYRO_TICKS) == 0 && ok());
    now_us = 5000;
    CHECK(rd(PYRO_TICKS) == 5 && ok());
}

static void test_registers(void)
{
    setup(1);
    CHECK(rd(PYRO_AUDIO_ID) == PYRO_AUDIO_MAGIC && ok());
    CHECK(rd(PYRO_AUDIO_RATE) == 11025 && rd(PYRO_AUDIO_VOLUME) == 256 && rd(PYRO_AUDIO_CTRL) == 0);
    CHECK(rd(PYRO_AUDIO_READ) == 0 && rd(PYRO_AUDIO_WRITE) == 0 && rd(PYRO_AUDIO_UNDERRUN) == 0);
    rd(0x228); CHECK(refused());                       /* reserved */
    rd(0x2fc); CHECK(refused());
    wr(0x228, 0); CHECK(refused());
    wr(PYRO_AUDIO_ID, 0); CHECK(refused());
    wr(PYRO_AUDIO_READ, 0); CHECK(refused());
    wr(PYRO_AUDIO_UNDERRUN, 0); CHECK(refused());
    wr(PYRO_AUDIO_TIME, 0); CHECK(refused());
    dev()->write(&m, dev()->ctx, PYRO_AUDIO_VOLUME, 1, 3);
    CHECK(refused());                                  /* halfword store */
    wr(PYRO_AUDIO_RATE, 3999); CHECK(refused());
    wr(PYRO_AUDIO_RATE, 48001); CHECK(refused());
    wr(PYRO_AUDIO_RATE, 4000); CHECK(ok());
    wr(PYRO_AUDIO_RATE, 48000); CHECK(ok() && rd(PYRO_AUDIO_RATE) == 48000);
    wr(PYRO_AUDIO_BUF, 0x10002); CHECK(refused());     /* misaligned */
    wr(PYRO_AUDIO_BUF, 0x80); CHECK(refused());        /* null page */
    wr(PYRO_AUDIO_BUF, PYRO_RAM_SIZE); CHECK(refused());
    wr(PYRO_AUDIO_FRAMES, 0); CHECK(refused());
    wr(PYRO_AUDIO_FRAMES, 65537); CHECK(refused());
    wr(PYRO_AUDIO_FRAMES, 6); CHECK(refused());       /* not a power of two */
    wr(PYRO_AUDIO_FRAMES, 65536); CHECK(ok());
    wr(PYRO_AUDIO_FRAMES, 1); CHECK(ok());
    wr(PYRO_AUDIO_VOLUME, 257); CHECK(refused());
    wr(PYRO_AUDIO_CTRL, 4); CHECK(refused());
    wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RUN); CHECK(refused());   /* no ring yet */
    wr(PYRO_AUDIO_BUF, PYRO_RAM_SIZE - 16); CHECK(ok());
    wr(PYRO_AUDIO_FRAMES, 8); CHECK(ok());
    wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RUN);
    CHECK(refused() && rd(PYRO_AUDIO_CTRL) == 0);      /* ring runs past RAM */
    ring(11025, 0x10000, 8);
    wr(PYRO_AUDIO_WRITE, 9); CHECK(refused());         /* more than the ring */
    wr(PYRO_AUDIO_WRITE, 8); CHECK(ok());
    wr(PYRO_AUDIO_WRITE, 0xffffffffu); CHECK(refused());  /* behind READ */
    wr(PYRO_AUDIO_WRITE, 3); CHECK(ok());              /* retracting unplayed frames is allowed */
    wr(PYRO_AUDIO_WRITE, 8); CHECK(ok());
    wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RUN); CHECK(ok() && rd(PYRO_AUDIO_CTRL) == 1);
    wr(PYRO_AUDIO_RATE, 22050); CHECK(refused());
    wr(PYRO_AUDIO_BUF, 0x20000); CHECK(refused());
    wr(PYRO_AUDIO_FRAMES, 16); CHECK(refused());
    wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RESET); CHECK(refused());
    wr(PYRO_AUDIO_VOLUME, 100); CHECK(ok());           /* volume changes while running */
    wr(PYRO_AUDIO_CTRL, 0); CHECK(ok());
    wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RESET | PYRO_AUDIO_RUN); CHECK(refused());
    wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RESET);
    CHECK(ok() && rd(PYRO_AUDIO_WRITE) == 0 && rd(PYRO_AUDIO_READ) == 0 && rd(PYRO_AUDIO_CTRL) == 0);
    CHECK(rd(PYRO_AUDIO_RATE) == 11025 && rd(PYRO_AUDIO_FRAMES) == 8 && rd(PYRO_AUDIO_VOLUME) == 100);
}

static void test_timing(void)
{
    setup(1);
    ring(11025, 0x10000, 1024);
    now_us = 777;                                      /* RUN need not be at time 0 */
    wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RUN);
    static const uint64_t at[] = {0, 90, 91, 999, 1000, 500000, 1000000, 3600000000ull};
    for (size_t i = 0; i < sizeof at / sizeof *at; i++) {
        now_us = 777 + at[i];
        uint32_t want = (uint32_t)(at[i] * 11025 / 1000000);
        CHECK(rd(PYRO_AUDIO_TIME) == want);
        CHECK(rd(PYRO_AUDIO_UNDERRUN) == want);       /* nothing written: all silence */
        CHECK(rd(PYRO_AUDIO_TIME) == want);           /* reading twice emits nothing more */
    }
    CHECK(a.total == 3600u * 11025u);                  /* an hour without drift */
    CHECK(max_call <= PYRO_AUDIO_CHUNK && calls >= a.total / PYRO_AUDIO_CHUNK);
    CHECK(nout == sizeof out / sizeof *out);           /* capture buffer filled */
    for (uint32_t i = 0; i < nout; i++)
        if (out[i]) { CHECK(!"underrun frames must be silent"); break; }

    /* Rates: one second is exactly RATE frames at each extreme. */
    for (uint32_t rate = 4000; rate <= 48000; rate += 44000) {
        setup(1);
        ring(rate, 0x10000, 16);
        wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RUN);
        now_us = 1000000;
        CHECK(rd(PYRO_AUDIO_TIME) == rate && last_rate == rate);
    }

    /* Virtual time: the cycle clock and guest sleeps drive output (no host clock). */
    setup(1);
    p.host.clock_ms = NULL, p.host.clock_us = NULL;
    p.cycles_per_ms = 100000;
    ring(8000, 0x10000, 16);
    wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RUN);
    m.cycles = 100000;                                 /* 1 ms */
    CHECK(rd(PYRO_AUDIO_TIME) == 8);
    wr(PYRO_SLEEP, 2);
    CHECK(rd(PYRO_AUDIO_TIME) == 24);
    m.cycles = 112500;                                 /* +125 us = one more frame */
    CHECK(rd(PYRO_AUDIO_TIME) == 25);
}

static void test_playback(void)
{
    setup(1);
    const uint32_t buf = 0x10000;
    ring(10000, buf, 8);                               /* 100 us per frame */
    for (uint32_t n = 0; n < 5; n++)
        put_frame(buf, 8, n, (int16_t)(n + 1), (int16_t)-(int)(n + 1));
    wr(PYRO_AUDIO_WRITE, 5);
    wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RUN);
    now_us = 1000;                                     /* 10 frames due, 5 available */
    CHECK(rd(PYRO_AUDIO_READ) == 5 && rd(PYRO_AUDIO_UNDERRUN) == 5 && rd(PYRO_AUDIO_TIME) == 10);
    CHECK(nout == 20);
    for (uint32_t n = 0; n < 10; n++)
        CHECK(out[2 * n] == (n < 5 ? (int16_t)(n + 1) : 0) && out[2 * n + 1] == -out[2 * n]);

    /* Wrap the 8-frame ring: frames 5..16 in two refills. */
    for (uint32_t n = 5; n < 13; n++)
        put_frame(buf, 8, n, (int16_t)(n + 1), (int16_t)-(int)(n + 1));
    wr(PYRO_AUDIO_WRITE, 13); CHECK(ok());
    now_us = 1800;
    CHECK(rd(PYRO_AUDIO_READ) == 13);
    for (uint32_t n = 13; n < 17; n++)
        put_frame(buf, 8, n, (int16_t)(n + 1), (int16_t)-(int)(n + 1));
    wr(PYRO_AUDIO_WRITE, 17); CHECK(ok());
    now_us = 2200;
    CHECK(rd(PYRO_AUDIO_READ) == 17 && rd(PYRO_AUDIO_UNDERRUN) == 5 && rd(PYRO_AUDIO_TIME) == 22);
    for (uint32_t i = 10; i < 22; i++)
        CHECK(out[2 * i] == (int16_t)(i - 4));

    /* Stop: no output and frozen positions; restart resets TIME only. */
    wr(PYRO_AUDIO_CTRL, 0);
    now_us = 9000;
    CHECK(rd(PYRO_AUDIO_TIME) == 22 && nout == 44);
    wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RUN);
    now_us = 9300;
    CHECK(rd(PYRO_AUDIO_TIME) == 3 && rd(PYRO_AUDIO_READ) == 17 && rd(PYRO_AUDIO_UNDERRUN) == 8);
}

static void test_volume_and_counters(void)
{
    setup(1);
    const uint32_t buf = 0x10000;
    static const int16_t in[] = {32767, -32768, -1, 1, 100, -100};
    static const int16_t half[] = {16383, -16384, -1, 0, 50, -50};
    ring(10000, buf, 8);
    for (uint32_t n = 0; n < 6; n++)
        put_frame(buf, 8, n, in[n], in[n]);
    wr(PYRO_AUDIO_WRITE, 6);
    wr(PYRO_AUDIO_VOLUME, 128);
    wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RUN);
    now_us = 600;
    rd(PYRO_AUDIO_READ);
    for (uint32_t n = 0; n < 6; n++)
        CHECK(out[2 * n] == half[n] && out[2 * n + 1] == half[n]);
    wr(PYRO_AUDIO_VOLUME, 0);
    for (uint32_t n = 6; n < 12; n++)
        put_frame(buf, 8, n, in[n - 6], in[n - 6]);
    wr(PYRO_AUDIO_WRITE, 12);
    now_us = 1200;
    rd(PYRO_AUDIO_READ);
    for (uint32_t i = 12; i < 24; i++)
        CHECK(out[i] == 0);

    /* Free-running counters across 2^32: frames straddling the wrap keep distinct slots. */
    wr(PYRO_AUDIO_CTRL, 0);
    a.read = a.write = 0xfffffffcu;
    nout = 0;
    wr(PYRO_AUDIO_VOLUME, 256);
    for (uint32_t k = 0; k < 6; k++)
        put_frame(buf, 8, 0xfffffffcu + k, (int16_t)(1000 + k), 0);
    wr(PYRO_AUDIO_WRITE, 2); CHECK(ok());              /* 6 frames across the wrap */
    wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RUN);
    now_us += 600;
    CHECK(rd(PYRO_AUDIO_READ) == 2);
    for (uint32_t k = 0; k < 6; k++)
        CHECK(out[2 * k] == (int16_t)(1000 + k));

    /* Frames the guest never wrote are flagged. */
    setup(1);
    ring(10000, 0x20000, 4);
    wr(PYRO_AUDIO_WRITE, 4);
    wr(PYRO_AUDIO_CTRL, PYRO_AUDIO_RUN);
    now_us = 400;
    CHECK(rd(PYRO_AUDIO_READ) == 4 && a.uninit == 4);
}

int main(void)
{
    test_v1_compatibility();
    test_registers();
    test_timing();
    test_playback();
    test_volume_and_counters();
    pyro_platform_close(&p);
    pyro_free(&m);
    if (failures)
        return 1;
    puts("audio_test: ok");
    return 0;
}
