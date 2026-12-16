// Guest side only. The host supplies the MMIO contract in docs/PLATFORM_SPEC.md.
#include "doomgeneric.h"
#include <pyro_platform.h>
#include <stdlib.h>

static char *args[] = {"pyro", "-iwad", "doom1.wad", NULL};

int main(void) {
    doomgeneric_Create(3, args);
    for (;;) doomgeneric_Tick();
}

void DG_Init(void) {
    // Upstream allocates an empty screen immediately before this hook.
    free(DG_ScreenBuffer);
    DG_ScreenBuffer = (pixel_t *)PYRO_FB_BASE;
}

void DG_DrawFrame(void) { pyro_write(PYRO_PRESENT, PYRO_FB_BASE); }
void DG_SleepMs(uint32_t ms) { pyro_write(PYRO_SLEEP,ms); }
uint32_t DG_GetTicksMs(void) { return pyro_read(PYRO_TICKS); }
void DG_SetWindowTitle(const char *s) { pyro_write(PYRO_TITLE,(unsigned)s); }
int DG_GetKey(int *pressed, unsigned char *key) {
    unsigned event = pyro_read(PYRO_KEY);
    if (!(event & 0x80000000u)) return 0;
    *pressed = (event >> 8) & 1;
    *key = event & 255;
    return 1;
}
