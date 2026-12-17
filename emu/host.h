/* Host operating-system services for the virtual platform: confined file
 * storage, a monotonic clock and sleeping. host_posix.c (macOS, Linux) and
 * host_win32.c (native Windows) implement it; nothing else in emu/ calls the
 * OS file or time APIs directly. Paths are UTF-8 on every host.
 *
 * Storage results use the guest's errno numbering (Linux values, as in
 * docs/PLATFORM_SPEC.md), so a guest sees the same codes on every host. */
#ifndef PYRO_HOST_H
#define PYRO_HOST_H

#include <stdint.h>
#include <stdio.h>

enum {
    G_EPERM = 1, G_ENOENT = 2, G_EIO = 5, G_EBADF = 9, G_ENOMEM = 12, G_EACCES = 13,
    G_EFAULT = 14, G_EBUSY = 16, G_EEXIST = 17, G_EXDEV = 18, G_ENOTDIR = 20,
    G_EISDIR = 21, G_EINVAL = 22, G_ENFILE = 23, G_EMFILE = 24, G_EFBIG = 27,
    G_ENOSPC = 28, G_EROFS = 30, G_ENAMETOOLONG = 36, G_ENOSYS = 38,
    G_ENOTEMPTY = 39, G_ELOOP = 40, G_EOVERFLOW = 75,
};

typedef struct host_dir host_dir;
typedef struct host_file host_file;

/* Process setup: binary stdout (guest console bytes pass through unchanged). */
void host_init(void);

/* Open (creating if missing) the guest data directory. NULL with a message in err. */
host_dir *host_dir_open(const char *path, char *err, size_t err_len);
void host_dir_close(host_dir *d);

/* Every function below returns 0 or a non-negative count on success and a
 * negative guest errno on failure. rel is a path inside the data directory
 * that has already been confined: '/'-separated, no "..", no empty or "."
 * components, or exactly "." for the directory itself. The final component
 * is never followed if it is a symbolic link or other reparse point. */
int host_open_in(host_dir *d, const char *rel, int writing, host_file **out);
int host_open_path(const char *path, host_file **out);      /* read-only, e.g. the IWAD */
int host_close(host_file *f);
int64_t host_size(host_file *f);
int32_t host_pread(host_file *f, void *buf, uint32_t n, uint32_t offset);
int32_t host_pwrite(host_file *f, const void *buf, uint32_t n, uint32_t offset);
int host_remove_in(host_dir *d, const char *rel);     /* files and empty directories */
int host_mkdir_in(host_dir *d, const char *rel);
int host_rename_in(host_dir *d, const char *from, const char *to);

/* 1 if path names a readable file; otherwise 0 with a message in err. */
int host_readable(const char *path, char *err, size_t err_len);

/* Monotonic seconds since an arbitrary start, and a real-time sleep. */
double host_seconds(void);
void host_sleep_ms(uint32_t ms);

/* Per-user directory of the emulator, for configuration (HOST_USER_CONFIG) or
 * saved data (HOST_USER_DATA), written to out without a trailing separator:
 *   $PYRO32_HOME if set (both kinds; a portable install, e.g. on a USB stick)
 *   Windows  %APPDATA%\Pyro-32
 *   macOS    ~/Library/Application Support/Pyro-32
 *   others   $XDG_CONFIG_HOME/pyro-32 or ~/.config/pyro-32 (config),
 *            $XDG_DATA_HOME/pyro-32 or ~/.local/share/pyro-32 (data)
 * With create, the directory and its parents are created. 0, or -1 with a
 * message in err. */
enum { HOST_USER_CONFIG, HOST_USER_DATA };
#ifdef _WIN32
#define HOST_SEP "\\"
#else
#define HOST_SEP "/"
#endif
int host_user_dir(int kind, int create, char *out, size_t len, char *err, size_t err_len);

/* 1 when nobody is likely to read stderr: the process was started from a
 * file manager (on Windows, its console window closes when it exits). Fatal
 * errors are then also shown in a dialog. */
int host_stderr_unseen(void);

/* Helpers for tests and tools: a fresh private temporary directory (path
 * written to out), and removal of an empty directory or a file. 0 or -1. */
int host_temp_dir(const char *prefix, char *out, size_t out_len);
int host_remove_path(const char *path);
int host_exists(const char *path);

#endif
