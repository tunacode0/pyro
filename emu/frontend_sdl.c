/* SDL3 window, keyboard and game controllers and audio. Presents the guest framebuffer
 * (bytes B,G,R,X) as a BGRX32 texture and turns key, button and stick events
 * into Doom key codes for the KEY register. */
#include "frontend.h"
#include "host.h"

#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

enum {                          /* Doom key codes (doomkeys.h) used below */
    K_TAB = 9, K_ENTER = 13, K_ESCAPE = 27, K_BACKSPACE = 0x7f,
    K_STRAFE_L = 0xa0, K_STRAFE_R = 0xa1, K_USE = 0xa2, K_FIRE = 0xa3,
    K_LEFT = 0xac, K_UP = 0xad, K_RIGHT = 0xae, K_DOWN = 0xaf,
    K_RSHIFT = 0x80 + 0x36, K_RALT = 0x80 + 0x38, K_HOME = 0x80 + 0x47, K_PGUP = 0x80 + 0x49,
    K_END = 0x80 + 0x4f, K_PGDN = 0x80 + 0x51, K_INS = 0x80 + 0x52, K_DEL = 0x80 + 0x53,
    K_PAUSE = 0xff,
};

#define MAX_PADS 4

typedef struct {
    SDL_Gamepad *pad;
    SDL_JoystickID id;
    uint8_t held[256];          /* sources (buttons, stick directions) holding each key */
    int8_t axis[SDL_GAMEPAD_AXIS_COUNT];    /* -1, 0, 1: direction currently pressed */
} pad_state;

struct frontend {
    pyro_platform *p;
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    unsigned width;
    uint8_t keyboard[256];      /* Doom keys held on the keyboard, released on focus loss */
    uint8_t sent[256];          /* key state last given to the guest */
    pad_state pads[MAX_PADS];
    SDL_AudioStream *audio;     /* opened on the first audio frames */
    int audio_failed;
    uint32_t audio_rate;
    uint64_t audio_frames, audio_dropped;  /* frames queued to SDL; dropped for latency */
    uint64_t queued_sum, queued_n;         /* SDL-side backlog, sampled per put */
    float gain;
};

const char frontend_name[] = "pyro32-sdl";
const int frontend_realtime_default = 1;
const char *const frontend_config = "pyro32-sdl.cfg";

/* US-layout characters by physical key, for keys whose keycode on the active
 * layout is not ASCII (e.g. Turkish ı ş ğ, German ö ä ü), so every key reaches the
 * guest. Keys that produce ASCII keep the layout's own character. */
static int us_key(SDL_Scancode s)
{
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z)
        return 'a' + (int)(s - SDL_SCANCODE_A);
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9)
        return '1' + (int)(s - SDL_SCANCODE_1);
    switch (s) {
    case SDL_SCANCODE_0: return '0';
    case SDL_SCANCODE_MINUS: return '-';
    case SDL_SCANCODE_EQUALS: return '=';
    case SDL_SCANCODE_LEFTBRACKET: return '[';
    case SDL_SCANCODE_RIGHTBRACKET: return ']';
    case SDL_SCANCODE_BACKSLASH: case SDL_SCANCODE_NONUSBACKSLASH: return '\\';
    case SDL_SCANCODE_SEMICOLON: return ';';
    case SDL_SCANCODE_APOSTROPHE: return '\'';
    case SDL_SCANCODE_GRAVE: return '`';
    case SDL_SCANCODE_COMMA: return ',';
    case SDL_SCANCODE_PERIOD: return '.';
    case SDL_SCANCODE_SLASH: return '/';
    default: return -1;
    }
}

