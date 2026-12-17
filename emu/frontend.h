/* Display and input frontends for run.c: frontend_headless.c and frontend_sdl.c. */
#ifndef PYRO_FRONTEND_H
#define PYRO_FRONTEND_H

#include "platform.h"

typedef struct frontend frontend;

typedef struct {
    int scale;          /* initial window size, multiple of 320x200 */
    int fullscreen;     /* start in borderless fullscreen */
    int integer_scale;  /* whole-number scaling only (otherwise letterboxed to fit) */
    int gamepad;        /* read game controllers */
} frontend_options;

extern const char frontend_name[];
extern const int frontend_realtime_default;     /* timer mode when not chosen */
extern const char *const frontend_config;       /* settings file name, NULL: none */

frontend *frontend_open(pyro_platform *p, const frontend_options *o); /* NULL after printing why */
void frontend_present(frontend *f, const uint8_t *xrgb); /* pitch = 4 * platform width */
void frontend_title(frontend *f, const char *title);
int frontend_poll(frontend *f);                 /* queue host input in p; 0 = quit */
void frontend_sleep(frontend *f, uint32_t ms);  /* real-time guest sleep */
/* Interleaved stereo frames from the audio device (emu/audio.c), in output order. */
void frontend_audio(frontend *f, const int16_t *lr, uint32_t frames, uint32_t rate);
void frontend_volume(frontend *f, float gain);  /* host playback gain, 0..1 */
void frontend_close(frontend *f);
/* A fatal error, already printed on stderr, that the user may not see there.
 * f may be NULL (before frontend_open or after it failed). */
void frontend_alert(frontend *f, const char *message);

#endif
