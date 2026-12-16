// Verify the macOS SDL3 ABI without opening a window or polling devices.
#include <SDL3/SDL.h>
#include <stdio.h>

int main(void) {
    if (SDL_GetVersion() != SDL_VERSION) return 1;
    SDL_Surface *s = SDL_CreateSurface(640, 400, SDL_PIXELFORMAT_XRGB8888);
    if (!s) return 2;
    SDL_Renderer *r = SDL_CreateSoftwareRenderer(s);
    if (!r) return 3;
    SDL_Texture *t = SDL_CreateTexture(r, SDL_PIXELFORMAT_XRGB8888,
                                      SDL_TEXTUREACCESS_STREAMING, 640, 400);
    if (!t || !SDL_UpdateTexture(t, NULL, s->pixels, s->pitch)) return 4;
    SDL_DestroyTexture(t);
    SDL_DestroyRenderer(r);
    SDL_DestroySurface(s);
    printf("SDL3 %d: offline software renderer and streaming texture OK\n", SDL_GetVersion());
    return 0;
}
