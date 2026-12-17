/* Device-level tests of emu/platform.c, one peripheral at a time, through
 * the MMIO callbacks. Storage runs against a temporary data directory. */
#define _DEFAULT_SOURCE
#include "platform.h"

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "platform_devices_test:%d: %s\n", __LINE__, #c); failures++; } } while (0)

static pyro_machine m;
static pyro_platform p;
static char console[64];
static unsigned console_len, slept;
static uint32_t fake_clock;

static void capture(void *ctx, uint8_t byte) { (void)ctx; if (console_len < sizeof console) console[console_len++] = (char)byte; }
static uint32_t clock_ms(void *ctx) { (void)ctx; return fake_clock; }
static void host_sleep(void *ctx, uint32_t ms) { (void)ctx; slept += ms; fake_clock += ms; }

static pyro_device *dev(void) { return &m.dev[m.ndev - 1]; }
static uint32_t rd(uint32_t off) { return dev()->read(&m, dev()->ctx, off); }
static void wr(uint32_t off, uint32_t v) { dev()->write(&m, dev()->ctx, off, v, 15); }
static int signal_was(int s) { int r = m.device_signal == s; m.device_signal = PYRO_DEVICE_OK; return r; }
static int32_t cmd(uint32_t c) { wr(PYRO_CMD, c); return (int32_t)rd(PYRO_RESULT); }

static uint32_t put_string(uint32_t addr, const char *s)
{
    size_t n = strlen(s) + 1;
    memcpy(m.ram + addr, s, n);
    memset(m.ram_init + addr, 1, n);
    return addr;
}

static void setup(const char *dir, const char *iwad)
{
    static int ready;
    if (ready)
        pyro_platform_close(&p);
    ready = 1;
    console_len = 0;
    pyro_free(&m);
    CHECK(pyro_init(&m, PYRO_RAM_SIZE) == 0);
    CHECK(pyro_platform_init(&p, &m, dir, iwad) == 0);
    p.host.console = capture;
}

static void test_console_timer_keys(void)
{
    setup(NULL, NULL);
    wr(PYRO_TX, 'H');
    wr(PYRO_TX, 0x169); /* only the low byte is a character */
    CHECK(console_len == 2 && !memcmp(console, "Hi", 2));

    CHECK(rd(PYRO_TICKS) == 0);                     /* virtual time */
    m.cycles = 250000;
    CHECK(rd(PYRO_TICKS) == 2);
    wr(PYRO_SLEEP, 40);                             /* sleeping advances virtual time */
    CHECK(rd(PYRO_TICKS) == 42 && p.slept_ms == 40);
    p.slept_ms = 0xffffffffu;                       /* modulo 2^32 */
    CHECK(rd(PYRO_TICKS) == 1);
    p.host.clock_ms = clock_ms;                     /* real-time mode */
    p.host.sleep = host_sleep;
    fake_clock = 1234;
    CHECK(rd(PYRO_TICKS) == 1234);
    wr(PYRO_SLEEP, 16);
    CHECK(slept == 16 && rd(PYRO_TICKS) == 1250);
    p.host.clock_ms = NULL;

    CHECK(rd(PYRO_KEY) == 0);                       /* empty queue */
    CHECK(pyro_platform_key(&p, 1, 0xad) == 0 && pyro_platform_key(&p, 0, 'a') == 0);
    CHECK(rd(PYRO_KEY) == 0x800001ad && rd(PYRO_KEY) == 0x80000061 && rd(PYRO_KEY) == 0);
    for (int i = 0; i < PYRO_KEY_QUEUE; i++)
        CHECK(pyro_platform_key(&p, i & 1, (uint8_t)i) == 0);
    CHECK(pyro_platform_key(&p, 1, 1) == -1 && p.keys_dropped == 1);
    for (int i = 0; i < PYRO_KEY_QUEUE; i++)        /* order kept across the wrap */
        CHECK(rd(PYRO_KEY) == (0x80000000u | (uint32_t)(i & 1) << 8 | (uint32_t)i));
    CHECK(rd(PYRO_KEY) == 0);

    CHECK(pyro_doom_key("enter") == 13 && pyro_doom_key("F12") == 0xd8 &&
          pyro_doom_key("f1") == 0xbb && pyro_doom_key("A") == 'a' &&
          pyro_doom_key("fire") == 0xa3 && pyro_doom_key("nope") == -1);
}

