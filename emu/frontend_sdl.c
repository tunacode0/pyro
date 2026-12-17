/* SDL3 window, keyboard and audio. Presents the guest framebuffer as an XRGB8888
 * texture, turns key events into Doom key codes for the KEY register and plays
 * the frames emitted by the audio device through an SDL audio stream. */
#include "frontend.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

struct frontend {
    pyro_platform *p;
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    unsigned width;
    uint8_t down[256];          /* Doom keys currently held, released on focus loss */
    SDL_AudioStream *audio;     /* opened on the first audio frames */
    int audio_failed;
    uint32_t audio_rate;
    uint64_t audio_frames, audio_dropped;  /* frames queued to SDL; dropped for latency */
    uint64_t queued_sum, queued_n;         /* SDL-side backlog, sampled per put */
    float gain;
};

const char frontend_name[] = "pyro32-sdl";
const int frontend_realtime_default = 1;

static int doom_key(SDL_Keycode k)
{
    switch (k) {
    case SDLK_RETURN: case SDLK_KP_ENTER: return 13;
    case SDLK_ESCAPE: return 27;
    case SDLK_TAB: return 9;
    case SDLK_BACKSPACE: return 0x7f;
    case SDLK_UP: return 0xad;
    case SDLK_DOWN: return 0xaf;
    case SDLK_LEFT: return 0xac;
    case SDLK_RIGHT: return 0xae;
    case SDLK_LCTRL: case SDLK_RCTRL: return 0xa3;    /* KEY_FIRE */
    case SDLK_SPACE: return 0xa2;                     /* KEY_USE */
    case SDLK_LSHIFT: case SDLK_RSHIFT: return 0x80 + 0x36;
    case SDLK_LALT: case SDLK_RALT: return 0x80 + 0x38;
    case SDLK_PAUSE: return 0xff;
    case SDLK_F11: return 0x80 + 0x57;
    case SDLK_F12: return 0x80 + 0x58;
    default:
        if (k >= SDLK_F1 && k <= SDLK_F10)
            return 0x80 + 0x3b + (int)(k - SDLK_F1);
        if (k > ' ' && k < 0x7f) /* SDL3 keycodes of printable keys are lowercase ASCII */
            return (int)k;
        return -1;
    }
}

frontend *frontend_open(pyro_platform *p, int scale)
{
    static frontend f;
    f.p = p;
    f.gain = 1.0f;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "pyro32-sdl: SDL_Init: %s\n", SDL_GetError());
        return NULL;
    }
    if (!SDL_CreateWindowAndRenderer("Pyro-32", PYRO_FB_WIDTH * scale, PYRO_FB_HEIGHT * scale,
                                     SDL_WINDOW_RESIZABLE, &f.window, &f.renderer)) {
        fprintf(stderr, "pyro32-sdl: window: %s\n", SDL_GetError());
        SDL_Quit();
        return NULL;
    }
    SDL_SetRenderLogicalPresentation(f.renderer, PYRO_FB_WIDTH, PYRO_FB_HEIGHT,
                                     SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_SetRenderDrawColor(f.renderer, 0, 0, 0, 255);
    SDL_RenderClear(f.renderer);
    SDL_RenderPresent(f.renderer);
    return &f;
}

void frontend_present(frontend *f, const uint8_t *xrgb)
{
    if (!f->texture || f->width != f->p->width) {
        SDL_Texture *t = SDL_CreateTexture(f->renderer, SDL_PIXELFORMAT_XRGB8888,
                                           SDL_TEXTUREACCESS_STREAMING, f->p->width, f->p->height);
        if (!t || !SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST)) {
            fprintf(stderr, "SDL texture: %s\n", SDL_GetError());
            exit(2);
        }
        if (f->texture) SDL_DestroyTexture(f->texture);
        f->texture = t;
        f->width = f->p->width;
    }
    if (!SDL_UpdateTexture(f->texture, NULL, xrgb, 4*f->width) ||
        !SDL_RenderClear(f->renderer) ||
        !SDL_RenderTexture(f->renderer, f->texture, NULL, NULL) ||
        !SDL_RenderPresent(f->renderer)) {
        fprintf(stderr, "SDL present: %s\n", SDL_GetError());
        exit(2);
    }
}

