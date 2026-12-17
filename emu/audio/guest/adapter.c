/* Guest adapter with audio: Codex's pyro32/guest.c unchanged, plus an audio
 * refill before every present so effects and music keep playing through
 * screen wipes, which present frames without running the sound update.
 * PYRO_NOMUSIC and PYRO_NOSFX pass -nomusic or -nosfx to the engine. */
#if defined(PYRO_NOMUSIC) || defined(PYRO_NOSFX)
#include "doomgeneric.h"            /* declare before the call is redirected */
static char *pyro_args[] = {"pyro", "-iwad", "doom1.wad",
#ifdef PYRO_NOMUSIC
                            "-nomusic",
#endif
#ifdef PYRO_NOSFX
                            "-nosfx",
#endif
                            0};
#define doomgeneric_Create(argc, argv) \
    doomgeneric_Create((int)(sizeof pyro_args / sizeof *pyro_args) - 1, pyro_args)
#endif
#define DG_DrawFrame pyro_video_DrawFrame
#include "../../../pyro32/guest.c"
#undef DG_DrawFrame
#undef doomgeneric_Create

void pyro_sound_pump(void);
void DG_DrawFrame(void);

void DG_DrawFrame(void)
{
    pyro_sound_pump();
    pyro_video_DrawFrame();
}
