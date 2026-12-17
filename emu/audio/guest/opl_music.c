/* MUS sequencer and OPL2-style FM synthesiser, native Pyro-32 code.
 *
 * Synthesis follows the YM3812 data path in integer arithmetic: a 32-bit
 * phase per operator (top 10 bits index the wave), log-sine plus envelope
 * attenuation looked up through an exponent table, four OPL2 waveforms,
 * modulator feedback and FM or additive connection. Envelopes run in 1/256
 * octave units like the chip's and advance once per ENV_BLOCK frames, as do
 * tremolo and vibrato (the chip's shallow depths, 1 dB and 7 cents). Note
 * frequency, voice allocation and volume follow DMX's GENMIDI driver as
 * Chocolate Doom reproduces it. Tables come from gen_tables.py. */
#include "opl_music.h"
#include "opl_tables.h"

#define ENV_BLOCK 8                   /* frames per envelope step, 0.73 ms */
#define ENV_MAX   (511 << OPL_ENV)
#define CHANNELS  16
#define PERCUSSION 15
#define GAIN      2                   /* one full-scale voice: +-8168 */

enum { OFF, ATTACK, DECAY, SUSTAIN, RELEASE };

typedef struct {
    unsigned phase, inc;
    int env, stage;                   /* level << OPL_ENV: 0 loudest, ENV_MAX silent */
    int attack, decay, release, sustain;
    int ksl, level;                   /* level: TL * 4; attenuation = env + level + ksl */
    int wave, sustaining, am, vib;
    unsigned fnum, block, mult;       /* for vibrato */
} op_t;

typedef struct {
    op_t op[2];                       /* modulator, carrier */
    const unsigned char *ins;         /* GENMIDI instrument */
    int second;                       /* second voice of a double-voice instrument */
    int fb, additive;
    int fbmod, prev;
    int channel, key, note, velocity;
    int keyed, sounding;
    unsigned age;
} voice_t;

typedef struct {
    int program, volume, bend, velocity;
} channel_t;

mus_stats_t mus_stats;

static const unsigned char *genmidi;  /* 175 x 36-byte instruments */
static voice_t voices[MUS_VOICES];
static channel_t channels[CHANNELS];
static const unsigned char *score, *score_end, *pos;
static int playing, looping, paused, wait, tick_left, music_volume = 64;
static unsigned age;
static int mono[ENV_BLOCK];
static unsigned am_phase, vib_phase;  /* free-running LFOs */
static int lfo_am, lfo_vib;           /* this block: tremolo in envelope units, vibrato step */

static int u16(const unsigned char *p) { return p[0] | p[1] << 8; }
static void channel_off(int channel, int now);

int mus_init(const unsigned char *lump, unsigned length)
{
    static const char magic[] = "#OPL_II#";
    if (length < 8 + 175 * 36)
        return -1;
    for (int i = 0; i < 8; i++)
        if (lump[i] != (unsigned char)magic[i])
            return -1;
    genmidi = lump + 8;
    channel_off(-1, 1);
    return 0;
}

/* ---- operators and voices ---------------------------------------------- */

/* Envelope rate index from a 4-bit rate and the key scale rate offset. */
static int rate(int r, int rof)
{
    if (!r)
        return 0;
    r = 4 * r + rof;
    return r > 63 ? 63 : r;
}

static void op_setup(op_t *o, const unsigned char *p, unsigned fnum, unsigned block)
{
    static const unsigned char ksl_shift[4] = {8, 1, 2, 0};
    int rof = (int)(block << 1 | (fnum >> 9 & 1));
    if (!(p[0] & 0x10))
        rof >>= 2;
    o->fnum = fnum, o->block = block, o->mult = MULTX2[p[0] & 15];
    o->inc = ((fnum * OPL_KINC) << block) * o->mult;
    o->am = p[0] & 0x80;
    o->vib = p[0] & 0x40;
    o->attack = (int)ATTACK_COEF[rate(p[1] >> 4, rof)];
    o->decay = (int)DECAY_STEP[rate(p[1] & 15, rof)];
    o->release = (int)DECAY_STEP[rate(p[2] & 15, rof)];
    int sl = p[2] >> 4;
    o->sustain = (sl == 15 ? 31 : sl) << 4 << OPL_ENV;
    o->sustaining = p[0] & 0x20;
    o->wave = p[3] & 3;
    int ksl = (KSL_ROM[fnum >> 6] << 2) - (int)((8 - block) << 5);
    o->ksl = ksl < 0 ? 0 : ksl >> ksl_shift[p[4] >> 6];
}

