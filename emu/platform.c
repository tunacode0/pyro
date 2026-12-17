/* Pyro-32 platform ABI v1 peripherals: console, timer, keyboard queue,
 * framebuffer present, window title and synchronous file storage. */
#include "platform.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static void vrefuse(pyro_platform *p, const char *fmt, va_list ap)
{
    vsnprintf(p->error, sizeof p->error, fmt, ap);
    p->m->device_signal = PYRO_DEVICE_REFUSE;
}

static void refuse(pyro_platform *p, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vrefuse(p, fmt, ap);
    va_end(ap);
}

void pyro_platform_refuse(pyro_platform *p, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vrefuse(p, fmt, ap);
    va_end(ap);
}

/* ---- guest memory helpers ---- */

static int guest_range(const pyro_platform *p, uint32_t addr, uint32_t n)
{
    return addr >= PYRO_NULL_GUARD && addr <= p->m->ram_size && n <= p->m->ram_size - addr;
}

int pyro_platform_ram(const pyro_platform *p, uint32_t addr, uint32_t n)
{
    return guest_range(p, addr, n);
}

/* Copy a NUL-terminated guest string. 0, -EFAULT or -ENAMETOOLONG (guest numbering). */
static int guest_string(const pyro_platform *p, uint32_t addr, char *out, size_t limit)
{
    const pyro_machine *m = p->m;
    if (addr < PYRO_NULL_GUARD)
        return -G_EFAULT;
    for (size_t i = 0; i < limit; i++) {
        if (addr + i >= m->ram_size || !m->ram_init[addr + i])
            return -G_EFAULT;
        out[i] = (char)m->ram[addr + i];
        if (!out[i])
            return 0;
    }
    return -G_ENAMETOOLONG;
}

/* ---- storage ---- */

/* Relative path inside the data directory: drops "." and empty components,
 * refuses absolute paths and "..". The data directory itself becomes ".". */
static int confine(const char *in, char *out)
{
    size_t n = 0;
    if (in[0] == '/')
        return -G_EACCES;
    for (const char *s = in; *s;) {
        size_t len = strcspn(s, "/");
        if (len == 2 && s[0] == '.' && s[1] == '.')
            return -G_EACCES;
        if (len && !(len == 1 && s[0] == '.')) {
            if (n)
                out[n++] = '/';
            memcpy(out + n, s, len);
            n += len;
        }
        s += len + (s[len] == '/');
    }
    if (!n)
        out[n++] = '.';
    out[n] = 0;
    return 0;
}

static int guest_path(const pyro_platform *p, uint32_t addr, char *out)
{
    char raw[PYRO_PATH_LIMIT];
    int r = guest_string(p, addr, raw, sizeof raw);
    return r ? r : confine(raw, out);
}

static int is_iwad(const pyro_platform *p, const char *path)
{
    return p->iwad && !strcmp(path, "doom1.wad");
}

static int new_handle(pyro_platform *p, host_file *f)
{
    for (int i = 0; i < PYRO_HANDLES; i++)
        if (!p->files[i]) {
            p->files[i] = f;
            return i + 1;
        }
    host_close(f);
    return -G_EMFILE;
}

static host_file *handle_file(const pyro_platform *p)
{
    return p->handle >= 1 && p->handle <= PYRO_HANDLES ? p->files[p->handle - 1] : NULL;
}

static int32_t storage_open(pyro_platform *p, int writing)
{
    char path[PYRO_PATH_LIMIT];
    host_file *f = NULL;
    int r = guest_path(p, p->path, path);
    if (r)
        return r;
    if (is_iwad(p, path)) {
        if (writing)
            return -G_EROFS;
        r = host_open_path(p->iwad, &f);
    } else if (!p->dir) {
        return writing ? -G_EROFS : -G_ENOENT;
    } else {
        r = host_open_in(p->dir, path, writing, &f);
    }
    return r ? r : new_handle(p, f);
}

static int32_t storage_transfer(pyro_platform *p, int writing)
{
    host_file *f = handle_file(p);
    if (!f)
        return -G_EBADF;
    if (p->offset > INT32_MAX || p->count > INT32_MAX)
        return -G_EINVAL;
    uint32_t count = p->count;
    if (count > INT32_MAX - p->offset) {
        if (writing)
            return -G_EFBIG;
        count = INT32_MAX - p->offset;
    }
    if (!count)
        return 0;
    if (!guest_range(p, p->buffer, count))
        return -G_EFAULT;
    uint8_t *buf = p->m->ram + p->buffer;
    int32_t done = writing ? host_pwrite(f, buf, count, p->offset)
                           : host_pread(f, buf, count, p->offset);
    if (!writing && done > 0)
        memset(p->m->ram_init + p->buffer, 1, (size_t)done);
    return done;
}

