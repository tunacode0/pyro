/* pyro32-run and pyro32-sdl: run a platform image (build/doom.hex or a demo)
 * on the virtual Pyro computer of docs/PLATFORM_SPEC.md. The frontend
 * (headless or SDL3) is chosen at link time. */
#define _DEFAULT_SOURCE
#include "audio.h"
#include "debug.h"
#include "frontend.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>

static const char usage[] =
    "usage: %s [options] image.hex\n"
    "  Loads image.hex into ROM and image.data.hex into RAM at 0 (platform ABI v1).\n"
    "  --ram BYTES          data RAM, K/M suffix (default and minimum 16M, the ABI v1 map)\n"
    "  --iwad FILE          expose FILE read-only to the guest as doom1.wad\n"
    "  --data-dir DIR       writable guest storage (default: none, writes fail with EROFS)\n"
    "  --virtual            deterministic time: cycles / clock + slept ms (pyro32-run default)\n"
    "  --realtime           host monotonic clock and real sleeps (pyro32-sdl default)\n"
    "  --frame-ms N         advance virtual time by N ms per present plus guest sleeps\n"
    "  --bench-after N      report wall FPS and retired cycles/frame after N presents\n"
    "  --clock-mhz N        virtual CPU clock (default 100)\n"
    "  --max-cycles N       stop after N cycles\n"
    "  --max-frames N       stop after N presented frames\n"
    "  --key FRAME:[+|-]KEY queue a key when frame FRAME is presented (0 = at start);\n"
    "                       KEY is a name (enter, escape, up, fire, use, f1, a, ...),\n"
    "                       + presses, - releases, neither taps\n"
    "  --dump-frame N:FILE  write presented frame N as a PNG\n"
    "  --frame-hash         print a hash of every presented frame on stderr\n"
    "  --console FILE       also copy guest console output to FILE\n"
    "  --map FILE           symbols for reports (default: image.map if present)\n"
    "  --debug              shadow call stack, stack-region and null-page checks (slower)\n"
    "  --watch NAME         log a 32-bit data symbol at each present (repeatable)\n"
    "  --profile            sample the PC and print the hottest functions at exit\n"
    "  --strict-uninit      stop at the first load of never-written RAM\n"
    "  --scale N            window scale (pyro32-sdl, default 2)\n"
    "  --no-audio           expose platform ABI v1 only (audio registers refused)\n"
    "  --audio-wav FILE     record all audio output (docs/AUDIO_SPEC.md) as a WAV file\n"
    "  --audio-hash         print a hash of all audio output at exit\n"
    "  --audio-trace        log audio READ WRITE UNDERRUN TIME at each present\n"
    "  --volume PERCENT     host playback volume, 0-100 (pyro32-sdl, after capture)\n";

typedef struct { uint64_t frame; int mode, code; } key_event; /* mode: 0 up, 1 down, 2 tap */
typedef struct { uint64_t frame; const char *path; } frame_dump;

static FILE *console_copy;
static frontend *fe;
static struct timespec start;

static double since_start(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)(t.tv_sec - start.tv_sec) + (double)(t.tv_nsec - start.tv_nsec) / 1e9;
}

/* Queue the key events scripted for a frame: presses and taps, then releases and taps. */
static void inject(pyro_platform *p, const key_event *keys, size_t n, uint64_t frame)
{
    for (int pressed = 1; pressed >= 0; pressed--)
        for (size_t k = 0; k < n; k++)
            if (keys[k].frame == frame && keys[k].mode != !pressed)
                pyro_platform_key(p, pressed, (uint8_t)keys[k].code);
}

static void console_out(void *ctx, uint8_t c)
{
    (void)ctx;
    putchar(c);
    if (c == '\n')
        fflush(stdout);
    if (console_copy)
        fputc(c, console_copy);
}

static uint32_t host_clock(void *ctx) { (void)ctx; return (uint32_t)(since_start() * 1000); }
static uint64_t host_clock_us(void *ctx) { (void)ctx; return (uint64_t)(since_start() * 1e6); }

