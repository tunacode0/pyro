/* No window and no host input: frames go to --dump-frame/--frame-hash and
 * keys come from --key scripts. */
#include "frontend.h"
#include "host.h"

struct frontend { int unused; };

const char frontend_name[] = "pyro32-run";
const int frontend_realtime_default = 0;
const char *const frontend_config = NULL;   /* runs depend on the command line only */

frontend *frontend_open(pyro_platform *p, const frontend_options *o)
{
    static frontend f;
    (void)p, (void)o;
    return &f;
}

void frontend_present(frontend *f, const uint8_t *xrgb) { (void)f, (void)xrgb; }
void frontend_title(frontend *f, const char *title) { (void)f, (void)title; }
int frontend_poll(frontend *f) { (void)f; return 1; }
void frontend_close(frontend *f) { (void)f; }
void frontend_alert(frontend *f, const char *message) { (void)f, (void)message; }

void frontend_sleep(frontend *f, uint32_t ms)
{
    (void)f;
    host_sleep_ms(ms);
}

void frontend_audio(frontend *f, const int16_t *lr, uint32_t frames, uint32_t rate)
{
    (void)f, (void)lr, (void)frames, (void)rate;   /* captured by run.c only */
}

void frontend_volume(frontend *f, float gain) { (void)f, (void)gain; }