static void test_present_title_errors(void)
{
    setup(NULL, NULL);
    wr(PYRO_PRESENT, PYRO_FB_BASE);
    CHECK(signal_was(PYRO_DEVICE_OK) && p.frames == 1 && p.frame_addr == PYRO_FB_BASE);
    p.stop_on_present = 1;
    wr(PYRO_PRESENT, PYRO_FB_BASE);
    CHECK(signal_was(PYRO_DEVICE_STOP) && p.frames == 2);
    uint32_t bad[] = {PYRO_FB_BASE + 2, PYRO_RAM_SIZE - PYRO_FB_BYTES + 4, 0, 0xfffffffc};
    for (unsigned i = 0; i < 4; i++) {
        wr(PYRO_PRESENT, bad[i]);
        CHECK(signal_was(PYRO_DEVICE_REFUSE) && p.frames == 2);
    }

    CHECK(p.width == 640 && p.height == 400);
    wr(PYRO_PRESENT_320, PYRO_RAM_SIZE - 320*200*4);
    CHECK(signal_was(PYRO_DEVICE_STOP) && p.width == 320 && p.height == 200);
    wr(PYRO_PRESENT_320, PYRO_RAM_SIZE - 320*200*4 + 4);
    CHECK(signal_was(PYRO_DEVICE_REFUSE) && p.frames == 3);
    wr(PYRO_TITLE, put_string(0x1000, "Pyro DOOM"));
    CHECK(signal_was(PYRO_DEVICE_OK) && !strcmp(p.title, "Pyro DOOM") && p.titles == 1);
    char long_title[300];
    memset(long_title, 'x', sizeof long_title - 1);
    long_title[299] = 0;
    wr(PYRO_TITLE, put_string(0x2000, long_title));  /* kept, truncated to the buffer */
    CHECK(signal_was(PYRO_DEVICE_OK) && strlen(p.title) == sizeof p.title - 1);
    memset(m.ram + 0x3000, 'y', 2000);
    memset(m.ram_init + 0x3000, 1, 2000);
    wr(PYRO_TITLE, 0x3000);                          /* unterminated */
    CHECK(signal_was(PYRO_DEVICE_REFUSE) && p.titles == 2);
    wr(PYRO_TITLE, 0x5000);                          /* never written */
    CHECK(signal_was(PYRO_DEVICE_REFUSE));
    wr(PYRO_TITLE, PYRO_RAM_SIZE + 8);
    CHECK(signal_was(PYRO_DEVICE_REFUSE));

    rd(PYRO_TX);                                     /* write-only */
    CHECK(signal_was(PYRO_DEVICE_REFUSE) && strstr(p.error, "0x000"));
    wr(PYRO_RESULT, 1);                              /* read-only */
    CHECK(signal_was(PYRO_DEVICE_REFUSE));
    rd(0x200);
    CHECK(signal_was(PYRO_DEVICE_REFUSE));
    dev()->write(&m, dev()->ctx, PYRO_TX, 'z', 1);   /* byte store */
    CHECK(signal_was(PYRO_DEVICE_REFUSE) && console_len == 0);
}