static void op_key_on(op_t *o)
{
    o->phase = 0;
    if (o->attack >= 1 << 30)
        o->env = 0, o->stage = DECAY;
    else
        o->stage = ATTACK;
}

static void op_key_off(op_t *o)
{
    if (o->stage != OFF)
        o->stage = RELEASE;
}

static const unsigned char *voice_data(const voice_t *v) { return v->ins + 4 + 16 * v->second; }

/* DMX frequency index: 1/32 semitone steps, octaves above index 284 by block. */
static void voice_pitch(voice_t *v)
{
    const unsigned char *d = voice_data(v);
    int note = v->note;
    if (!(u16(v->ins) & 1))
        note += (short)u16(d + 14);
    while (note < 0)
        note += 12;
    while (note > 95)
        note -= 12;
    int index = 64 + 32 * note + channels[v->channel].bend;
    if (v->second)
        index += v->ins[2] / 2 - 64;
    if (index < 0)
        index = 0;
    unsigned fnum, block = 0;
    if (index < 284)
        fnum = FNUM[index];
    else {
        unsigned s = (unsigned)index - 284;
        block = s / 384;
        fnum = FNUM[284 + s % 384];
        if (block > 7)
            block = 7;
    }
    op_setup(&v->op[0], d, fnum, block);
    op_setup(&v->op[1], d + 7, fnum, block);
}

/* Carrier level from note velocity, channel volume and music volume. */
static void voice_volume(voice_t *v)
{
    const unsigned char *d = voice_data(v);
    int volume = channels[v->channel].volume * music_volume / 127;
    int midi = 2 * (VOLMAP[volume] + 1);
    int full = VOLMAP[v->velocity] * midi >> 9;
    int carrier = 0x3f - full, modulator = d[5] & 0x3f;
    if (v->additive && modulator < carrier)
        modulator = carrier;          /* an audible modulator follows the volume too */
    v->op[0].level = modulator << 2;
    v->op[1].level = carrier << 2;
}

static void voice_on(voice_t *v, int channel, int key, int velocity, const unsigned char *ins, int second)
{
    const unsigned char *d;
    v->ins = ins;
    v->second = second;
    v->channel = channel;
    v->key = key;
    v->note = u16(ins) & 1 ? ins[3] : key;
    v->velocity = velocity;
    d = voice_data(v);
    v->fb = d[6] >> 1 & 7;
    v->additive = d[6] & 1;
    v->fbmod = v->prev = 0;
    voice_pitch(v);
    voice_volume(v);
    op_key_on(&v->op[0]);
    op_key_on(&v->op[1]);
    v->keyed = v->sounding = 1;
    v->age = ++age;
}

static void voice_off(voice_t *v)
{
    op_key_off(&v->op[0]);
    op_key_off(&v->op[1]);
    v->keyed = 0;
    v->age = ++age;
}

/* A silent voice, else the longest-released one, else steal from the
 * highest channel (second voices first), oldest among equals. */
static voice_t *voice_alloc(void)
{
    voice_t *best = 0;
    for (int i = 0; i < MUS_VOICES; i++) {
        voice_t *v = &voices[i];
        if (!v->sounding)
            return v;
        if (!v->keyed && (!best || v->age < best->age))
            best = v;
    }
    if (best)
        return best;
    mus_stats.stolen++;
    best = &voices[0];
    for (int i = 1; i < MUS_VOICES; i++) {
        voice_t *v = &voices[i];
        int a = v->second << 8 | v->channel, b = best->second << 8 | best->channel;
        if (a > b || (a == b && v->age < best->age))
            best = v;
    }
    return best;
}

/* ---- sequencer --------------------------------------------------------- */

static void note_on(int channel, int key, int velocity)
{
    const unsigned char *ins;
    if (!genmidi)
        return;
    if (channel == PERCUSSION) {
        if (key < 35 || key > 81)
            return;
        ins = genmidi + 36 * (128 + key - 35);
    } else
        ins = genmidi + 36 * channels[channel].program;
    mus_stats.notes++;
    voice_on(voice_alloc(), channel, key, velocity, ins, 0);
    if (u16(ins) & 4)
        voice_on(voice_alloc(), channel, key, velocity, ins, 1);
}

static void note_off(int channel, int key)
{
    for (int i = 0; i < MUS_VOICES; i++)
        if (voices[i].keyed && voices[i].channel == channel && voices[i].key == key)
            voice_off(&voices[i]);
}

