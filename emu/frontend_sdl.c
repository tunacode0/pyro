/* SDL3 window and keyboard. Presents the guest framebuffer (bytes B,G,R,X) as a BGRX32
 * texture and turns key events into Doom key codes for the KEY register. */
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
        SDL_Texture *t = SDL_CreateTexture(f->renderer, SDL_PIXELFORMAT_BGRX32,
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

void frontend_close(frontend *f)
{
    if (f->texture)
        SDL_DestroyTexture(f->texture);
    if (f->renderer)
        SDL_DestroyRenderer(f->renderer);
    if (f->window)
        SDL_DestroyWindow(f->window);
    f->texture = NULL, f->renderer = NULL, f->window = NULL;
    SDL_Quit();
}