/* Audio output: WAV capture, running hash and the frontend's playback. */
static struct {
    FILE *wav;
    uint32_t wav_rate, last_rate;
    uint64_t frames, hash, rate_changes;
} out = {NULL, 0, 0, 0, 0xcbf29ce484222325ull, 0};

static void put32(FILE *f, uint32_t v)
{
    const uint8_t b[4] = {v & 255, v >> 8 & 255, v >> 16 & 255, v >> 24};
    fwrite(b, 1, 4, f);
}

static void wav_header(FILE *f, uint32_t rate, uint64_t frames)
{
    uint32_t bytes = frames > (UINT32_MAX - 36) / 4 ? UINT32_MAX - 36 : (uint32_t)frames * 4;
    fwrite("RIFF", 1, 4, f); put32(f, 36 + bytes); fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16); put32(f, 2 | 2u << 16);            /* PCM, stereo */
    put32(f, rate); put32(f, rate * 4); put32(f, 4 | 16u << 16);
    fwrite("data", 1, 4, f); put32(f, bytes);
}

static void audio_out(void *ctx, const int16_t *lr, uint32_t frames, uint32_t rate)
{
    (void)ctx;
    if (rate != out.last_rate) {        /* part of the hash: same samples at another rate differ */
        out.rate_changes++;
        out.last_rate = rate;
        for (int i = 0; i < 4; i++)
            out.hash = (out.hash ^ (rate >> 8 * i & 255)) * 0x100000001b3ull;
    }
    for (uint32_t i = 0; i < 2 * frames; i++) {
        uint16_t v = (uint16_t)lr[i];
        out.hash = (out.hash ^ (v & 255)) * 0x100000001b3ull;
        out.hash = (out.hash ^ (v >> 8)) * 0x100000001b3ull;
    }
    if (out.wav) {
        if (!out.wav_rate)
            out.wav_rate = rate;
        for (uint32_t i = 0; i < 2 * frames; i++) {
            uint16_t v = (uint16_t)lr[i];
            fputc(v & 255, out.wav);
            fputc(v >> 8, out.wav);
        }
    }
    out.frames += frames;
    frontend_audio(fe, lr, frames, rate);
}
static void host_sleep(void *ctx, uint32_t ms) { (void)ctx; frontend_sleep(fe, ms); }

static uint64_t fnv1a(const uint8_t *b, size_t n)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; i++)
        h = (h ^ b[i]) * 0x100000001b3ull;
    return h;
}

static void chunk(FILE *f, const char *type, const uint8_t *data, uint32_t n)
{
    uint8_t head[8] = {n >> 24, n >> 16 & 255, n >> 8 & 255, n & 255,
                       (uint8_t)type[0], (uint8_t)type[1], (uint8_t)type[2], (uint8_t)type[3]};
    uLong crc = crc32(crc32(0, head + 4, 4), data, n);
    uint8_t tail[4] = {crc >> 24 & 255, crc >> 16 & 255, crc >> 8 & 255, crc & 255};
    fwrite(head, 1, 8, f);
    fwrite(data, 1, n, f);
    fwrite(tail, 1, 4, f);
}