static void channel_off(int channel, int now)
{
    for (int i = 0; i < MUS_VOICES; i++) {
        voice_t *v = &voices[i];
        if (channel >= 0 && v->channel != channel)
            continue;
        if (now) {
            v->keyed = v->sounding = 0;
            v->op[0].stage = v->op[1].stage = OFF;
            v->op[0].env = v->op[1].env = ENV_MAX;   /* a key-on attacks from silence */
        }
        else if (v->keyed)
            voice_off(v);
    }
}

static void channel_update(int channel, int pitch)
{
    for (int i = 0; i < MUS_VOICES; i++) {
        voice_t *v = &voices[i];
        if (v->sounding && v->channel == channel) {
            if (pitch)
                voice_pitch(v);
            voice_volume(v);
        }
    }
}

static void channels_reset(void)
{
    for (int c = 0; c < CHANNELS; c++)
        channels[c].program = 0, channels[c].volume = 100, channels[c].bend = 0, channels[c].velocity = 127;
}

static int next(void) { return pos < score_end ? *pos++ : -1; }

/* Execute the event groups due at this tick. */
static void tick(void)
{
    mus_stats.ticks++;
    if (wait && --wait)
        return;
    while (playing && !wait) {
        int b = next(), last = b & 0x80, channel = b & 15, x, y;
        if (b < 0)
            b = 0x60, last = 0;       /* truncated score: end it */
        mus_stats.events++;
        switch (b >> 4 & 7) {
        case 0:                       /* release note */
            note_off(channel, next() & 127);
            break;
        case 1:                       /* play note */
            x = next();
            if (x & 0x80)
                channels[channel].velocity = next() & 127;
            note_on(channel, x & 127, channels[channel].velocity);
            break;
        case 2:                       /* pitch wheel, 128 = centre, +-2 semitones */
            channels[channel].bend = (next() & 255) / 2 - 64;
            channel_update(channel, 1);
            break;
        case 3:                       /* system event */
            x = next();
            if (x == 10)
                channel_off(channel, 1);
            else if (x == 11)
                channel_off(channel, 0);
            else if (x == 14) {
                channels[channel].bend = 0, channels[channel].volume = 100;
                channel_update(channel, 1);
            }
            break;
        case 4:                       /* controller */
            x = next(), y = next() & 127;
            if (x == 0)
                channels[channel].program = y;
            else if (x == 3) {
                channels[channel].volume = y;
                channel_update(channel, 0);
            }
            break;
        case 5:                       /* end of measure */
            break;
        default:                      /* score end (6) or undefined */
            if (looping) {
                pos = score;
                mus_stats.loops++;
            } else {
                playing = 0;
                channel_off(-1, 0);
            }
            last = 0;
            break;
        }
        if (last) {
            int d = 0;
            do
                x = next(), d = d << 7 | (x & 127);
            while (x > 0 && (x & 0x80));
            wait = d;
        }
    }
}

int mus_play(const unsigned char *mus, unsigned length, int loop)
{
    mus_stop();
    if (length < 16 || mus[0] != 'M' || mus[1] != 'U' || mus[2] != 'S' || mus[3] != 0x1a)
        return -1;
    unsigned len = (unsigned)u16(mus + 4), start = (unsigned)u16(mus + 6);
    if (start >= length)
        return -1;
    if (len > length - start)
        len = length - start;
    score = pos = mus + start;
    score_end = score + len;
    looping = loop;
    channels_reset();
    wait = tick_left = paused = 0;
    mus_stats.ticks = mus_stats.events = mus_stats.loops = 0;
    playing = 1;
    return 0;
}

void mus_stop(void)
{
    playing = 0;
    channel_off(-1, 1);
}

void mus_pause(int p) { paused = p; }
int mus_playing(void) { return playing; }

void mus_volume(int volume)
{
    music_volume = volume < 0 ? 0 : volume > 127 ? 127 : volume;
    for (int c = 0; c < CHANNELS; c++)
        channel_update(c, 0);
}

/* ---- synthesis --------------------------------------------------------- */

