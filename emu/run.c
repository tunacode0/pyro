/* pyro32-run and pyro32-sdl: run a platform image (build/doom.hex or a demo)
 * on the virtual Pyro computer of docs/PLATFORM_SPEC.md. The frontend
 * (headless or SDL3) is chosen at link time. */
#include "audio.h"
#include "debug.h"
#include "frontend.h"
#include "host.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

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
    "  --watch NAME[+OFF][>OFF2]  log a 32-bit word at each present (repeatable); >OFF2\n"
    "                       follows the pointer stored there and reads at +OFF2\n"
    "  --trace-stores F:ADDR:LEN  log PCs storing into [ADDR, ADDR+LEN) while frame F renders\n"
    "  --dump-ram FILE      write guest RAM to FILE when the run ends\n"
    "  --profile            sample the PC and print the hottest functions at exit\n"
    "  --strict-uninit      stop at the first load of never-written RAM\n"
    "  --image FILE         the image to run (alternative to the last argument)\n"
    "  --user-data NAME     writable storage NAME in the per-user data directory, e.g. doom\n"
    "  --no-audio           expose platform ABI v1 only (audio registers refused)\n"
    "  --audio-wav FILE     record all audio output (docs/AUDIO_SPEC.md) as a WAV file\n"
    "  --audio-hash         print a hash of all audio output at exit\n"
    "  --audio-trace        log audio READ WRITE UNDERRUN TIME at each present\n"
    "pyro32-sdl:\n"
    "  --scale N            initial window scale (default 2)\n"
    "  --fullscreen         start in fullscreen; Alt+Enter (Cmd+Enter on macOS) toggles\n"
    "  --integer-scale      scale by whole multiples only\n"
    "  --no-gamepad         ignore game controllers\n"
    "  --config FILE        read settings from FILE instead of pyro32-sdl.cfg in the\n"
    "                       per-user config directory (see BUILDING.md)\n"
    "  --no-config          read no settings file\n"
    "  --volume PERCENT     host playback volume, 0-100 (pyro32-sdl, after capture)\n";


typedef struct { uint64_t frame; int mode, code; } key_event; /* mode: 0 up, 1 down, 2 tap */
typedef struct { uint64_t frame; const char *path; } frame_dump;

static FILE *console_copy;
static frontend *fe;
static char out_line[2][160];       /* last complete and current guest console line */
static size_t out_len;
static double start;