static int32_t storage_command(pyro_platform *p, uint32_t cmd)
{
    char path[PYRO_PATH_LIMIT], other[PYRO_PATH_LIMIT];
    host_file *f;
    int64_t size;
    int r;
    switch (cmd) {
    case PYRO_OPEN_R: return storage_open(p, 0);
    case PYRO_OPEN_W: return storage_open(p, 1);
    case PYRO_CLOSE:
        if (!(f = handle_file(p)))
            return -G_EBADF;
        p->files[p->handle - 1] = NULL;
        return host_close(f);
    case PYRO_SIZE:
        if (!(f = handle_file(p)))
            return -G_EBADF;
        size = host_size(f);
        return size > INT32_MAX ? -G_EOVERFLOW : (int32_t)size;
    case PYRO_READ:  return storage_transfer(p, 0);
    case PYRO_WRITE: return storage_transfer(p, 1);
    case PYRO_REMOVE: case PYRO_MKDIR: case PYRO_RENAME:
        if ((r = guest_path(p, p->path, path)))
            return r;
        if (cmd == PYRO_RENAME && (r = guest_path(p, p->buffer, other)))
            return r;
        if (is_iwad(p, path) || (cmd == PYRO_RENAME && is_iwad(p, other)) || !p->dir)
            return -G_EROFS;
        return cmd == PYRO_REMOVE ? host_remove_in(p->dir, path)
             : cmd == PYRO_MKDIR  ? host_mkdir_in(p->dir, path)
                                  : host_rename_in(p->dir, path, other);
    default:
        return -G_ENOSYS;
    }
}

/* ---- MMIO registers ---- */

uint32_t pyro_platform_ms(pyro_platform *p)
{
    if (p->host.clock_ms)
        return p->host.clock_ms(p->host.ctx);
    return (uint32_t)(p->m->cycles / p->cycles_per_ms + p->slept_ms);
}

uint64_t pyro_platform_us(pyro_platform *p)
{
    if (p->host.clock_us)
        return p->host.clock_us(p->host.ctx);
    if (p->host.clock_ms)
        return (uint64_t)p->host.clock_ms(p->host.ctx) * 1000;
    uint64_t run = p->cycles_per_ms == UINT64_MAX ? 0 : p->m->cycles * 1000 / p->cycles_per_ms;
    return run + p->slept_ms * 1000;
}

int pyro_platform_key(pyro_platform *p, int pressed, uint8_t doom_key)
{
    if (p->key_count == PYRO_KEY_QUEUE) {
        p->keys_dropped++;
        return -1;
    }
    p->keys[(p->key_head + p->key_count++) % PYRO_KEY_QUEUE] =
        0x80000000u | (uint32_t)!!pressed << 8 | doom_key;
    return 0;
}

static uint32_t read_reg(pyro_machine *m, void *ctx, uint32_t off)
{
    (void)m;
    pyro_platform *p = ctx;
    if (p->ext && off >= p->ext_first && off < p->ext_end)
        return p->ext_read(p->ext, off);
    switch (off) {
    case PYRO_TICKS:
        return pyro_platform_ms(p);
    case PYRO_KEY: {
        if (!p->key_count)
            return 0;
        uint32_t event = p->keys[p->key_head];
        p->key_head = (p->key_head + 1) % PYRO_KEY_QUEUE;
        p->key_count--;
        return event;
    }
    case PYRO_RESULT:
        return (uint32_t)p->result;
    default:
        refuse(p, "read of MMIO offset 0x%03x, which is not readable", off);
        return 0;
    }
}

