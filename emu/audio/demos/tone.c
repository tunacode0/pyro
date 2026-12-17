/* Triangle-wave notes generated on Pyro: two rates, volume control, draining
 * and a deliberate underrun. Prints the device counters after each part.
 * audio_check.py rebuilds every sample in Python and compares the capture. */
#include <stdio.h>
#include "../guest/pcm.h"

#define RING 2048
static short ring[2 * RING];

static unsigned rate, step, phase, length, made;

static void note(unsigned r, unsigned freq, unsigned frames)
{
    rate = r;
    step = (unsigned)(((unsigned long long)freq << 32) / r);
    phase = 0;
    length = frames;
    made = 0;
}

/* Left: triangle with a 256-frame attack and release. Right: inverted, half level. */
static void next_frame(short *f)
{
    int x = (int)(phase >> 16);
    int tri = x < 32768 ? 2 * x - 32768 : 98303 - 2 * x;
    int left = length - made;
    int env = made < 256 ? (int)made : left < 256 ? left : 256;
    int s = (tri * env) >> 10;
    f[0] = (short)s;
    f[1] = (short)(-s >> 1);
    phase += step;
    made++;
}

/* Fill the whole ring, start, then keep it topped up until the note ends. */
static void play(unsigned r, unsigned freq, unsigned frames, unsigned volume, unsigned stall_ms)
{
    note(r, freq, frames);
    unsigned pre = frames < RING ? frames : RING;
    if (stall_ms)
        pre = frames / 2;
    for (unsigned i = 0; i < pre; i++)
        next_frame(&ring[2 * i]);
    pyro_write(PYRO_AUDIO_VOLUME, volume);
    if (pcm_open(r, ring, RING, pre)) {
        printf("no audio device\n");
        return;
    }
    if (stall_ms)
        pyro_write(PYRO_SLEEP, stall_ms);       /* starve the device */
    while (made < length) {
        unsigned space = pcm_space(), n = 0;
        if (!space) {
            pyro_write(PYRO_SLEEP, 1);
            continue;
        }
        for (; n < space && made < length; n++)
            next_frame(pcm_frame(n));
        pcm_commit(n);
    }
    pcm_drain();
    pcm_close();
    printf("note rate %u freq %u frames %u volume %u read %u underrun %u time %u\n", r, freq,
           frames, volume, pyro_read(PYRO_AUDIO_READ), pyro_read(PYRO_AUDIO_UNDERRUN),
           pyro_read(PYRO_AUDIO_TIME));
}

int main(void)
{
    if (pyro_read(PYRO_AUDIO_ID) != PYRO_AUDIO_MAGIC) {
        printf("no audio device\n");
        return 1;
    }
    static const unsigned scale[] = {262, 330, 392, 523};
    for (int i = 0; i < 4; i++)
        play(22050, scale[i], 22050 / 4, 256, 0);
    play(22050, 660, 22050 / 4, 128, 0);        /* half volume */
    play(44100, 880, 44100 / 4, 256, 0);        /* new rate */
    play(22050, 440, 4000, 256, 100);           /* 100 ms stall: underrun mid-note */
    return 0;
}
