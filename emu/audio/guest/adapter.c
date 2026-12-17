/* Guest adapter with audio: Codex's pyro32/guest.c unchanged, plus an audio
 * refill before every present so effects keep playing through screen wipes,
 * which present frames without running the sound update. */
#define DG_DrawFrame pyro_video_DrawFrame
#include "../../../pyro32/guest.c"
#undef DG_DrawFrame

void pyro_sound_pump(void);
void DG_DrawFrame(void);

void DG_DrawFrame(void)
{
    pyro_sound_pump();
    pyro_video_DrawFrame();
}
