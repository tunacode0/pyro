/* Echoes keyboard events until Escape: pyro/input.h. Each loop presents a
 * frame, since the emulator's scripted keys (--key FRAME:KEY) are tied to frames. */
#include <stdio.h>
#include <pyro/input.h>
#include <pyro/time.h>
#include <pyro/video.h>

static unsigned frame[PYRO_SCREEN_W * PYRO_SCREEN_H];

static const char *name(int key)
{
    switch (key) {
    case PYRO_KEY_ENTER: return "enter";
    case PYRO_KEY_ESCAPE: return "escape";
    case PYRO_KEY_UP: return "up";
    case PYRO_KEY_DOWN: return "down";
    case PYRO_KEY_LEFT: return "left";
    case PYRO_KEY_RIGHT: return "right";
    case PYRO_KEY_USE: return "space";
    case PYRO_KEY_FIRE: return "ctrl";
    default: return 0;
    }
}

int main(void)
{
    pyro_set_title("Pyro SDK input example: press keys, Escape quits");
    for (int frames = 0; frames < 100000; frames++) {
        pyro_key_event e;
        while (pyro_key_poll(&e)) {
            const char *n = name(e.key);
            if (n)
                printf("%s %s\n", n, e.pressed ? "down" : "up");
            else
                printf("'%c' %s\n", e.key, e.pressed ? "down" : "up");
            if (e.key == PYRO_KEY_ESCAPE && !e.pressed)
                return 0;
            frame[e.key] = PYRO_RGB(255, 255, 255);
        }
        pyro_present(frame);
        pyro_sleep_ms(16);
    }
    return 1;
}