static void test_storage(const char *root)
{
    char dir[1024], iwad[1024], outside[1024];
    snprintf(dir, sizeof dir, "%s/data", root);
    snprintf(iwad, sizeof iwad, "%s/test.wad", root);
    snprintf(outside, sizeof outside, "%s/escape", root);
    FILE *f = fopen(iwad, "wb");
    fwrite("IWAD\2\0\0\0\14\0\0\0", 1, 12, f);
    fclose(f);
    setup(dir, iwad);

    const uint32_t buf = 0x10000;
    wr(PYRO_PATH, put_string(0x400, "missing"));
    CHECK(cmd(PYRO_OPEN_R) == -2);                   /* ENOENT */
    wr(PYRO_PATH, put_string(0x400, "save/x.dsg"));
    CHECK(cmd(PYRO_OPEN_W) == -2);                   /* no such directory yet */
    wr(PYRO_PATH, put_string(0x400, "save"));
    CHECK(cmd(PYRO_MKDIR) == 0 && cmd(PYRO_MKDIR) == -17);
    CHECK(cmd(PYRO_OPEN_R) == -21);                  /* EISDIR */
    wr(PYRO_PATH, put_string(0x400, "empty"));       /* C remove(): empty directories too */
    CHECK(cmd(PYRO_MKDIR) == 0 && cmd(PYRO_REMOVE) == 0 && cmd(PYRO_REMOVE) == -2);
    wr(PYRO_PATH, put_string(0x400, "."));           /* never the data directory itself */
    CHECK(cmd(PYRO_REMOVE) < 0);

    wr(PYRO_PATH, put_string(0x400, "./save//x.dsg"));
    int32_t h = cmd(PYRO_OPEN_W);
    CHECK(h == 1);
    put_string(buf, "hello");
    wr(PYRO_HANDLE, (uint32_t)h); wr(PYRO_OFFSET, 0); wr(PYRO_BUFFER, buf); wr(PYRO_COUNT, 5);
    CHECK(cmd(PYRO_WRITE) == 5 && cmd(PYRO_SIZE) == 5);
    wr(PYRO_PATH, put_string(0x400, "save"));
    CHECK(cmd(PYRO_REMOVE) == -39);                  /* ENOTEMPTY */
    CHECK(cmd(PYRO_READ) == -9);                     /* EBADF: write-only handle */
    CHECK(cmd(PYRO_CLOSE) == 0 && cmd(PYRO_CLOSE) == -9 && cmd(PYRO_SIZE) == -9);

    wr(PYRO_PATH, put_string(0x400, "save/x.dsg"));
    h = cmd(PYRO_OPEN_R);
    CHECK(h == 1);
    memset(m.ram_init + buf + 0x100, 0, 16);
    wr(PYRO_HANDLE, (uint32_t)h); wr(PYRO_OFFSET, 1); wr(PYRO_BUFFER, buf + 0x100); wr(PYRO_COUNT, 10);
    CHECK(cmd(PYRO_READ) == 4 && !memcmp(m.ram + buf + 0x100, "ello", 4));
    CHECK(m.ram_init[buf + 0x103] && !m.ram_init[buf + 0x104]); /* only bytes read */
    wr(PYRO_OFFSET, 5);
    CHECK(cmd(PYRO_READ) == 0);                      /* EOF */
    CHECK(cmd(PYRO_WRITE) == -9);                    /* read-only handle */
    wr(PYRO_OFFSET, 0); wr(PYRO_BUFFER, PYRO_RAM_SIZE - 2); wr(PYRO_COUNT, 4);
    CHECK(cmd(PYRO_READ) == -14);                    /* EFAULT: past RAM */
    wr(PYRO_BUFFER, 16);
    CHECK(cmd(PYRO_READ) == -14);                    /* null guard */
    wr(PYRO_BUFFER, buf); wr(PYRO_OFFSET, 0x80000000u);
    CHECK(cmd(PYRO_READ) == -22);                    /* EINVAL: offset past INT_MAX */
    wr(PYRO_OFFSET, 0); wr(PYRO_COUNT, 0);
    CHECK(cmd(PYRO_READ) == 0);
    wr(PYRO_HANDLE, 99);
    CHECK(cmd(PYRO_READ) == -9 && cmd(PYRO_CLOSE) == -9);
    wr(PYRO_HANDLE, (uint32_t)h);
    CHECK(cmd(PYRO_CLOSE) == 0);

    wr(PYRO_PATH, put_string(0x400, "save/x.dsg"));
    wr(PYRO_BUFFER, put_string(0x800, "save/y.dsg"));
    CHECK(cmd(PYRO_RENAME) == 0 && cmd(PYRO_OPEN_R) == -2);
    wr(PYRO_PATH, 0x800);
    CHECK(cmd(PYRO_REMOVE) == 0 && cmd(PYRO_REMOVE) == -2);

    const char *escapes[] = {"../escape", "/etc/passwd", "save/../../escape", ".."};
    for (unsigned i = 0; i < 4; i++) {
        wr(PYRO_PATH, put_string(0x400, escapes[i]));
        CHECK(cmd(PYRO_OPEN_W) == -13 && cmd(PYRO_OPEN_R) == -13 && cmd(PYRO_MKDIR) == -13);
    }
    CHECK(access(outside, F_OK) != 0);
    wr(PYRO_PATH, 0);
    CHECK(cmd(PYRO_OPEN_R) == -14);                  /* null pointer */
    wr(PYRO_PATH, 0x7000);
    CHECK(cmd(PYRO_OPEN_R) == -14);                  /* never written */
    memset(m.ram + 0x8000, 'a', 2000);
    memset(m.ram_init + 0x8000, 1, 2000);
    wr(PYRO_PATH, 0x8000);
    CHECK(cmd(PYRO_OPEN_R) == -36);                  /* ENAMETOOLONG: unterminated */

    wr(PYRO_PATH, put_string(0x400, "doom1.wad"));   /* the IWAD alias */
    h = cmd(PYRO_OPEN_R);
    CHECK(h == 1 && cmd(PYRO_SIZE) == 12);
    wr(PYRO_HANDLE, (uint32_t)h); wr(PYRO_OFFSET, 0); wr(PYRO_BUFFER, buf); wr(PYRO_COUNT, 12);
    CHECK(cmd(PYRO_READ) == 12 && !memcmp(m.ram + buf, "IWAD", 4));
    CHECK(cmd(PYRO_CLOSE) == 0);
    CHECK(cmd(PYRO_OPEN_W) == -30 && cmd(PYRO_REMOVE) == -30);   /* EROFS */
    wr(PYRO_PATH, put_string(0x400, "other"));
    wr(PYRO_BUFFER, put_string(0x800, "doom1.wad"));
    CHECK(cmd(PYRO_RENAME) == -30);
    struct stat st;
    CHECK(stat(iwad, &st) == 0 && st.st_size == 12);

    wr(PYRO_PATH, put_string(0x400, "doom1.wad"));
    for (int i = 1; i <= PYRO_HANDLES; i++)
        CHECK(cmd(PYRO_OPEN_R) == i);
    CHECK(cmd(PYRO_OPEN_R) == -24);                  /* EMFILE */
    for (int i = 1; i <= PYRO_HANDLES; i++) {
        wr(PYRO_HANDLE, (uint32_t)i);
        CHECK(cmd(PYRO_CLOSE) == 0);
    }
    CHECK(cmd(0) == -38 && cmd(10) == -38);          /* ENOSYS */

    setup(NULL, iwad);                               /* read-only storage */
    wr(PYRO_PATH, put_string(0x400, "file"));
    CHECK(cmd(PYRO_OPEN_W) == -30 && cmd(PYRO_OPEN_R) == -2 && cmd(PYRO_MKDIR) == -30);
    wr(PYRO_PATH, put_string(0x400, "doom1.wad"));
    CHECK(cmd(PYRO_OPEN_R) == 1);
}