static int write_png(const char *path, const uint8_t *xrgb, int width, int height)
{
    const uLong row = 1 + width * 3, raw_len = row * height;
    uint8_t *raw = malloc(raw_len);
    uLongf z_len = compressBound(raw_len);
    uint8_t *z = malloc(z_len);
    FILE *f = raw && z ? fopen(path, "wb") : NULL;
    int ok = f != NULL;
    if (ok) {
        for (int y = 0; y < height; y++) {
            uint8_t *out = raw + y * row;
            *out++ = 0; /* filter: none */
            for (int x = 0; x < width; x++, out += 3) {
                const uint8_t *px = xrgb + y * (4 * width) + x * 4; /* B G R X */
                out[0] = px[2], out[1] = px[1], out[2] = px[0];
            }
        }
        ok = compress2(z, &z_len, raw, raw_len, 6) == Z_OK;
    }
    if (ok) {
        const uint8_t ihdr[13] = {0, 0, width >> 8, width & 255, 0, 0, height >> 8, height & 255,
                                         8, 2, 0, 0, 0};
        fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
        chunk(f, "IHDR", ihdr, 13);
        chunk(f, "IDAT", z, (uint32_t)z_len);
        chunk(f, "IEND", NULL, 0);
    }
    if (f && fclose(f))
        ok = 0;
    free(raw);
    free(z);
    return ok ? 0 : -1;
}

static int parse_count(const char *s, uint64_t *out)
{
    char *end;
    *out = strtoull(s, &end, 10);
    if (end != s && (*end == 'K' || *end == 'k'))
        *out <<= 10, end++;
    else if (end != s && (*end == 'M' || *end == 'm'))
        *out <<= 20, end++;
    return end == s || *end ? -1 : 0;
}

static const char *prog;
static int bad_usage(const char *why)
{
    fprintf(stderr, "%s: %s\n", prog, why);
    fprintf(stderr, usage, prog);
    return 2;
}