static void write_reg(pyro_machine *m, void *ctx, uint32_t off, uint32_t v, unsigned strobes)
{
    pyro_platform *p = ctx;
    if (strobes != 15) {
        refuse(p, "MMIO offset 0x%03x written with strobes %x; only 32-bit stores are allowed",
               off, strobes);
        return;
    }
    if (p->ext && off >= p->ext_first && off < p->ext_end) {
        p->ext_write(p->ext, off, v);
        return;
    }
    switch (off) {
    case PYRO_TX:
        if (p->host.console)
            p->host.console(p->host.ctx, (uint8_t)v);
        else if (putchar(v & 0xff) == '\n')
            fflush(stdout);
        return;
    case PYRO_SLEEP:
        if (!p->host.clock_ms) {
            p->slept_ms += v;
        } else if (p->host.sleep) {
            p->host.sleep(p->host.ctx, v);
        } else {
            host_sleep_ms(v);
        }
        return;
    case PYRO_PRESENT:
    case PYRO_PRESENT_320:
        if (v % 4 || !guest_range(p, v, off == PYRO_PRESENT ? PYRO_FB_BYTES : 320*200*4)) {
            refuse(p, "PRESENT of invalid framebuffer %08x", v);
            return;
        }
        p->width = off == PYRO_PRESENT ? PYRO_FB_WIDTH : 320;
        p->height = off == PYRO_PRESENT ? PYRO_FB_HEIGHT : 200;
        p->frame_addr = v;
        p->frames++;
        if (p->stop_on_present)
            m->device_signal = PYRO_DEVICE_STOP;
        return;
    case PYRO_TITLE: {
        char title[PYRO_PATH_LIMIT];
        if (guest_string(p, v, title, sizeof title)) {
            refuse(p, "TITLE at %08x is not a NUL-terminated string in RAM", v);
            return;
        }
        snprintf(p->title, sizeof p->title, "%.*s", (int)sizeof p->title - 1, title);
        p->titles++;
        return;
    }
    case PYRO_PATH:   p->path = v; return;
    case PYRO_HANDLE: p->handle = v; return;
    case PYRO_OFFSET: p->offset = v; return;
    case PYRO_BUFFER: p->buffer = v; return;
    case PYRO_COUNT:  p->count = v; return;
    case PYRO_CMD:    p->result = storage_command(p, v); return;
    default:
        refuse(p, "write of MMIO offset 0x%03x, which is not writable", off);
    }
}

int pyro_platform_init(pyro_platform *p, pyro_machine *m, const char *data_dir, const char *iwad)
{
    memset(p, 0, sizeof *p);
    p->m = m;
    p->cycles_per_ms = 100000; /* nominal 100 MHz */
    if (iwad) {
        char why[200];
        if (!host_readable(iwad, why, sizeof why)) {
            snprintf(p->error, sizeof p->error, "cannot read IWAD %s: %s", iwad, why);
            return -1;
        }
        size_t n = strlen(iwad) + 1;
        if ((p->iwad = malloc(n)))
            memcpy(p->iwad, iwad, n);
    }
    if (data_dir && !(p->dir = host_dir_open(data_dir, p->error, sizeof p->error)))
        return -1;
    pyro_device d = {"platform", PYRO_MMIO, 4096, p, read_reg, write_reg};
    if (pyro_map(m, &d)) {
        snprintf(p->error, sizeof p->error, "MMIO window overlaps RAM or another device");
        return -1;
    }
    return 0;
}

void pyro_platform_close(pyro_platform *p)
{
    for (int i = 0; i < PYRO_HANDLES; i++)
        if (p->files[i]) {
            host_close(p->files[i]);
            p->files[i] = NULL;
        }
    host_dir_close(p->dir);
    p->dir = NULL;
    free(p->iwad);
    p->iwad = NULL;
}

/* ---- Doom key names (doomkeys.h codes) ---- */

static int same_name(const char *a, const char *b)     /* ASCII, case-insensitive */
{
    for (;; a++, b++) {
        int x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a, y = *b >= 'A' && *b <= 'Z' ? *b + 32 : *b;
        if (x != y || !x)
            return x != y;
    }
}

int pyro_doom_key(const char *name)
{
    static const struct { const char *name; int code; } names[] = {
        {"enter", 13}, {"escape", 27}, {"esc", 27}, {"tab", 9}, {"backspace", 0x7f},
        {"space", 0xa2}, {"use", 0xa2}, {"ctrl", 0xa3}, {"fire", 0xa3},
        {"up", 0xad}, {"down", 0xaf}, {"left", 0xac}, {"right", 0xae},
        {"strafe_l", 0xa0}, {"strafe_r", 0xa1}, {"shift", 0x80 + 0x36},
        {"alt", 0x80 + 0x38}, {"pause", 0xff}, {"equals", '='}, {"minus", '-'},
        {"home", 0x80 + 0x47}, {"end", 0x80 + 0x4f}, {"pgup", 0x80 + 0x49},
        {"pgdn", 0x80 + 0x51}, {"ins", 0x80 + 0x52}, {"del", 0x80 + 0x53},
        {"capslock", 0x80 + 0x3a},
    };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (!same_name(name, names[i].name))
            return names[i].code;
    if ((name[0] == 'f' || name[0] == 'F') && name[1] >= '1' && name[1] <= '9') {
        int n = atoi(name + 1);
        if (n >= 1 && n <= 10)
            return 0x80 + 0x3b + n - 1;
        if (n == 11 || n == 12)
            return 0x80 + 0x57 + n - 11;
    }
    if (name[0] && !name[1] && name[0] > ' ' && name[0] < 0x7f)
        return name[0] >= 'A' && name[0] <= 'Z' ? name[0] + 32 : name[0];
    return -1;
}