void frontend_title(frontend *f, const char *title)
{
    char text[300];
    snprintf(text, sizeof text, "Pyro-32 — %s", title);
    SDL_SetWindowTitle(f->window, text);
}

static void key(frontend *f, int code, int pressed)
{
    if (code < 0 || f->down[code] == pressed)
        return;
    f->down[code] = (uint8_t)pressed;
    pyro_platform_key(f->p, pressed, (uint8_t)code);
}

int frontend_poll(frontend *f)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_EVENT_QUIT:
            return 0;
        case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP:
            if (!e.key.repeat)
                key(f, doom_key(e.key.key), e.type == SDL_EVENT_KEY_DOWN);
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            for (int c = 0; c < 256; c++)
                key(f, c, 0);
            break;
        default:
            break;
        }
    }
    return 1;
}

void frontend_sleep(frontend *f, uint32_t ms)
{
    (void)f;
    SDL_Delay(ms);
}

void frontend_volume(frontend *f, float gain)
{
    f->gain = gain;
    if (f->audio)
        SDL_SetAudioStreamGain(f->audio, gain);
}

/* Queue some silence so device callbacks do not starve between emulator slices. */
static void cushion(frontend *f, uint32_t rate)
{
    static const int16_t zero[2 * 256];
    for (uint32_t n = rate / 25; n; n -= n < 256 ? n : 256)   /* 40 ms */
        SDL_PutAudioStreamData(f->audio, zero, 4 * (int)(n < 256 ? n : 256));
}

void frontend_audio(frontend *f, const int16_t *lr, uint32_t frames, uint32_t rate)
{
    if (f->audio_failed)
        return;
    SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, (int)rate};
    if (!f->audio) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO) ||
            !(f->audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                                    NULL, NULL))) {
            fprintf(stderr, "pyro32-sdl: no audio output: %s\n", SDL_GetError());
            f->audio_failed = 1;
            return;
        }
        SDL_SetAudioStreamGain(f->audio, f->gain);
        f->audio_rate = rate;
        SDL_AudioDeviceID id = SDL_GetAudioStreamDevice(f->audio);
        SDL_AudioSpec dev;
        int sample_frames = 0;
        const char *name = SDL_GetAudioDeviceName(id);
        if (SDL_GetAudioDeviceFormat(id, &dev, &sample_frames))
            fprintf(stderr, "pyro32-sdl: audio via %s to \"%s\" at %d Hz, %d channels, "
                    "%d-frame device buffer; guest stream %u Hz, gain %.2f\n",
                    SDL_GetCurrentAudioDriver(), name ? name : "?", dev.freq, dev.channels,
                    sample_frames, rate, (double)f->gain);
        cushion(f, rate);
        SDL_ResumeAudioStreamDevice(f->audio);
    } else if (rate != f->audio_rate) {
        SDL_SetAudioStreamFormat(f->audio, &spec, NULL);
        f->audio_rate = rate;
    }
    /* The guest is paced by the host clock, the device by its own, which starts
     * pulling some time after the stream opens. Keep the SDL backlog near the
     * 40 ms cushion: past 80 ms, drop incoming frames (at startup these are
     * silence) instead of letting latency build up. */
    int queued = SDL_GetAudioStreamQueued(f->audio);
    f->queued_sum += (uint64_t)queued / 4, f->queued_n++;
    if (queued > (int)(rate * 4 * 80 / 1000)) {
        f->audio_dropped += frames;
        return;
    }
    SDL_PutAudioStreamData(f->audio, lr, (int)(4 * frames));
    f->audio_frames += frames;
}

void frontend_close(frontend *f)
{
    if (f->audio) {
        fprintf(stderr, "pyro32-sdl: audio sent %llu frames to SDL, dropped %llu to bound "
                "latency, SDL queue %.0f ms on average\n",
                (unsigned long long)f->audio_frames, (unsigned long long)f->audio_dropped,
                f->queued_n ? 1000.0 * (double)f->queued_sum / (double)f->queued_n / f->audio_rate : 0.0);
        SDL_DestroyAudioStream(f->audio);
    }
    f->audio = NULL;
    if (f->texture)
        SDL_DestroyTexture(f->texture);
    if (f->renderer)
        SDL_DestroyRenderer(f->renderer);
    if (f->window)
        SDL_DestroyWindow(f->window);
    f->texture = NULL, f->renderer = NULL, f->window = NULL;
    SDL_Quit();
}
