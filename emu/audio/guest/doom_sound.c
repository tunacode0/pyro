/* DoomGeneric sound and music modules for the Pyro audio ring. Decoding,
 * resampling, panning, FM music synthesis (opl_music.c) and mixing all run
 * natively on Pyro-32; the host only plays the finished frames. */
#include "doomtype.h"
#include "i_sound.h"
#include "m_misc.h"
#include "w_wad.h"
#include "z_zone.h"
#include "pcm.h"
#include "opl_music.h"

#define RATE      11025          /* native rate of the shareware effects */
#define RING      4096           /* frames, 372 ms */
#define LATENCY   1536           /* frames kept queued ahead of playback, 139 ms */
#define CHANNELS  16
#define BLOCK     256            /* frames mixed per pass */

typedef struct {
    const unsigned char *data;   /* unsigned 8-bit samples */
    unsigned length;             /* samples */
    unsigned step;               /* 16.16 source samples per output frame */
} sound_t;

typedef struct {
    const sound_t *sound;        /* NULL: idle */
    unsigned pos;                /* 16.16 */
    int left, right;             /* 0..254 */
} channel_t;

static short ring[2 * RING];
static int mix[2 * BLOCK];
static channel_t channels[CHANNELS];
static boolean use_prefix, running, music;
void pyro_sound_pump(void);

int use_libsamplerate = 0;          /* bound by m_config.c with FEATURE_SOUND */
float libsamplerate_scale = 0.65f;
void I_InitTimidityConfig(void) {}

static snddevice_t devices[] = {SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS,
                                SNDDEVICE_WAVEBLASTER, SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32};

/* Effects and music share one stream, opened by whichever starts first
 * (-nosfx and -nomusic each disable one module). */
static boolean open_stream(void)
{
    if (!running) {
        running = pcm_open(RATE, ring, RING, 0) == 0;
        pyro_sound_pump();  /* queue silence to cover the rest of startup */
    }
    return running;
}

static boolean Init(boolean use_sfx_prefix)
{
    use_prefix = use_sfx_prefix;
    return open_stream();
}

static void Shutdown(void)
{
    if (running)
        pcm_close();
    running = false;
}

static int GetSfxLumpNum(sfxinfo_t *sfx)
{
    char name[9];
    if (sfx->link)
        sfx = sfx->link;
    if (use_prefix)
        M_snprintf(name, sizeof name, "ds%s", sfx->name);
    else
        M_StringCopy(name, sfx->name, sizeof name);
    return W_CheckNumForName(name);
}

/* DMX format 3: u16 format, u16 rate, u32 length, then samples whose first
 * and last 16 bytes DMX skips. Short or malformed lumps play as silence. */
static const sound_t *load(sfxinfo_t *sfx)
{
    if (sfx->link)
        sfx = sfx->link;
    if (sfx->driver_data)
        return sfx->driver_data;
    if (sfx->lumpnum < 0)
        return NULL;
    const unsigned char *d = W_CacheLumpNum(sfx->lumpnum, PU_STATIC);
    unsigned size = W_LumpLength(sfx->lumpnum);
    if (size < 8 || d[0] != 3 || d[1] != 0)
        return NULL;
    unsigned rate = d[2] | d[3] << 8;
    unsigned length = d[4] | d[5] << 8 | d[6] << 16 | (unsigned)d[7] << 24;
    if (length > size - 8 || length <= 48 || !rate)
        return NULL;
    sound_t *s = Z_Malloc(sizeof *s, PU_STATIC, NULL);
    s->data = d + 8 + 16;
    s->length = length - 32 > 65535 ? 65535 : length - 32;   /* 16.16 positions */
    s->step = (rate << 16) / RATE;
    sfx->driver_data = s;
    return s;
}

static void UpdateSoundParams(int channel, int vol, int sep)
{
    if (channel < 0 || channel >= CHANNELS)
        return;
    if (sep < 0) sep = 0;
    if (sep > 254) sep = 254;
    if (vol < 0) vol = 0;
    if (vol > 127) vol = 127;
    channels[channel].left = (254 - sep) * vol / 127;
    channels[channel].right = sep * vol / 127;
}