static double since_start(void)
{
    return host_seconds() - start;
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
    if (c == '\n') {
        fflush(stdout);
        if (out_len)
            memcpy(out_line[0], out_line[1], sizeof out_line[0]);
        out_len = 0;
    } else if (c != '\r' && out_len + 1 < sizeof out_line[1]) {
        out_line[1][out_len++] = (char)c;
        out_line[1][out_len] = 0;
    }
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
    put32(f, 16); put32(f, 1 | 2u << 16);            /* PCM, stereo */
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

/* PNG writer without zlib: the image data is stored in uncompressed deflate
 * blocks. Larger files than compressed PNG, but no dependency, and any PNG
 * reader (and the Python tests' zlib.decompress) accepts them. */
static uint32_t crc_update(uint32_t crc, const uint8_t *b, size_t n)
{
    static uint32_t table[256];
    if (!table[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++)
                c = c & 1 ? 0xedb88320u ^ c >> 1 : c >> 1;
            table[i] = c;
        }
    crc = ~crc;
    for (size_t i = 0; i < n; i++)
        crc = table[(crc ^ b[i]) & 255] ^ crc >> 8;
    return ~crc;
}

static void be32(uint8_t *out, uint32_t v)
{
    out[0] = (uint8_t)(v >> 24), out[1] = (uint8_t)(v >> 16), out[2] = (uint8_t)(v >> 8), out[3] = (uint8_t)v;
}

static void chunk(FILE *f, const char *type, const uint8_t *data, uint32_t n)
{
    uint8_t head[8], tail[4];
    be32(head, n);
    memcpy(head + 4, type, 4);
    be32(tail, crc_update(crc_update(0, head + 4, 4), data, n));
    fwrite(head, 1, 8, f);
    if (n)
        fwrite(data, 1, n, f);
    fwrite(tail, 1, 4, f);
}

static int write_png(const char *path, const uint8_t *xrgb, int width, int height)
{
    const size_t row = 1 + (size_t)width * 3, raw_len = row * (size_t)height;
    const size_t blocks = raw_len / 65535 + 1, z_len = 2 + raw_len + 5 * blocks + 4;
    uint8_t *raw = malloc(raw_len), *z = malloc(z_len);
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
        uint8_t *o = z;
        *o++ = 0x78, *o++ = 0x01;                       /* zlib header, no dictionary */
        uint32_t s1 = 1, s2 = 0;                        /* Adler-32 */
        for (size_t at = 0; at < raw_len || at == 0; ) {
            size_t n = raw_len - at > 65535 ? 65535 : raw_len - at;
            *o++ = at + n == raw_len;                   /* BFINAL, BTYPE 00 (stored) */
            *o++ = (uint8_t)n, *o++ = (uint8_t)(n >> 8);
            *o++ = (uint8_t)~n, *o++ = (uint8_t)(~n >> 8);
            memcpy(o, raw + at, n);
            for (size_t i = 0; i < n; i++) {
                s1 = (s1 + raw[at + i]) % 65521;
                s2 = (s2 + s1) % 65521;
            }
            o += n;
            at += n;
            if (!n)
                break;
        }
        be32(o, s2 << 16 | s1);
        o += 4;
        const uint8_t ihdr[13] = {0, 0, (uint8_t)(width >> 8), (uint8_t)width,
                                  0, 0, (uint8_t)(height >> 8), (uint8_t)height, 8, 2, 0, 0, 0};
        fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
        chunk(f, "IHDR", ihdr, 13);
        chunk(f, "IDAT", z, (uint32_t)(o - z));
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
static const char *config_path;     /* settings file, when the current option came from it */
static int config_line;

/* A fatal error: on stderr, and also in a dialog when the frontend believes nobody
 * reads stderr (a program started from Explorer or Finder). */
static int fail(int code, const char *fmt, ...)
{
    char why[1200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(why, sizeof why, fmt, ap);
    va_end(ap);
    fprintf(stderr, "%s: %s\n", prog, why);
    frontend_alert(fe, why);
    return code;
}

static int bad_usage(const char *why)
{
    char text[1300];
    if (config_path) {
        snprintf(text, sizeof text, "%s line %d: %s", config_path, config_line, why);
        return fail(2, "%s", text);
    }
    fprintf(stderr, "%s: %s\n", prog, why);
    fprintf(stderr, usage, prog);
    snprintf(text, sizeof text, "%s\n\nStart %s from a terminal: %s [options] image.hex\n"
             "Without arguments it lists its options.", why, prog, prog);
    frontend_alert(fe, text);
    return 2;
}

static int absolute_path(const char *s)
{
#ifdef _WIN32
    if (((s[0] | 32) >= 'a' && (s[0] | 32) <= 'z' && s[1] == ':') || s[0] == '\\')
        return 1;
#endif
    return s[0] == '/';
}

/* The settings file: lines "option [value]" with command-line option names, the
 * leading "--" optional, and '#' starting a comment line. The value is the rest of
 * the line, so paths may contain spaces; relative paths are taken from the file's
 * directory. Returns the options as argument words, with each word's line number. */
static char **read_config(const char *path, int required, int *count, int **lines, char *err, size_t n)
{
    static const char *const paths[] = {"iwad", "data-dir", "map", "console", "image", "dump-ram"};
    FILE *f = fopen(path, "rb");
    char *text = NULL, **words = NULL;
    *count = 0;
    if (!f) {
        if (required)
            snprintf(err, n, "cannot read %s", path);
        return NULL;
    }
    size_t len = 0, cap = 1 << 16, dir = strlen(path);
    while (dir && path[dir - 1] != '/' && path[dir - 1] != '\\')
        dir--;
    if (!(text = malloc(cap + 1)) || (len = fread(text, 1, cap + 1, f)) > cap || ferror(f)) {
        snprintf(err, n, "cannot read %s (at most 64 KiB)", path);
        fclose(f);
        free(text);
        return NULL;
    }
    fclose(f);
    text[len] = 0;
    size_t max = 2 * (len / 2 + 1);
    if (!(words = calloc(max, sizeof *words)) || !(*lines = calloc(max, sizeof **lines))) {
        snprintf(err, n, "out of memory");
        return NULL;
    }
    char *line = text;
    if (!strncmp(line, "\xef\xbb\xbf", 3))      /* UTF-8 byte order mark (Notepad) */
        line += 3;
    for (int number = 1; line && *line; number++) {
        char *next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        size_t end = strlen(line);
        while (end && (line[end - 1] == '\r' || line[end - 1] == ' ' || line[end - 1] == '\t'))
            line[--end] = 0;
        line += strspn(line, " \t");
        if (*line && *line != '#') {
            char *name = line, *value = line + strcspn(line, " \t");
            if (*value) {
                *value++ = 0;
                value += strspn(value, " \t");
            }
            if (!strncmp(name, "--", 2))
                name += 2;
            size_t size = strlen(name) + 3;
            char *option = malloc(size);
            if (!option) {
                snprintf(err, n, "out of memory");
                return NULL;
            }
            snprintf(option, size, "--%s", name);
            (*lines)[*count] = number;
            words[(*count)++] = option;
            if (*value) {
                for (size_t i = 0; i < sizeof paths / sizeof *paths; i++)
                    if (!strcmp(name, paths[i]) && !absolute_path(value) && dir) {
                        char *full = malloc(dir + strlen(value) + 1);
                        if (!full) {
                            snprintf(err, n, "out of memory");
                            return NULL;
                        }
                        memcpy(full, path, dir);
                        strcpy(full + dir, value);
                        value = full;
                        break;
                    }
                (*lines)[*count] = number;
                words[(*count)++] = value;
            }
        }
        line = next;
    }
    return words;
}

static int valid_name(const char *s)
{
    size_t n = strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-");
    return n && n <= 64 && !s[n] && strcmp(s, ".") && strcmp(s, "..");
}

int main(int argc, char **argv)
{
    prog = frontend_name;
    host_init();
    const char *ram_dump = NULL;
    unsigned long long trace_frame = 0, trace_addr = 0, trace_len = 0;
    const char *image = NULL, *iwad = NULL, *data_dir = NULL, *map = NULL, *console_path = NULL;
    const char *image_option = NULL, *user_data = NULL;
    uint64_t max_cycles = 0, max_frames = 0, clock_mhz = 100, scale = 2, ram = PYRO_RAM_SIZE;
    frontend_options display = {2, 0, 0, 1};
    uint64_t frame_ms = 0, warmup = 0, first_cycle = 0;
    double first_time = 0;
    int realtime = frontend_realtime_default, hash = 0, debug = 0, profile = 0, strict = 0;
    int no_audio = 0, audio_hash = 0, audio_trace = 0;
    const char *wav_path = NULL;
    uint64_t volume = 100;
    static pyro_audio audio;
    const char *watch[16];
    uint32_t addr[16];
    long deref[16];
    unsigned nw = 0;
    static key_event keys[8192];
    frame_dump dumps[64];
    size_t nkeys = 0, ndumps = 0;

    /* Settings file first, so that the command line overrides it. */
    const char *config = NULL;
    char config_buf[1100], err[1200] = "";
    int nconfig = 0, *config_lines = NULL, use_config = frontend_config != NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--no-config"))
            use_config = 0;
        else if (!strcmp(argv[i], "--config") && i + 1 < argc)
            config = argv[++i];
    }
    if (config || use_config) {
        char **words = NULL;
        if (!config && !host_user_dir(HOST_USER_CONFIG, 0, config_buf, sizeof config_buf - 64, err, sizeof err)) {
            size_t n = strlen(config_buf);
            snprintf(config_buf + n, sizeof config_buf - n, "%s%s", HOST_SEP, frontend_config);
            config = config_buf;
            words = read_config(config, 0, &nconfig, &config_lines, err, sizeof err);
        } else if (config) {
            words = read_config(config, 1, &nconfig, &config_lines, err, sizeof err);
        }
        if (!words && nconfig == 0 && err[0] && config)
            return fail(2, "%s", err);
        if (words) {
            char **all = malloc(((size_t)argc + (size_t)nconfig + 1) * sizeof *all);
            if (!all)
                return fail(2, "out of memory");
            all[0] = argv[0];
            memcpy(all + 1, words, (size_t)nconfig * sizeof *all);
            memcpy(all + 1 + nconfig, argv + 1, (size_t)argc * sizeof *all);  /* with NULL */
            argv = all, argc += nconfig;
            free(words);
        }
    }

    for (int i = 1; i < argc; i++) {
        const char *o = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        int from_config = i <= nconfig;
        config_path = from_config ? config : NULL;
        config_line = from_config ? config_lines[i - 1] : 0;
        if (v && from_config && i + 1 > nconfig)
            v = NULL;       /* a settings line never takes its value from the command line */
        if (!strcmp(o, "--iwad") && v) iwad = argv[++i];
        else if (!strcmp(o, "--data-dir") && v) data_dir = argv[++i];
        else if (!strcmp(o, "--map") && v) map = argv[++i];
        else if (!strcmp(o, "--console") && v) console_path = argv[++i];
        else if (!strcmp(o, "--virtual")) realtime = 0;
        else if (!strcmp(o, "--realtime")) realtime = 1;
        else if (!strcmp(o, "--frame-hash")) hash = 1;
        else if (!strcmp(o, "--image") && v) image_option = argv[++i];
        else if (!strcmp(o, "--user-data") && v) user_data = argv[++i];
        else if (!strcmp(o, "--fullscreen")) display.fullscreen = 1;
        else if (!strcmp(o, "--integer-scale")) display.integer_scale = 1;
        else if (!strcmp(o, "--no-gamepad")) display.gamepad = 0;
        else if (!strcmp(o, "--no-config") && !from_config) ;
        else if (!strcmp(o, "--config") && v && !from_config) i++;
        else if (!strcmp(o, "--debug")) debug = 1;
        else if (!strcmp(o, "--watch") && v) {
            if (nw == 16) return bad_usage("too many watches");
            watch[nw++] = argv[++i];
        }
        else if (!strcmp(o, "--dump-ram") && v) ram_dump = argv[++i];
        else if (!strcmp(o, "--trace-stores") && v) {
            long long a, n;     /* %lli: decimal, 0x hex or 0 octal, as before */
            if (sscanf(argv[++i], "%llu:%lli:%lli", &trace_frame, &a, &n) != 3 || !n)
                return bad_usage("--trace-stores needs FRAME:ADDR:LEN");
            trace_addr = (unsigned long long)a, trace_len = (unsigned long long)n;
            debug = 1;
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
            if (nkeys == sizeof keys / sizeof *keys)
                return bad_usage("too many --key events");
            if (end == spec || *end != ':')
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
        } else if (o[0] == '-' || image || from_config) {
            return bad_usage(o[0] == '-' ? "unknown option or missing value"
                             : from_config ? "this setting takes no value" : "one image only");
        } else {
            image = o;
        }
    }
    config_path = NULL;
    if (!image)
        image = image_option;
    if (!image)
        return bad_usage("no image");
    char user_path[1200];
    if (user_data) {
        size_t n;
        if (data_dir)
            return bad_usage("--user-data and --data-dir are alternatives");
        if (!valid_name(user_data))
            return bad_usage("--user-data needs a name of letters, digits, '.', '_' or '-'");
        if (host_user_dir(HOST_USER_DATA, 1, user_path, sizeof user_path - 80, err, sizeof err))
            return fail(2, "%s", err);
        n = strlen(user_path);
        snprintf(user_path + n, sizeof user_path - n, "%s%s", HOST_SEP, user_data);
        data_dir = user_path;
        fprintf(stderr, "%s: guest storage in %s\n", prog, data_dir);
    }
    display.scale = (int)scale;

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
    if (pyro_init(&m, (uint32_t)ram))
        return fail(2, "out of memory");
    if (pyro_load_hex(&m, image, 0, 0) || m.code_words > PYRO_ROM_SIZE / 4)
        return fail(2, "cannot load %s into the %u KiB ROM", image, PYRO_ROM_SIZE >> 10);
    if (pyro_load_hex(&m, data_path, 1, 0))
        return fail(2, "cannot load %s into RAM", data_path);
    if (pyro_debug_load_map(&dbg, map ? map : map_path))
        return fail(2, "cannot read symbols");
    for (unsigned i = 0; i < nw; ++i) {
        size_t j = 0, len = strcspn(watch[i], "+>");
        const char *rest = watch[i] + len;
        long off = 0;
        deref[i] = -1;
        if (*rest == '+') off = strtol(rest + 1, (char **)&rest, 0);
        if (*rest == '>') deref[i] = strtol(rest + 1, (char **)&rest, 0);
        while (j < dbg.ndata && (strncmp(watch[i], dbg.data[j].name, len) || dbg.data[j].name[len]))
            ++j;
        if (*rest || off < 0 || deref[i] < -1 || j == dbg.ndata || dbg.data[j].addr + (uint64_t)off > ram-4)
            return bad_usage("--watch needs a data symbol in the image map");
        addr[i] = dbg.data[j].addr + (uint32_t)off;
    }
    if (pyro_platform_init(&p, &m, data_dir, iwad))
        return fail(2, "%s", p.error);
    if (console_path && !(console_copy = fopen(console_path, "wb")))
        return fail(2, "cannot write %s", console_path);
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
    if (!(fe = frontend_open(&p, &display)))
        return 2;
    frontend_volume(fe, (float)volume / 100.0f);
    start = host_seconds();

    inject(&p, keys, nkeys, 0);

    pyro_status s = PYRO_RUNNING;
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
        dbg.trace_on = trace_len && p.frames + 1 == trace_frame;
        dbg.trace_lo = (uint32_t)trace_addr, dbg.trace_hi = (uint32_t)(trace_addr + trace_len);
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
                if (deref[i] >= 0) {
                    uint64_t at = (uint64_t)word + (uint64_t)deref[i];
                    if (!word || at > ram - 4)
                        continue;   /* null or outside RAM: no line */
                    b = m.ram + at;
                    word = b[0] | b[1]<<8 | b[2]<<16 | (uint32_t)b[3]<<24;
                }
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
    char status[600];
    fflush(stdout);
    if (stopped) {
        snprintf(status, sizeof status, "stopped at %s", stopped);
        code = 0;
    } else if (dbg.error[0]) {
        snprintf(status, sizeof status, "debug check failed: %s", dbg.error);
    } else switch (s) {
    case PYRO_HALTED:
        snprintf(status, sizeof status, "halted with status %d", (int32_t)m.result);
        code = (int)(m.result & 0xff);
        break;
    case PYRO_FAULT:
        snprintf(status, sizeof status, "CPU fault (%s)", pyro_fault_name(m.fault));
        break;
    case PYRO_FETCH_ERROR:
        snprintf(status, sizeof status, "PC outside the code image");
        break;
    case PYRO_BUS_ERROR:
        if (m.bad_addr - PYRO_MMIO < 4096)
            snprintf(status, sizeof status, "MMIO access refused: %s", p.error);
        else
            snprintf(status, sizeof status, "bus error: nothing at data address %08x", m.bad_addr);
        break;
    case PYRO_UNINIT: {
        char where[300];
        pyro_debug_where(&dbg, 0, m.bad_addr, where, sizeof where);
        snprintf(status, sizeof status, "load of never-written RAM at %s", where);
        break;
    }
    default:
        snprintf(status, sizeof status, "stopped (status %d)", (int)s);
        break;
    }
    fprintf(stderr, "pyro: %s after %llu cycles, %llu frames, %.2f s (%.0f MIPS)\n", status,
            (unsigned long long)m.cycles, (unsigned long long)p.frames, secs,
            secs > 0 ? (double)m.cycles / secs / 1e6 : 0.0);
    if (code == 3)
        pyro_debug_report(&dbg, &m, stderr);
    if (code) {             /* a crash, or the guest exiting with an error status */
        const char *last = out_line[1][0] ? out_line[1] : out_line[0];
        char text[900];
        snprintf(text, sizeof text, "The program %s: %s.%s%s", code == 3 ? "crashed" : "ended with an error",
                 status, last[0] ? "\n\nIts last output:\n" : "", last);
        frontend_alert(fe, text);
    }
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
    if (debug && dbg.min_sp)
        fprintf(stderr, "pyro: stack peak %u bytes (SP low %08x), call depth peak %zu\n",
                PYRO_STACK_TOP - dbg.min_sp, dbg.min_sp, dbg.max_depth);
    if (ram_dump) {
        FILE *f = fopen(ram_dump, "wb");
        if (!f || fwrite(m.ram, 1, m.ram_size, f) != m.ram_size || fclose(f))
            fprintf(stderr, "%s: cannot write %s\n", prog, ram_dump);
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
