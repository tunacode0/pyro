/* No window and no host input: frames go to --dump-frame/--frame-hash and
 * keys come from --key scripts. */
#define _DEFAULT_SOURCE
#include "frontend.h"

#include <time.h>

struct frontend { int unused; };

const char frontend_name[] = "pyro32-run";
const int frontend_realtime_default = 0;

frontend *frontend_open(pyro_platform *p, int scale)
{
    static frontend f;
    (void)p, (void)scale;
    return &f;
}

void frontend_present(frontend *f, const uint8_t *xrgb) { (void)f, (void)xrgb; }
void frontend_title(frontend *f, const char *title) { (void)f, (void)title; }
int frontend_poll(frontend *f) { (void)f; return 1; }
void frontend_close(frontend *f) { (void)f; }

void frontend_sleep(frontend *f, uint32_t ms)
{
    (void)f;
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000};
    nanosleep(&t, NULL);
}

void frontend_audio(frontend *f, const int16_t *lr, uint32_t frames, uint32_t rate)
{
    (void)f, (void)lr, (void)frames, (void)rate;   /* captured by run.c only */
}

void frontend_volume(frontend *f, float gain) { (void)f, (void)gain; }
