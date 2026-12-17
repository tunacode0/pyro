/* host.h for macOS, Linux and other POSIX systems: the *at() family keeps all
 * guest storage relative to an open data-directory descriptor. */
#ifndef _WIN32
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include "host.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

struct host_dir { int fd; };
struct host_file { int fd; };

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

void host_init(void) {}

host_dir *host_dir_open(const char *path, char *err, size_t err_len)
{
    if (mkdir(path, 0755) && errno != EEXIST) {
        snprintf(err, err_len, "cannot create %s: %s", path, strerror(errno));
        return NULL;
    }
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    host_dir *d = fd >= 0 ? malloc(sizeof *d) : NULL;
    if (!d) {
        snprintf(err, err_len, "cannot open %s: %s", path, strerror(fd < 0 ? errno : ENOMEM));
        if (fd >= 0)
            close(fd);
        return NULL;
    }
    d->fd = fd;
    return d;
}

void host_dir_close(host_dir *d)
{
    if (d) {
        close(d->fd);
        free(d);
    }
}

/* A regular file, or the guest error for what fd refers to. */
static int wrap(int fd, host_file **out)
{
    if (fd < 0)
        return -guest_errno(errno);
    struct stat st;
    int e = fstat(fd, &st) ? guest_errno(errno)
          : S_ISDIR(st.st_mode) ? G_EISDIR : !S_ISREG(st.st_mode) ? G_EACCES : 0;
    host_file *f = e ? NULL : malloc(sizeof *f);
    if (!f) {
        close(fd);
        return -(e ? e : G_ENOMEM);
    }
    f->fd = fd;
    *out = f;
    return 0;
}

int host_open_in(host_dir *d, const char *rel, int writing, host_file **out)
{
    int flags = writing ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY;
    return wrap(openat(d->fd, rel, flags | O_CLOEXEC | O_NOFOLLOW, 0644), out);
}

int host_open_path(const char *path, host_file **out)
{
    return wrap(open(path, O_RDONLY | O_CLOEXEC), out);
}

int host_close(host_file *f)
{
    int r = close(f->fd) ? -guest_errno(errno) : 0;
    free(f);
    return r;
}

int64_t host_size(host_file *f)
{
    struct stat st;
    return fstat(f->fd, &st) ? -guest_errno(errno) : (int64_t)st.st_size;
}

static int32_t transfer(host_file *f, void *buf, uint32_t n, uint32_t offset, int writing)
{
    uint32_t done = 0;
    while (done < n) {
        ssize_t r = writing ? pwrite(f->fd, (char *)buf + done, n - done, (off_t)offset + done)
                            : pread(f->fd, (char *)buf + done, n - done, (off_t)offset + done);
        if (r < 0 && errno == EINTR)
            continue;
        if (r < 0 && !done)
            return -guest_errno(errno);
        if (r <= 0)
            break;
        done += (uint32_t)r;
    }
    return (int32_t)done;
}

int32_t host_pread(host_file *f, void *buf, uint32_t n, uint32_t offset)
{
    return transfer(f, buf, n, offset, 0);
}

int32_t host_pwrite(host_file *f, const void *buf, uint32_t n, uint32_t offset)
{
    return transfer(f, (void *)buf, n, offset, 1);
}

int host_remove_in(host_dir *d, const char *rel)
{
    /* C remove(): files and empty directories. unlink of a directory fails with
     * EPERM on macOS and EISDIR on Linux, so test the type for a host-independent result. */
    struct stat st;
    int dir = !fstatat(d->fd, rel, &st, AT_SYMLINK_NOFOLLOW) && S_ISDIR(st.st_mode);
    return unlinkat(d->fd, rel, dir ? AT_REMOVEDIR : 0) ? -guest_errno(errno) : 0;
}

int host_mkdir_in(host_dir *d, const char *rel)
{
    return mkdirat(d->fd, rel, 0755) ? -guest_errno(errno) : 0;
}

int host_rename_in(host_dir *d, const char *from, const char *to)
{
    return renameat(d->fd, from, d->fd, to) ? -guest_errno(errno) : 0;
}

int host_readable(const char *path, char *err, size_t err_len)
{
    if (!access(path, R_OK))
        return 1;
    snprintf(err, err_len, "%s", strerror(errno));
    return 0;
}

double host_seconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

void host_sleep_ms(uint32_t ms)
{
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000};
    while (nanosleep(&t, &t) && errno == EINTR)
        ;
}

int host_temp_dir(const char *prefix, char *out, size_t out_len)
{
    const char *tmp = getenv("TMPDIR");
    if ((size_t)snprintf(out, out_len, "%s/%s-XXXXXX", tmp && *tmp ? tmp : "/tmp", prefix) >= out_len)
        return -1;
    return mkdtemp(out) ? 0 : -1;
}

int host_remove_path(const char *path)
{
    return remove(path) ? -1 : 0;
}

int host_exists(const char *path)
{
    struct stat st;
    return lstat(path, &st) == 0;
}

/* mkdir -p: create each missing prefix, then require a directory at the end. */
static int make_dirs(char *path)
{
    for (char *c = path + 1; *c; c++)
        if (*c == '/') {
            *c = 0;
            mkdir(path, 0755);
            *c = '/';
        }
    struct stat st;
    return (mkdir(path, 0755) && errno != EEXIST) || stat(path, &st) || !S_ISDIR(st.st_mode) ? -1 : 0;
}

int host_user_dir(int kind, int create, char *out, size_t len, char *err, size_t err_len)
{
    const char *own = getenv("PYRO32_HOME"), *home = getenv("HOME"), *xdg = NULL;
    int n;
    if (own && *own)
        n = snprintf(out, len, "%s", own);
#ifdef __APPLE__
    else if (home && *home)
        n = snprintf(out, len, "%s/Library/Application Support/Pyro-32", home);
#else
    else if ((xdg = getenv(kind == HOST_USER_CONFIG ? "XDG_CONFIG_HOME" : "XDG_DATA_HOME")) && *xdg == '/')
        n = snprintf(out, len, "%s/pyro-32", xdg);
    else if (home && *home)
        n = snprintf(out, len, "%s/%s/pyro-32", home, kind == HOST_USER_CONFIG ? ".config" : ".local/share");
#endif
    else {
        snprintf(err, err_len, "no per-user directory: HOME is not set (set PYRO32_HOME)");
        return -1;
    }
    (void)xdg, (void)kind;
    if (n < 0 || (size_t)n >= len) {
        snprintf(err, err_len, "per-user directory path too long");
        return -1;
    }
    while (n > 1 && out[n - 1] == '/')
        out[--n] = 0;
    if (create && make_dirs(out)) {
        snprintf(err, err_len, "cannot create %s: %s", out, strerror(errno));
        return -1;
    }
    return 0;
}

int host_stderr_unseen(void)
{
    return !isatty(STDERR_FILENO) && !isatty(STDIN_FILENO);
}
#endif
