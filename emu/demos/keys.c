// Keyboard: drain the event queue once per frame and echo each event.
// Presents a black frame per loop so scripted keys (--key FRAME:NAME) arrive.
#include <stdio.h>
#include <pyro_platform.h>

int main(void) {
    printf("press keys, Escape quits\n");
    for (;;) {
        unsigned event;
        while ((event = pyro_read(PYRO_KEY)) & 0x80000000u) {
            unsigned key = event & 255, down = event >> 8 & 1;
            printf("%s %u\n", down ? "down" : "up", key);
            if (down && key == 27) return 0;
        }
        pyro_write(PYRO_PRESENT, PYRO_FB_BASE);
        pyro_write(PYRO_SLEEP, 16);
    }
}
