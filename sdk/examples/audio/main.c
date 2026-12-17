#include <pyro/audio.h>
#include <pyro/time.h>

static unsigned ring[64];

int main(void) {
    unsigned samples[64];
    pyro_audio_ring audio;
    if (pyro_audio_init(&audio, ring, 63, 8000)) return 1;
    if (!pyro_audio_init(&audio, ring, 64, 8000)) return 2;
    for (int i=0; i<64; ++i) {
        short sample = i % 16 < 8 ? 4000 : -4000;
        samples[i] = pyro_audio_stereo(sample, -sample);
    }
    if (pyro_audio_queue(&audio, samples, 64) != 64) return 3;
    if (pyro_audio_queue(&audio, samples, 1) != 0) return 4;
    pyro_audio_play();
    pyro_sleep_ms(8);
    pyro_audio_stop();
    return pyro_read(PYRO_AUDIO_READ) == 64 &&
           pyro_read(PYRO_AUDIO_UNDERRUN) == 0 ? 0 : 5;
}
