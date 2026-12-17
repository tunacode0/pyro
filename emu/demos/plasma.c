// Framebuffer, keyboard and timer together: an animated pattern with a box
// steered by the arrow keys. Escape quits and prints the frame rate.
#include <stdio.h>
#include <pyro_platform.h>

#define W 640
#define H 400

int main(void) {
    unsigned *fb = (unsigned *)PYRO_FB_BASE;
    int bx = 300, by = 180, dx = 0, dy = 0;
    unsigned start = pyro_read(PYRO_TICKS);
    const char *title = "plasma: arrows move the box, Escape quits";
    pyro_write(PYRO_TITLE, (unsigned)title);
    for (int frame = 0;; ++frame) {
        unsigned event;
        while ((event = pyro_read(PYRO_KEY)) & 0x80000000u) {
            int down = event >> 8 & 1, key = event & 255, step = down ? 4 : 0;
            if (key == 27 && down) {
                unsigned ms = pyro_read(PYRO_TICKS) - start;
                printf("%d frames in %u ms\n", frame, ms);
                return 0;
            }
            if (key == 0xac) dx = -step;
            if (key == 0xae) dx = step;
            if (key == 0xad) dy = -step;
            if (key == 0xaf) dy = step;
        }
        bx += dx;
        by += dy;
        if (bx < 0) bx = 0;
        if (bx > W - 40) bx = W - 40;
        if (by < 0) by = 0;
        if (by > H - 40) by = H - 40;
        int t = frame * 3;
        for (int y = 0; y < H; ++y) {
            unsigned *row = fb + y * W;
            unsigned g = (unsigned)(y + t) & 255;
            for (int x = 0; x < W; ++x)
                row[x] = ((unsigned)(x + t) & 255) << 16 | g << 8 | ((unsigned)(x ^ y) & 255);
        }
        for (int y = by; y < by + 40; ++y)
            for (int x = bx; x < bx + 40; ++x)
                fb[y * W + x] = 0xffffff;
        pyro_write(PYRO_PRESENT, PYRO_FB_BASE);
    }
}
