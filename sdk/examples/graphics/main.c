/* Draws three frames of a moving gradient with a bouncing box: pyro/video.h
 * and pyro/time.h. Run with --sdl to see it; headless runs give frame hashes. */
#include <stdio.h>
#include <pyro/video.h>
#include <pyro/time.h>

static unsigned frame[PYRO_SCREEN_W * PYRO_SCREEN_H];

static void draw(int t)
{
    for (int y = 0; y < PYRO_SCREEN_H; y++)
        for (int x = 0; x < PYRO_SCREEN_W; x++)
            frame[y * PYRO_SCREEN_W + x] = PYRO_RGB((x + t * 8) & 255, (y * 255) / PYRO_SCREEN_H, 128);
    int bx = 20 + t * 40, by = 60 + t * 20;
    for (int y = by; y < by + 40; y++)
        for (int x = bx; x < bx + 40; x++)
            frame[y * PYRO_SCREEN_W + x] = PYRO_RGB(255, 255, 255);
}

int main(void)
{
    pyro_set_title("Pyro SDK graphics example");
    unsigned start = pyro_ticks_ms();
    for (int t = 0; t < 3; t++) {
        draw(t);
        pyro_present(frame);
        pyro_sleep_ms(500);
    }
    unsigned sum = 0;
    for (unsigned i = 0; i < PYRO_SCREEN_W * PYRO_SCREEN_H; i++)
        sum = sum * 31 + frame[i];
    printf("3 frames presented, last frame checksum %08x, slept %s\n", sum,
           pyro_ticks_ms() - start >= 1500 ? "at least 1500 ms" : "too little");
    return 0;
}
