/* Pyro-32 platform ABI v1 peripherals: console, timer, keyboard queue,
 * framebuffer present, window title and synchronous file storage. */
#define _DEFAULT_SOURCE
#include "platform.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* Guest errno numbers (POSIX/Linux values, independent of the host OS). */
enum {
    G_EPERM = 1, G_ENOENT = 2, G_EIO = 5, G_EBADF = 9, G_ENOMEM = 12, G_EACCES = 13,
    G_EFAULT = 14, G_EBUSY = 16, G_EEXIST = 17, G_EXDEV = 18, G_ENOTDIR = 20,
    G_EISDIR = 21, G_EINVAL = 22, G_ENFILE = 23, G_EMFILE = 24, G_EFBIG = 27,
    G_ENOSPC = 28, G_EROFS = 30, G_ENAMETOOLONG = 36, G_ENOSYS = 38,
    G_ENOTEMPTY = 39, G_ELOOP = 40, G_EOVERFLOW = 75,
};

static int guest_errno(int e)
{
    switch (e) {
    case EPERM: return G_EPERM;         case ENOENT: return G_ENOENT;
    case EBADF: return G_EBADF;         case ENOMEM: return G_ENOMEM;
    case EACCES: return G_EACCES;       case EFAULT: return G_EFAULT;
    case EBUSY: return G_EBUSY;         case EEXIST: return G_EEXIST;
    case EXDEV: return G_EXDEV;         case ENOTDIR: return G_ENOTDIR;
    case EISDIR: return G_EISDIR;       case EINVAL: return G_EINVAL;
    case ENFILE: return G_ENFILE;       case EMFILE: return G_EMFILE;
    case EFBIG: return G_EFBIG;         case ENOSPC: return G_ENOSPC;
    case EROFS: return G_EROFS;         case ENAMETOOLONG: return G_ENAMETOOLONG;
    case ENOTEMPTY: return G_ENOTEMPTY; case ELOOP: return G_ELOOP;
    case EOVERFLOW: return G_EOVERFLOW;
    default: return G_EIO;
    }
}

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

static int new_handle(pyro_platform *p, int fd)
{
    for (int i = 0; i < PYRO_HANDLES; i++)
        if (p->fds[i] < 0) {
            p->fds[i] = fd;
            return i + 1;
        }
    close(fd);
    return -G_EMFILE;
}

static int handle_fd(const pyro_platform *p)
{
    return p->handle >= 1 && p->handle <= PYRO_HANDLES ? p->fds[p->handle - 1] : -1;
}

static int32_t storage_open(pyro_platform *p, int writing)
{
    char path[PYRO_PATH_LIMIT];
    int r = guest_path(p, p->path, path), fd;
    if (r)
        return r;
    if (is_iwad(p, path)) {
        if (writing)
            return -G_EROFS;
        fd = open(p->iwad, O_RDONLY | O_CLOEXEC);
    } else if (p->dir_fd < 0) {
        return writing ? -G_EROFS : -G_ENOENT;
    } else if (writing) {
        fd = openat(p->dir_fd, path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
    } else {
        fd = openat(p->dir_fd, path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    }
    if (fd < 0)
        return -guest_errno(errno);
    struct stat st;
    int e = fstat(fd, &st) ? guest_errno(errno)
          : S_ISDIR(st.st_mode) ? G_EISDIR : !S_ISREG(st.st_mode) ? G_EACCES : 0;
    if (e) {
        close(fd);
        return -e;
    }
    return new_handle(p, fd);
}

static int32_t storage_transfer(pyro_platform *p, int writing)
{
    int fd = handle_fd(p);
    if (fd < 0)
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
    uint32_t done = 0;
    while (done < count) {
        ssize_t n = writing ? pwrite(fd, buf + done, count - done, (off_t)p->offset + done)
                            : pread(fd, buf + done, count - done, (off_t)p->offset + done);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && !done)
            return -guest_errno(errno);
        if (n <= 0)
            break;
        done += (uint32_t)n;
    }
    if (!writing)
        memset(p->m->ram_init + p->buffer, 1, done);
    return (int32_t)done;
}

static int32_t storage_command(pyro_platform *p, uint32_t cmd)
{
    char path[PYRO_PATH_LIMIT], other[PYRO_PATH_LIMIT];
    int r, fd;
    struct stat st;
    switch (cmd) {
    case PYRO_OPEN_R: return storage_open(p, 0);
    case PYRO_OPEN_W: return storage_open(p, 1);
    case PYRO_CLOSE:
        if ((fd = handle_fd(p)) < 0)
            return -G_EBADF;
        p->fds[p->handle - 1] = -1;
        return close(fd) ? -guest_errno(errno) : 0;
    case PYRO_SIZE:
        if ((fd = handle_fd(p)) < 0)
            return -G_EBADF;
        if (fstat(fd, &st))
            return -guest_errno(errno);
        return st.st_size > INT32_MAX ? -G_EOVERFLOW : (int32_t)st.st_size;
    case PYRO_READ:  return storage_transfer(p, 0);
    case PYRO_WRITE: return storage_transfer(p, 1);
    case PYRO_REMOVE: case PYRO_MKDIR: case PYRO_RENAME:
        if ((r = guest_path(p, p->path, path)))
            return r;
        if (cmd == PYRO_RENAME && (r = guest_path(p, p->buffer, other)))
            return r;
        if (is_iwad(p, path) || (cmd == PYRO_RENAME && is_iwad(p, other)) || p->dir_fd < 0)
            return -G_EROFS;
        r = cmd == PYRO_REMOVE ? unlinkat(p->dir_fd, path, 0)
          : cmd == PYRO_MKDIR  ? mkdirat(p->dir_fd, path, 0755)
                               : renameat(p->dir_fd, path, p->dir_fd, other);
        return r ? -guest_errno(errno) : 0;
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
            struct timespec t = {v / 1000, (long)(v % 1000) * 1000000};
            nanosleep(&t, NULL);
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
        snprintf(p->title, sizeof p->title, "%s", title);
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
    p->dir_fd = -1;
    for (int i = 0; i < PYRO_HANDLES; i++)
        p->fds[i] = -1;
    if (iwad) {
        if (access(iwad, R_OK)) {
            snprintf(p->error, sizeof p->error, "cannot read IWAD %s: %s", iwad, strerror(errno));
            return -1;
        }
        p->iwad = strdup(iwad);
    }
    if (data_dir) {
        if (mkdir(data_dir, 0755) && errno != EEXIST) {
            snprintf(p->error, sizeof p->error, "cannot create %s: %s", data_dir, strerror(errno));
            return -1;
        }
        p->dir_fd = open(data_dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (p->dir_fd < 0) {
            snprintf(p->error, sizeof p->error, "cannot open %s: %s", data_dir, strerror(errno));
            return -1;
        }
    }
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
        if (p->fds[i] >= 0)
            close(p->fds[i]);
    if (p->dir_fd >= 0)
        close(p->dir_fd);
    free(p->iwad);
    p->iwad = NULL;
    p->dir_fd = -1;
}

/* ---- Doom key names (doomkeys.h codes) ---- */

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
        if (!strcasecmp(name, names[i].name))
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