static int doom_key(SDL_Keycode k, SDL_Scancode s)
{
    switch (s) {                /* keypad by position, as Doom's KEYP_ codes */
    case SDL_SCANCODE_KP_8: return K_UP;
    case SDL_SCANCODE_KP_2: return K_DOWN;
    case SDL_SCANCODE_KP_4: return K_LEFT;
    case SDL_SCANCODE_KP_6: return K_RIGHT;
    case SDL_SCANCODE_KP_7: return K_HOME;
    case SDL_SCANCODE_KP_9: return K_PGUP;
    case SDL_SCANCODE_KP_1: return K_END;
    case SDL_SCANCODE_KP_3: return K_PGDN;
    case SDL_SCANCODE_KP_5: return '5';
    case SDL_SCANCODE_KP_PLUS: return '+';
    case SDL_SCANCODE_KP_MINUS: return '-';
    case SDL_SCANCODE_KP_MULTIPLY: return '*';
    case SDL_SCANCODE_KP_DIVIDE: return '/';
    case SDL_SCANCODE_KP_EQUALS: return '=';
    case SDL_SCANCODE_KP_ENTER: return K_ENTER;
    default: break;
    }
    switch (k) {
    case SDLK_RETURN: return K_ENTER;
    case SDLK_ESCAPE: return K_ESCAPE;
    case SDLK_TAB: return K_TAB;
    case SDLK_BACKSPACE: return K_BACKSPACE;
    case SDLK_UP: return K_UP;
    case SDLK_DOWN: return K_DOWN;
    case SDLK_LEFT: return K_LEFT;
    case SDLK_RIGHT: return K_RIGHT;
    case SDLK_LCTRL: case SDLK_RCTRL: return K_FIRE;
    case SDLK_SPACE: return K_USE;
    case SDLK_LSHIFT: case SDLK_RSHIFT: return K_RSHIFT;
    case SDLK_LALT: case SDLK_RALT: return K_RALT;
    case SDLK_HOME: return K_HOME;
    case SDLK_END: return K_END;
    case SDLK_PAGEUP: return K_PGUP;
    case SDLK_PAGEDOWN: return K_PGDN;
    case SDLK_INSERT: return K_INS;
    case SDLK_DELETE: return K_DEL;
    case SDLK_PAUSE: return K_PAUSE;
    case SDLK_F11: return 0x80 + 0x57;
    case SDLK_F12: return 0x80 + 0x58;
    default:
        if (k >= SDLK_F1 && k <= SDLK_F10)
            return 0x80 + 0x3b + (int)(k - SDLK_F1);
        if (k > ' ' && k < 0x7f) /* SDL3 keycodes of printable keys are lowercase ASCII */
            return (int)k;
        return us_key(s);
    }
}

/* Give the guest the combined keyboard and controller state of one key. */
static void update(frontend *f, int code)
{
    if (code <= 0 || code > 255)
        return;
    uint8_t down = f->keyboard[code];
    for (int i = 0; i < MAX_PADS; i++)
        down |= f->pads[i].held[code] != 0;
    if (f->sent[code] != down) {
        f->sent[code] = down;
        pyro_platform_key(f->p, down, (uint8_t)code);
    }
}

static void keyboard(frontend *f, int code, int pressed)
{
    if (code > 0 && code < 256) {
        f->keyboard[code] = (uint8_t)pressed;
        update(f, code);
    }
}

/* Controller layout. SDL names face buttons by position: south is A on Xbox and
 * cross on PlayStation. Up to two Doom keys per button. */
static void button_keys(SDL_GamepadButton b, int k[2])
{
    k[0] = k[1] = 0;
    switch (b) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: k[0] = K_UP; break;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: k[0] = K_DOWN; break;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: k[0] = K_LEFT; break;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: k[0] = K_RIGHT; break;
    case SDL_GAMEPAD_BUTTON_SOUTH: k[0] = K_USE, k[1] = K_ENTER; break;  /* use; menu select */
    case SDL_GAMEPAD_BUTTON_EAST: k[0] = K_BACKSPACE; break;             /* menu back */
    case SDL_GAMEPAD_BUTTON_WEST: k[0] = K_FIRE; break;
    case SDL_GAMEPAD_BUTTON_NORTH: k[0] = K_TAB; break;                  /* automap */
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: k[0] = K_STRAFE_L; break;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: k[0] = K_STRAFE_R; break;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: k[0] = K_RSHIFT; break;          /* run */
    case SDL_GAMEPAD_BUTTON_START: k[0] = K_ESCAPE; break;
    case SDL_GAMEPAD_BUTTON_BACK: k[0] = 'y'; break;                     /* confirm prompts */
    default: break;
    }
}

static void hold(frontend *f, pad_state *s, int code, int pressed)
{
    if (code <= 0 || code > 255)
        return;
    if (pressed)
        s->held[code]++;
    else if (s->held[code])
        s->held[code]--;
    update(f, code);
}

/* Sticks and triggers act as keys, with hysteresis so a stick resting near the
 * threshold does not chatter. */
