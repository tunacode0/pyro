/* Native Doom music: a MUS sequencer driving a fixed-point two-operator FM
 * synthesiser modelled on the OPL2 and DMX's GENMIDI instruments. Integer
 * only and deterministic: the output depends only on the inputs and the
 * number of frames rendered. See emu/audio/README.md. */
#ifndef PYRO_OPL_MUSIC_H
#define PYRO_OPL_MUSIC_H

#define MUS_VOICES 9                  /* OPL2 channels */

/* GENMIDI lump ("#OPL_II#", 175 instruments). Returns 0 on success. */
int mus_init(const unsigned char *genmidi, unsigned length);
/* Start a MUS lump; the data must stay valid while it plays. 0 on success. */
int mus_play(const unsigned char *mus, unsigned length, int looping);
void mus_stop(void);
void mus_pause(int paused);
void mus_volume(int volume);          /* 0..127, Doom's music volume */
int mus_playing(void);
/* Add n mono frames of music to both sides of a stereo int mix. */
void mus_render(int *mix, unsigned n);

typedef struct {
    unsigned ticks;                   /* 140 Hz ticks since mus_play */
    unsigned events;                  /* events executed */
    unsigned loops;                   /* times the score wrapped */
    unsigned notes;                   /* note-on events */
    unsigned stolen;                  /* notes that took a busy voice */
    unsigned voice_frames;            /* voice x frames synthesised (cost) */
} mus_stats_t;
extern mus_stats_t mus_stats;

#endif