int main(int argc, char **argv)
{
    prog = frontend_name;
    const char *image = NULL, *iwad = NULL, *data_dir = NULL, *map = NULL, *console_path = NULL;
    uint64_t max_cycles = 0, max_frames = 0, clock_mhz = 100, scale = 2, ram = PYRO_RAM_SIZE;
    uint64_t frame_ms = 0, warmup = 0, first_cycle = 0;
    double first_time = 0;
    int realtime = frontend_realtime_default, hash = 0, debug = 0, profile = 0, strict = 0;
    int no_audio = 0, audio_hash = 0, audio_trace = 0;
    const char *wav_path = NULL;
    uint64_t volume = 100;
    static pyro_audio audio;
    const char *watch[16];
    uint32_t addr[16];
    unsigned nw = 0;
    key_event keys[256];
    frame_dump dumps[64];
    size_t nkeys = 0, ndumps = 0;

    for (int i = 1; i < argc; i++) {
        const char *o = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(o, "--iwad") && v) iwad = argv[++i];
        else if (!strcmp(o, "--data-dir") && v) data_dir = argv[++i];
        else if (!strcmp(o, "--map") && v) map = argv[++i];
        else if (!strcmp(o, "--console") && v) console_path = argv[++i];
        else if (!strcmp(o, "--virtual")) realtime = 0;
        else if (!strcmp(o, "--realtime")) realtime = 1;
        else if (!strcmp(o, "--frame-hash")) hash = 1;
        else if (!strcmp(o, "--debug")) debug = 1;
        else if (!strcmp(o, "--watch") && v) {
            if (nw == 16) return bad_usage("too many watches");
            watch[nw++] = argv[++i];
        }
        else if (!strcmp(o, "--profile")) profile = 1;
        else if (!strcmp(o, "--no-audio")) no_audio = 1;
        else if (!strcmp(o, "--audio-hash")) audio_hash = 1;
        else if (!strcmp(o, "--audio-trace")) audio_trace = 1;
        else if (!strcmp(o, "--audio-wav") && v) wav_path = argv[++i];
        else if (!strcmp(o, "--volume") && v) {
            if (parse_count(argv[++i], &volume) || volume > 100)
                return bad_usage("--volume must be 0..100");
        }
        else if (!strcmp(o, "--strict-uninit")) strict = 1;
        else if (!strcmp(o, "--frame-ms") && v) {
            if (parse_count(argv[++i], &frame_ms) || !frame_ms || frame_ms > 1000)
                return bad_usage("--frame-ms must be 1..1000");
            realtime = 0;
        } else if (!strcmp(o, "--bench-after") && v) {
            if (parse_count(argv[++i], &warmup) || !warmup)
                return bad_usage("--bench-after needs a positive frame");
        } else if (!strcmp(o, "--clock-mhz") && v) {
            if (parse_count(argv[++i], &clock_mhz) || !clock_mhz || clock_mhz > 100000)
                return bad_usage("bad --clock-mhz");
        } else if (!strcmp(o, "--ram") && v) {
            if (parse_count(argv[++i], &ram) || ram < PYRO_RAM_SIZE || ram > PYRO_MMIO || ram % 4)
                return bad_usage("--ram must be a multiple of 4 from 16M up to the MMIO window");
        } else if (!strcmp(o, "--max-cycles") && v) {
            if (parse_count(argv[++i], &max_cycles))
                return bad_usage("bad --max-cycles");
        } else if (!strcmp(o, "--max-frames") && v) {
            if (parse_count(argv[++i], &max_frames))
                return bad_usage("bad --max-frames");
        } else if (!strcmp(o, "--scale") && v) {
            if (parse_count(argv[++i], &scale) || !scale || scale > 8)
                return bad_usage("bad --scale");
        } else if (!strcmp(o, "--key") && v) {
            char *end, *name;
            const char *spec = argv[++i];
            key_event k = {strtoull(spec, &end, 10), 2, -1};
            if (end == spec || *end != ':' || nkeys == sizeof keys / sizeof *keys)
                return bad_usage("--key needs FRAME:[+|-]KEY");
            name = end + 1;
            if (*name == '+' || *name == '-')
                k.mode = *name++ == '+';
            if ((k.code = pyro_doom_key(name)) < 0)
                return bad_usage("unknown key name in --key");
            keys[nkeys++] = k;
        } else if (!strcmp(o, "--dump-frame") && v) {
            char *end;
            const char *spec = argv[++i];
            frame_dump d = {strtoull(spec, &end, 10), end + 1};
            if (end == spec || *end != ':' || !end[1] || ndumps == sizeof dumps / sizeof *dumps)
                return bad_usage("--dump-frame needs N:FILE");
            dumps[ndumps++] = d;
        } else if (o[0] == '-' || image) {
            return bad_usage(o[0] == '-' ? "unknown option or missing value" : "one image only");
        } else {
            image = o;
        }
    }
    if (!image)
        return bad_usage("no image");

    size_t stem = strlen(image);
    if (stem > 4 && !strcmp(image + stem - 4, ".hex"))
        stem -= 4;
    if (stem > 4000)
        return bad_usage("image path too long");
    char data_path[4100], map_path[4100];
    snprintf(data_path, sizeof data_path, "%.*s.data.hex", (int)stem, image);
    snprintf(map_path, sizeof map_path, "%.*s.map", (int)stem, image);

    pyro_machine m;
    pyro_platform p;
    pyro_debug dbg;
    memset(&dbg, 0, sizeof dbg);
    if (pyro_init(&m, (uint32_t)ram)) {
        fprintf(stderr, "%s: out of memory\n", prog);
        return 2;
    }
    if (pyro_load_hex(&m, image, 0, 0) || m.code_words > PYRO_ROM_SIZE / 4) {
        fprintf(stderr, "%s: cannot load %s into the %u KiB ROM\n", prog, image, PYRO_ROM_SIZE >> 10);
        return 2;
    }
    if (pyro_load_hex(&m, data_path, 1, 0)) {
        fprintf(stderr, "%s: cannot load %s into RAM\n", prog, data_path);
        return 2;
    }
    if (pyro_debug_load_map(&dbg, map ? map : map_path)) {
        fprintf(stderr, "%s: cannot read symbols\n", prog);
        return 2;
    }
    for (unsigned i = 0; i < nw; ++i) {
        size_t j = 0;
        while (j < dbg.ndata && strcmp(watch[i], dbg.data[j].name)) ++j;
        if (j == dbg.ndata || dbg.data[j].addr > ram-4)
            return bad_usage("--watch needs a data symbol in the image map");
        addr[i] = dbg.data[j].addr;
    }
    if (pyro_platform_init(&p, &m, data_dir, iwad)) {
        fprintf(stderr, "%s: %s\n", prog, p.error);
        return 2;
    }
    if (console_path && !(console_copy = fopen(console_path, "w"))) {
        fprintf(stderr, "%s: cannot write %s\n", prog, console_path);
        return 2;
    }
    m.strict_uninit = strict;
    p.stop_on_present = 1;
    if (frame_ms && realtime) return bad_usage("fixed frame time requires virtual mode");
    p.cycles_per_ms = frame_ms ? UINT64_MAX : clock_mhz * 1000;
    p.host.console = console_out;
    if (!no_audio) {
        pyro_audio_init(&audio, &p);
        audio.sink = audio_out;
    }
    if (wav_path) {
        if (no_audio || !(out.wav = fopen(wav_path, "wb")))
            return bad_usage("cannot record audio to --audio-wav");
        wav_header(out.wav, 0, 0);       /* rewritten at exit */
    }
    if (realtime) {
        p.host.clock_ms = host_clock;
        p.host.clock_us = host_clock_us;
        p.host.sleep = host_sleep;
    }
    if (!(fe = frontend_open(&p, (int)scale)))
        return 2;
    frontend_volume(fe, (float)volume / 100.0f);
    clock_gettime(CLOCK_MONOTONIC, &start);

    inject(&p, keys, nkeys, 0);

    pyro_status s;
    const char *stopped = NULL;
    uint64_t titles = 0;
    for (;;) {
        uint64_t budget = profile ? 997 : 1000000;
        if (max_cycles) {
            if (m.cycles >= max_cycles) {
                stopped = "cycle limit";
                break;
            }
            if (max_cycles - m.cycles < budget)
                budget = max_cycles - m.cycles;
        }
        s = debug ? pyro_debug_run(&dbg, &m, budget) : pyro_run(&m, budget);
        if (!no_audio)
            pyro_audio_sync(&audio);
        if (profile && p.frames >= warmup)
            pyro_debug_sample(&dbg, m.pc);
        if (p.titles != titles) {
            titles = p.titles;
            frontend_title(fe, p.title);
        }
        if (s == PYRO_STOPPED && !dbg.error[0]) {
            const uint8_t *fb = m.ram + p.frame_addr;
            for (unsigned i = 0; i < nw; ++i) {
                const uint8_t *b = m.ram + addr[i];
                uint32_t word = b[0] | b[1]<<8 | b[2]<<16 | (uint32_t)b[3]<<24;
                fprintf(stderr,"watch %llu %s %u\n",(unsigned long long)p.frames,watch[i],word);
            }
            if (audio_trace && !no_audio)
                fprintf(stderr, "audio %llu %u %u %u %u\n", (unsigned long long)p.frames,
                        audio.read, audio.write, audio.underrun, audio.time);
            if (hash)
                fprintf(stderr, "frame %llu %016llx\n", (unsigned long long)p.frames,
                        (unsigned long long)fnv1a(fb, p.width*p.height*4));
            for (size_t d = 0; d < ndumps; d++)
                if (dumps[d].frame == p.frames && write_png(dumps[d].path, fb, p.width, p.height))
                    fprintf(stderr, "%s: cannot write %s\n", prog, dumps[d].path);
            inject(&p, keys, nkeys, p.frames);
            frontend_present(fe, fb);
            p.slept_ms += frame_ms;
            if (warmup && p.frames == warmup) {
                first_time = since_start();
                first_cycle = m.cycles;
            }
            if (max_frames && p.frames >= max_frames) {
                stopped = "frame limit";
                break;
            }
        } else if (s != PYRO_RUNNING) {
            break;
        }
        if (!frontend_poll(fe)) {
            stopped = "window closed";
            break;
        }
    }

    double secs = since_start();
    if (warmup && p.frames > warmup && stopped && !strcmp(stopped,"frame limit")) {
        double n = (double)(p.frames-warmup);
        fprintf(stderr, "bench %.0f frames %.6f seconds %.3f FPS %.2f cycles/frame\n",
                n, secs-first_time, n/(secs-first_time), (m.cycles-first_cycle)/n);
    }
    int code = 3;
    fflush(stdout);
    if (stopped) {
        fprintf(stderr, "pyro: stopped at %s", stopped);
        code = 0;
    } else if (dbg.error[0]) {
        fprintf(stderr, "pyro: debug check failed: %s", dbg.error);
    } else switch (s) {
    case PYRO_HALTED:
        fprintf(stderr, "pyro: halted with status %d", (int32_t)m.result);
        code = (int)(m.result & 0xff);
        break;
    case PYRO_FAULT:
        fprintf(stderr, "pyro: CPU fault (%s)", pyro_fault_name(m.fault));
        break;
    case PYRO_FETCH_ERROR:
        fprintf(stderr, "pyro: PC outside the code image");
        break;
    case PYRO_BUS_ERROR:
        if (m.bad_addr - PYRO_MMIO < 4096)
            fprintf(stderr, "pyro: MMIO access refused: %s", p.error);
        else
            fprintf(stderr, "pyro: bus error: nothing at data address %08x", m.bad_addr);
        break;
    case PYRO_UNINIT: {
        char where[300];
        pyro_debug_where(&dbg, 0, m.bad_addr, where, sizeof where);
        fprintf(stderr, "pyro: load of never-written RAM at %s", where);
        break;
    }
    default:
        fprintf(stderr, "pyro: stopped (status %d)", (int)s);
        break;
    }
    fprintf(stderr, " after %llu cycles, %llu frames, %.2f s (%.0f MIPS)\n",
            (unsigned long long)m.cycles, (unsigned long long)p.frames, secs,
            secs > 0 ? (double)m.cycles / secs / 1e6 : 0.0);
    if (code == 3)
        pyro_debug_report(&dbg, &m, stderr);
    if (m.uninit_reads) {
        char where[300];
        pyro_debug_where(&dbg, 1, m.uninit_pc, where, sizeof where);
        fprintf(stderr, "pyro: warning: %llu loads used never-written RAM, first at %s\n",
                (unsigned long long)m.uninit_reads, where);
    }
    if (!no_audio && audio.total) {
        fprintf(stderr, "pyro: audio %llu frames at %u Hz, %llu underrun frames",
                (unsigned long long)audio.total, audio.rate, (unsigned long long)audio.total_underrun);
        if (audio_hash)
            fprintf(stderr, ", hash %016llx", (unsigned long long)out.hash);
        fprintf(stderr, "\n");
        if (audio.uninit)
            fprintf(stderr, "pyro: warning: audio played %llu never-written frames\n",
                    (unsigned long long)audio.uninit);
    }
    if (out.wav) {
        if (out.rate_changes > 1)
            fprintf(stderr, "pyro: warning: audio rate changed; the WAV header uses %u Hz\n",
                    out.wav_rate);
        rewind(out.wav);
        wav_header(out.wav, out.wav_rate ? out.wav_rate : 11025, out.frames);
        if (fclose(out.wav))
            fprintf(stderr, "%s: cannot write %s\n", prog, wav_path);
    }
    if (p.keys_dropped)
        fprintf(stderr, "pyro: warning: %llu key events dropped (queue full)\n",
                (unsigned long long)p.keys_dropped);
    if (profile) {
        fprintf(stderr, "pyro: profile, %llu samples\n", (unsigned long long)dbg.nsamples);
        pyro_debug_profile(&dbg, stderr, 25);
    }
    frontend_close(fe);
    if (console_copy)
        fclose(console_copy);
    pyro_platform_close(&p);
    pyro_debug_free(&dbg);
    pyro_free(&m);
    return code;
}