static void axis(frontend *f, pad_state *s, SDL_GamepadAxis a, int value)
{
    static const int keys[SDL_GAMEPAD_AXIS_COUNT][2] = {
        [SDL_GAMEPAD_AXIS_LEFTX] = {K_STRAFE_L, K_STRAFE_R},
        [SDL_GAMEPAD_AXIS_LEFTY] = {K_UP, K_DOWN},
        [SDL_GAMEPAD_AXIS_RIGHTX] = {K_LEFT, K_RIGHT},
        [SDL_GAMEPAD_AXIS_LEFT_TRIGGER] = {0, K_RSHIFT},
        [SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = {0, K_FIRE},
    };
    if ((int)a < 0 || a >= SDL_GAMEPAD_AXIS_COUNT)
        return;
    int trigger = a == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || a == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
    int on = trigger ? 12000 : 16000, off = trigger ? 8000 : 12000;
    int dir = s->axis[a];
    if (dir && value * dir < off)
        dir = 0;
    if (!dir && (value > on || value < -on))
        dir = value > 0 ? 1 : -1;
    if (dir == s->axis[a])
        return;
    if (s->axis[a])
        hold(f, s, keys[a][s->axis[a] > 0], 0);
    s->axis[a] = (int8_t)dir;
    if (dir)
        hold(f, s, keys[a][dir > 0], 1);
}

static pad_state *find_pad(frontend *f, SDL_JoystickID id)
{
    for (int i = 0; i < MAX_PADS; i++)
        if (f->pads[i].pad && f->pads[i].id == id)
            return &f->pads[i];
    return NULL;
}

static void pad_added(frontend *f, SDL_JoystickID id)
{
    if (find_pad(f, id))
        return;
    for (int i = 0; i < MAX_PADS; i++)
        if (!f->pads[i].pad) {
            pad_state *s = &f->pads[i];
            memset(s, 0, sizeof *s);
            if (!(s->pad = SDL_OpenGamepad(id))) {
                fprintf(stderr, "pyro32-sdl: controller: %s\n", SDL_GetError());
                return;
            }
            s->id = id;
            const char *name = SDL_GetGamepadName(s->pad);
            fprintf(stderr, "pyro32-sdl: controller connected: %s\n", name ? name : "?");
            return;
        }
}

static void pad_removed(frontend *f, SDL_JoystickID id)
{
    pad_state *s = find_pad(f, id);
    if (!s)
        return;
    SDL_CloseGamepad(s->pad);
    s->pad = NULL;
    for (int c = 0; c < 256; c++)
        if (s->held[c]) {
            s->held[c] = 0;
            update(f, c);
        }
}

static int is_fullscreen(frontend *f)
{
    return (SDL_GetWindowFlags(f->window) & SDL_WINDOW_FULLSCREEN) != 0;
}

static void set_fullscreen(frontend *f, int on)
{
    if (!SDL_SetWindowFullscreen(f->window, on))       /* borderless desktop fullscreen */
        fprintf(stderr, "pyro32-sdl: fullscreen: %s\n", SDL_GetError());
    if (on)
        SDL_HideCursor();
    else
        SDL_ShowCursor();
}

frontend *frontend_open(pyro_platform *p, const frontend_options *o)
{
    static frontend f;
    f.p = p;
    f.gain = 1.0f;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "pyro32-sdl: SDL_Init: %s\n", SDL_GetError());
        return NULL;
    }
    if (o->gamepad && !SDL_InitSubSystem(SDL_INIT_GAMEPAD))
        fprintf(stderr, "pyro32-sdl: controllers unavailable: %s\n", SDL_GetError());
    if (!SDL_CreateWindowAndRenderer("Pyro-32", PYRO_FB_WIDTH * o->scale, PYRO_FB_HEIGHT * o->scale,
                                     SDL_WINDOW_RESIZABLE, &f.window, &f.renderer)) {
        fprintf(stderr, "pyro32-sdl: window: %s\n", SDL_GetError());
        SDL_Quit();
        return NULL;
    }
    SDL_SetRenderLogicalPresentation(f.renderer, PYRO_FB_WIDTH, PYRO_FB_HEIGHT,
                                     o->integer_scale ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE
                                                      : SDL_LOGICAL_PRESENTATION_LETTERBOX);
    if (o->fullscreen)
        set_fullscreen(&f, 1);
    SDL_SetRenderDrawColor(f.renderer, 0, 0, 0, 255);
    SDL_RenderClear(f.renderer);
    SDL_RenderPresent(f.renderer);
    return &f;
}