static uint32_t enc(unsigned op, unsigned d, unsigned a, unsigned b, int32_t imm)
{
    return op << 26 | d << 23 | a << 20 | b << 17 | ((uint32_t)imm & 0xfffff);
}

static void run_code(const uint32_t *code, uint32_t n)
{
    free(m.code);
    m.code = malloc(n * sizeof *code);
    memcpy(m.code, code, n * sizeof *code);
    m.code_words = m.code_capacity = n;
    pyro_reset(&m);
}

static void test_core_integration(void)
{
    setup(NULL, NULL);
    p.stop_on_present = 1;
    const uint32_t present[] = {
        enc(OP_LUI, 1, 0, 0, 0xf0000),               /* R1 = PYRO_MMIO */
        enc(OP_LUI, 2, 0, 0, 0x00f00),               /* R2 = PYRO_FB_BASE */
        enc(OP_STORE, 2, 1, 0, PYRO_PRESENT),
        enc(OP_LI, 3, 0, 0, 'k'),
        enc(OP_STORE, 3, 1, 0, PYRO_TX),
        enc(OP_SB, 3, 1, 0, PYRO_TX),                /* refused: byte store */
    };
    run_code(present, 6);
    CHECK(pyro_run(&m, 0) == PYRO_STOPPED && m.pc == 12 && p.frames == 1);
    CHECK(pyro_run(&m, 0) == PYRO_BUS_ERROR && m.pc == 20 && console_len == 1 && console[0] == 'k');
    CHECK(m.bad_addr == PYRO_MMIO && strstr(p.error, "strobes 1"));
}

int main(void)
{
    char root[1024];
    const char *tmp = getenv("TMPDIR");
    snprintf(root, sizeof root, "%s/pyro-devices-XXXXXX", tmp && *tmp ? tmp : "/tmp");
    if (!mkdtemp(root)) {
        perror("mkdtemp");
        return 1;
    }
    test_console_timer_keys();
    test_present_title_errors();
    test_storage(root);
    test_core_integration();
    pyro_platform_close(&p);
    pyro_free(&m);
    const char *made[] = {"data/save", "data", "test.wad", ""};  /* everything the test creates */
    for (unsigned i = 0; i < 4; i++) {
        char path[1100];
        snprintf(path, sizeof path, "%s/%s", root, made[i]);
        if (i == 2 ? unlink(path) : rmdir(path)) {
            perror(path);
            failures++;
        }
    }
    if (failures)
        return 1;
    puts("platform_devices_test: ok");
    return 0;
}