/* Advance an envelope by n frames and return its attenuation in 1/256 octaves. */
static int envelope(op_t *o, int n)
{
    int env = o->env;
    switch (o->stage) {
    case ATTACK:
        while (n-- > 0) {
            env -= o->attack * ((env >> OPL_ENV) + 32);
            if (env <= 0) {
                env = 0;
                o->stage = DECAY;
                break;
            }
        }
        break;
    case DECAY:
        env += o->decay * n;
        if (env >= o->sustain) {
            env = o->sustain;
            o->stage = o->sustaining ? SUSTAIN : RELEASE;
        }
        break;
    case RELEASE:
        env += o->release * n;
        if (env >= ENV_MAX)
            env = ENV_MAX, o->stage = OFF;
        break;
    case OFF:
        env = ENV_MAX;
        break;
    }
    o->env = env;
    int out = (env >> OPL_ENV) + o->level + o->ksl + (o->am ? lfo_am : 0);
    return (out > 511 ? 511 : out) << 3;
}

/* One operator sample: phase in 1/1024 cycles, attenuation in 1/256 octaves
 * (see gen_tables.py for the index layout). A macro: cc.py does not inline. */
#define OP_OUT(wave, phase, att) EXPS[(wave)[(phase) & 1023] + (att)]

/* Vibrato: the chip's 8-step pattern of fnum offsets, (fnum >> 7) / 2 deep. */
static unsigned vib_inc(const op_t *o)
{
    int range = (int)(o->fnum >> 7 & 7) >> 1;
    if (!(lfo_vib & 3))
        range = 0;
    else if (lfo_vib & 1)
        range >>= 1;
    if (lfo_vib & 4)
        range = -range;
    return (((o->fnum + (unsigned)range) * OPL_KINC) << o->block) * o->mult;
}

static void voice_render(voice_t *v, int n)
{
    op_t *m = &v->op[0], *c = &v->op[1];
    if (m->vib)
        m->inc = vib_inc(m);
    if (c->vib)
        c->inc = vib_inc(c);
    int matt = envelope(m, n), catt = envelope(c, n);
    if (c->stage == OFF && (!v->additive || m->stage == OFF)) {
        v->sounding = 0;
        return;
    }
    const unsigned short *mw = WAVES + 1024 * m->wave, *cw = WAVES + 1024 * c->wave;
    unsigned mp = m->phase, mi = m->inc, cp = c->phase, ci = c->inc;
    int fbmod = v->fbmod, prev = v->prev, fb = v->fb ? 1 << v->fb : 0;
    int *out = mono, *end = mono + n;
    if (v->additive)
        for (; out < end; out++) {
            int mo = OP_OUT(mw, (mp >> 22) + (unsigned)fbmod, matt);
            *out += mo + OP_OUT(cw, cp >> 22, catt);
            fbmod = (prev + mo) * fb >> 9;
            prev = mo;
            mp += mi, cp += ci;
        }
    else
        for (; out < end; out++) {
            int mo = OP_OUT(mw, (mp >> 22) + (unsigned)fbmod, matt);
            *out += OP_OUT(cw, (cp >> 22) + (unsigned)mo, catt);
            fbmod = (prev + mo) * fb >> 9;
            prev = mo;
            mp += mi, cp += ci;
        }
    m->phase = mp, c->phase = cp;
    v->fbmod = fbmod, v->prev = prev;
    mus_stats.voice_frames += (unsigned)n;
}

static void synth(int *mix, unsigned n)
{
    while (n) {
        int k = n > ENV_BLOCK ? ENV_BLOCK : (int)n, any = 0;
        unsigned tri = am_phase >> 23;            /* triangle 0..255..0 */
        lfo_am = (int)((tri < 256 ? tri : 511 - tri) * 7 >> 8);   /* 0..6: 1.1 dB */
        lfo_vib = (int)(vib_phase >> 29);
        am_phase += OPL_AM_INC * (unsigned)k;
        vib_phase += OPL_VIB_INC * (unsigned)k;
        for (int i = 0; i < k; i++)
            mono[i] = 0;
        for (int i = 0; i < MUS_VOICES; i++)
            if (voices[i].sounding)
                voice_render(&voices[i], k), any = 1;
        if (any)
            for (int i = 0; i < k; i++) {
                int s = mono[i] * GAIN;
                mix[2 * i] += s;
                mix[2 * i + 1] += s;
            }
        mix += 2 * k;
        n -= (unsigned)k;
    }
}

void mus_render(int *mix, unsigned n)
{
    if (paused)
        return;
    while (n) {
        if (tick_left <= 0) {
            if (playing)
                tick();
            tick_left += (int)OPL_TICK;
            continue;
        }
        unsigned k = ((unsigned)tick_left + 0xffff) >> 16;
        if (k > n)
            k = n;
        synth(mix, k);
        mix += 2 * k;
        n -= k;
        tick_left -= (int)(k << 16);
    }
}