static void fatal(frontend *f, const char *what)
{
    char why[300];
    snprintf(why, sizeof why, "%s: %s", what, SDL_GetError());
    fprintf(stderr, "pyro32-sdl: %s\n", why);
    frontend_alert(f, why);
    exit(2);
}

void frontend_present(frontend *f, const uint8_t *xrgb)
{
    if (!f->texture || f->width != f->p->width) {
        SDL_Texture *t = SDL_CreateTexture(f->renderer, SDL_PIXELFORMAT_BGRX32,
                                           SDL_TEXTUREACCESS_STREAMING, f->p->width, f->p->height);
        if (!t || !SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST))
            fatal(f, "SDL texture");
        if (f->texture) SDL_DestroyTexture(f->texture);
        f->texture = t;
        f->width = f->p->width;
    }
    if (!SDL_UpdateTexture(f->texture, NULL, xrgb, 4*f->width) ||
        !SDL_RenderClear(f->renderer) ||
        !SDL_RenderTexture(f->renderer, f->texture, NULL, NULL) ||
        !SDL_RenderPresent(f->renderer))
        fatal(f, "SDL present");
}

void frontend_title(frontend *f, const char *title)
{
    char text[300];
    snprintf(text, sizeof text, "Pyro-32 — %s", title);
    SDL_SetWindowTitle(f->window, text);
}

int frontend_poll(frontend *f)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_EVENT_QUIT:
            return 0;
        case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP:
            if (e.key.repeat)
                break;
            /* Alt+Enter (Cmd+Enter on macOS) toggles fullscreen and is not passed on. */
            if (e.key.key == SDLK_RETURN && (e.key.mod & (SDL_KMOD_ALT | SDL_KMOD_GUI))) {
                if (e.type == SDL_EVENT_KEY_DOWN)
                    set_fullscreen(f, !is_fullscreen(f));
                break;
            }
            keyboard(f, doom_key(e.key.key, e.key.scancode), e.type == SDL_EVENT_KEY_DOWN);
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            for (int c = 0; c < 256; c++)
                keyboard(f, c, 0);
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            pad_added(f, e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            pad_removed(f, e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP: {
            pad_state *s = find_pad(f, e.gbutton.which);
            int k[2];
            if (!s)
                break;
            button_keys((SDL_GamepadButton)e.gbutton.button, k);
            hold(f, s, k[0], e.gbutton.down);
            hold(f, s, k[1], e.gbutton.down);
            break;
        }
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            pad_state *s = find_pad(f, e.gaxis.which);
            if (s)
                axis(f, s, (SDL_GamepadAxis)e.gaxis.axis, e.gaxis.value);
            break;
        }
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
    for (int i = 0; i < MAX_PADS; i++)
        if (f->pads[i].pad) {
            SDL_CloseGamepad(f->pads[i].pad);
            f->pads[i].pad = NULL;
        }
    if (f->texture)
        SDL_DestroyTexture(f->texture);
    if (f->renderer)
        SDL_DestroyRenderer(f->renderer);
    if (f->window)
        SDL_DestroyWindow(f->window);
    f->texture = NULL, f->renderer = NULL, f->window = NULL;
    SDL_Quit();
}

/* A dialog only when stderr is probably not seen (started from Explorer, Finder or a
 * desktop launcher). Never under SDL's headless video drivers or with
 * PYRO32_NO_DIALOGS set, so scripted and CI runs cannot block on it. */
void frontend_alert(frontend *f, const char *message)
{
    const char *driver = SDL_GetHint(SDL_HINT_VIDEO_DRIVER), *off = getenv("PYRO32_NO_DIALOGS");
    if (!host_stderr_unseen() || (off && *off) ||
        (driver && (!strcmp(driver, "dummy") || !strcmp(driver, "offscreen"))))
        return;
    if (f && f->window && is_fullscreen(f))
        set_fullscreen(f, 0);
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Pyro-32", message, f ? f->window : NULL))
        fprintf(stderr, "pyro32-sdl: cannot show the error dialog: %s\n", SDL_GetError());
}