static int StartSound(sfxinfo_t *sfx, int channel, int vol, int sep)
{
    if (!running || channel < 0 || channel >= CHANNELS)
        return -1;
    const sound_t *s = load(sfx);
    channels[channel].sound = s;
    channels[channel].pos = 0;
    UpdateSoundParams(channel, vol, sep);
    return s ? channel : -1;
}

static void StopSound(int channel)
{
    if (channel >= 0 && channel < CHANNELS)
        channels[channel].sound = NULL;
}

static boolean SoundIsPlaying(int channel)
{
    return channel >= 0 && channel < CHANNELS && channels[channel].sound != NULL;
}

static void mix_block(unsigned n)
{
    for (unsigned i = 0; i < 2 * n; i++)
        mix[i] = 0;
    for (int c = 0; c < CHANNELS; c++) {
        channel_t *ch = &channels[c];
        const sound_t *s = ch->sound;
        if (!s)
            continue;
        unsigned pos = ch->pos, end = s->length << 16, i = 0;
        int left = ch->left, right = ch->right;
        for (; i < n && pos < end; i++, pos += s->step) {
            int v = s->data[pos >> 16] - 128;
            mix[2 * i] += v * left;
            mix[2 * i + 1] += v * right;
        }
        ch->pos = pos;
        if (pos >= end)
            ch->sound = NULL;
    }
    if (music)
        mus_render(mix, n);
    short *f = pcm_frame(0);
    for (unsigned i = 0; i < 2 * n; i++) {
        int v = mix[i];
        f[i] = (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
    pcm_commit(n);
}

/* Keep LATENCY frames queued. Called once per game frame and on every present. */
void pyro_sound_pump(void)
{
    if (!running)
        return;
    unsigned queued = pcm_queued();
    while (queued < LATENCY) {
        unsigned n = LATENCY - queued;
        unsigned contiguous = pcm_contiguous();
        if (n > BLOCK)
            n = BLOCK;
        if (n > contiguous)
            n = contiguous;     /* mix_block writes one span; wrap on the next pass */
        mix_block(n);
        queued += n;
    }
}

static void CacheSounds(sfxinfo_t *sounds, int num_sounds) { (void)sounds, (void)num_sounds; }

sound_module_t DG_sound_module = {
    devices, sizeof devices / sizeof *devices, Init, Shutdown, GetSfxLumpNum,
    pyro_sound_pump, UpdateSoundParams, StartSound, StopSound, SoundIsPlaying, CacheSounds,
};

/* Music: MUS lumps played by the native FM synthesiser with the IWAD's
 * GENMIDI instruments, mixed into the same blocks as the effects. */
typedef struct { const unsigned char *data; unsigned length; } song_t;

static boolean MusicInit(void)
{
    int lump = W_CheckNumForName("GENMIDI");
    if (lump < 0 || !open_stream())
        return false;
    music = mus_init(W_CacheLumpNum(lump, PU_STATIC), W_LumpLength(lump)) == 0;
    return music;
}

static void MusicShutdown(void) { mus_stop(); }
static void SetMusicVolume(int volume) { mus_volume(volume); }
static void PauseMusic(void) { mus_pause(1); }
static void ResumeMusic(void) { mus_pause(0); }

static void *RegisterSong(void *data, int len)
{
    song_t *song = Z_Malloc(sizeof *song, PU_STATIC, NULL);
    song->data = data;
    song->length = len < 0 ? 0 : (unsigned)len;
    return song;
}

static void UnRegisterSong(void *handle)
{
    if (handle)
        Z_Free(handle);
}

static void PlaySong(void *handle, boolean looping)
{
    const song_t *song = handle;
    if (music && song)
        mus_play(song->data, song->length, looping);
}

static void StopSong(void) { mus_stop(); }
static boolean MusicIsPlaying(void) { return mus_playing() != 0; }
static void Poll(void) { pyro_sound_pump(); }   /* the only update hook under -nosfx */

music_module_t DG_music_module = {
    devices, sizeof devices / sizeof *devices, MusicInit, MusicShutdown, SetMusicVolume,
    PauseMusic, ResumeMusic, RegisterSong, UnRegisterSong, PlaySong, StopSong,
    MusicIsPlaying, Poll,
};
