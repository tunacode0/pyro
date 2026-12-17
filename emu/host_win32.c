/* host.h for native Windows 10/11 (MSVC, clang-cl or MinGW-w64).
 *
 * Narrow (-A) Win32 calls are used throughout: the executables embed a
 * manifest (emu/windows/pyro.manifest) that sets the process code page to
 * UTF-8 and enables long paths, so argv, fopen() and these calls all take
 * UTF-8, as on POSIX hosts.
 *
 * Guest paths arrive confined by platform.c ('/'-separated, no "..").
 * Components that are only special on Windows are refused here with EACCES,
 * so a guest cannot escape the data directory or reach a device:
 * backslashes, drive letters and alternate streams (':'), the reserved
 * characters <>"|?*, control characters, trailing dots or spaces, and the
 * device names CON, PRN, AUX, NUL, COM1-9 and LPT1-9 (with any extension). */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "host.h"

#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <stdlib.h>
#include <string.h>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

struct host_dir { char path[MAX_PATH * 4]; };
struct host_file { HANDLE h; int writable; };

static int guest_error(DWORD e)
{
    switch (e) {
    case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: case ERROR_INVALID_DRIVE:
    case ERROR_BAD_NETPATH: case ERROR_BAD_NET_NAME:
        return G_ENOENT;
    case ERROR_ACCESS_DENIED: case ERROR_INVALID_ACCESS: return G_EACCES;
    case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: case ERROR_BUSY: return G_EBUSY;
    case ERROR_ALREADY_EXISTS: case ERROR_FILE_EXISTS: return G_EEXIST;
    case ERROR_DIR_NOT_EMPTY: return G_ENOTEMPTY;
    case ERROR_DIRECTORY: return G_ENOTDIR;
    case ERROR_TOO_MANY_OPEN_FILES: return G_EMFILE;
    case ERROR_NOT_ENOUGH_MEMORY: case ERROR_OUTOFMEMORY: return G_ENOMEM;
    case ERROR_DISK_FULL: case ERROR_HANDLE_DISK_FULL: return G_ENOSPC;
    case ERROR_WRITE_PROTECT: return G_EROFS;
    case ERROR_FILENAME_EXCED_RANGE: return G_ENAMETOOLONG;
    case ERROR_NOT_SAME_DEVICE: return G_EXDEV;
    case ERROR_INVALID_HANDLE: return G_EBADF;
    case ERROR_CANT_RESOLVE_FILENAME: return G_ELOOP;
    case ERROR_INVALID_NAME: case ERROR_INVALID_PARAMETER: case ERROR_NEGATIVE_SEEK: return G_EINVAL;
    default: return G_EIO;
    }
}

static int last_error(void) { return -guest_error(GetLastError()); }

static void message(DWORD e, char *out, size_t n)
{
    if (!FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, e, 0,
                        out, (DWORD)n, NULL))
        snprintf(out, n, "Windows error %lu", (unsigned long)e);
    for (size_t len = strlen(out); len && (out[len - 1] == '\n' || out[len - 1] == '\r'); )
        out[--len] = 0;
}

void host_init(void)
{
    _setmode(_fileno(stdout), _O_BINARY);   /* guest "\n" stays one byte */
    SetConsoleOutputCP(CP_UTF8);
}

static int reserved_device(const char *s, size_t len)
{
    static const char *names[] = {"CON", "PRN", "AUX", "NUL"};
    size_t stem = 0;
    while (stem < len && s[stem] != '.')
        stem++;
    for (unsigned i = 0; i < 4; i++)
        if (stem == 3 && !_strnicmp(s, names[i], 3))
            return 1;
    return stem == 4 && (!_strnicmp(s, "COM", 3) || !_strnicmp(s, "LPT", 3)) &&
           s[3] >= '1' && s[3] <= '9';
}

/* Absolute Windows path of a confined guest path, or a negative guest errno. */
static int full_path(const host_dir *d, const char *rel, char *out, size_t n)
{
    if (strcmp(rel, ".")) {
        for (const char *s = rel; *s;) {
            size_t len = strcspn(s, "/");
            if (!len || s[len - 1] == '.' || s[len - 1] == ' ' || reserved_device(s, len))
                return -G_EACCES;
            for (size_t i = 0; i < len; i++)
                if ((unsigned char)s[i] < 32 || strchr("\\:<>\"|?*", s[i]))
                    return -G_EACCES;
            s += len + (s[len] == '/');
        }
    }
    if ((size_t)snprintf(out, n, "%s\\%s", d->path, rel) >= n)
        return -G_ENAMETOOLONG;
    for (char *c = out; *c; c++)
        if (*c == '/')
            *c = '\\';
    return 0;
}

host_dir *host_dir_open(const char *path, char *err, size_t err_len)
{
    char why[256];
    if (!CreateDirectoryA(path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        message(GetLastError(), why, sizeof why);
        snprintf(err, err_len, "cannot create %s: %s", path, why);
        return NULL;
    }
    DWORD attr = GetFileAttributesA(path);
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        snprintf(err, err_len, "cannot open %s: not a directory", path);
        return NULL;
    }
    host_dir *d = malloc(sizeof *d);
    DWORD len = d ? GetFullPathNameA(path, (DWORD)sizeof d->path, d->path, NULL) : 0;
    if (!len || len >= sizeof d->path) {
        snprintf(err, err_len, "cannot open %s: path too long", path);
        free(d);
        return NULL;
    }
    while (len > 3 && (d->path[len - 1] == '\\' || d->path[len - 1] == '/'))
        d->path[--len] = 0;
    return d;
}

void host_dir_close(host_dir *d)
{
    free(d);
}

/* Open a handle without following a final reparse point (symlink, junction). */
static int open_handle(const char *path, int writing, host_file **out)
{
    DWORD attr = GetFileAttributesA(path);
    if (attr != INVALID_FILE_ATTRIBUTES) {
        if (attr & FILE_ATTRIBUTE_REPARSE_POINT)
            return -G_ELOOP;
        if (attr & FILE_ATTRIBUTE_DIRECTORY)
            return -G_EISDIR;
    } else if (!writing) {
        return last_error();
    }
    HANDLE h = CreateFileA(path, writing ? GENERIC_WRITE : GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           writing ? CREATE_ALWAYS : OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return last_error();
    BY_HANDLE_FILE_INFORMATION info;
    int e = !GetFileInformationByHandle(h, &info) ? guest_error(GetLastError())
          : info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT ? G_ELOOP
          : info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? G_EISDIR
          : GetFileType(h) != FILE_TYPE_DISK ? G_EACCES : 0;
    host_file *f = e ? NULL : malloc(sizeof *f);
    if (!f) {
        CloseHandle(h);
        return -(e ? e : G_ENOMEM);
    }
    f->h = h;
    f->writable = writing;
    *out = f;
    return 0;
}

int host_open_in(host_dir *d, const char *rel, int writing, host_file **out)
{
    char path[MAX_PATH * 4];
    int r = full_path(d, rel, path, sizeof path);
    return r ? r : open_handle(path, writing, out);
}

int host_open_path(const char *path, host_file **out)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return last_error();
    host_file *f = malloc(sizeof *f);
    if (!f) {
        CloseHandle(h);
        return -G_ENOMEM;
    }
    f->h = h;
    f->writable = 0;
    *out = f;
    return 0;
}

int host_close(host_file *f)
{
    int r = CloseHandle(f->h) ? 0 : last_error();
    free(f);
    return r;
}

int64_t host_size(host_file *f)
{
    LARGE_INTEGER size;
    return GetFileSizeEx(f->h, &size) ? (int64_t)size.QuadPart : last_error();
}

static int32_t transfer(host_file *f, void *buf, uint32_t n, uint32_t offset, int writing)
{
    if (f->writable != writing)
        return -G_EBADF;                    /* as POSIX: wrong direction for the handle */
    uint32_t done = 0;
    while (done < n) {
        OVERLAPPED at = {0};
        uint64_t pos = (uint64_t)offset + done;
        at.Offset = (DWORD)pos;
        at.OffsetHigh = (DWORD)(pos >> 32);
        DWORD got = 0;
        BOOL ok = writing ? WriteFile(f->h, (char *)buf + done, n - done, &got, &at)
                          : ReadFile(f->h, (char *)buf + done, n - done, &got, &at);
        if (!ok && GetLastError() == ERROR_HANDLE_EOF)
            break;
        if (!ok && !done)
            return last_error();
        if (!ok || !got)
            break;
        done += got;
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
    char path[MAX_PATH * 4];
    int r = full_path(d, rel, path, sizeof path);
    if (r)
        return r;
    if (!strcmp(rel, "."))
        return -G_EINVAL;                   /* never the data directory itself */
    DWORD attr = GetFileAttributesA(path);
    if (attr == INVALID_FILE_ATTRIBUTES)
        return last_error();
    if (attr & FILE_ATTRIBUTE_DIRECTORY)    /* removes a junction itself, not its target */
        return RemoveDirectoryA(path) ? 0 : last_error();
    if (attr & FILE_ATTRIBUTE_READONLY)     /* POSIX unlink ignores the file's own mode */
        SetFileAttributesA(path, attr & ~(DWORD)FILE_ATTRIBUTE_READONLY);
    return DeleteFileA(path) ? 0 : last_error();
}

int host_mkdir_in(host_dir *d, const char *rel)
{
    char path[MAX_PATH * 4];
    int r = full_path(d, rel, path, sizeof path);
    if (r)
        return r;
    if (!strcmp(rel, "."))
        return -G_EEXIST;
    return CreateDirectoryA(path, NULL) ? 0 : last_error();
}

int host_rename_in(host_dir *d, const char *from, const char *to)
{
    char a[MAX_PATH * 4], b[MAX_PATH * 4];
    int r = full_path(d, from, a, sizeof a);
    if (!r)
        r = full_path(d, to, b, sizeof b);
    if (r)
        return r;
    if (!strcmp(from, ".") || !strcmp(to, "."))
        return -G_EINVAL;
    return MoveFileExA(a, b, MOVEFILE_REPLACE_EXISTING) ? 0 : last_error();
}

int host_readable(const char *path, char *err, size_t err_len)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        message(GetLastError(), err, err_len);
        return 0;
    }
    CloseHandle(h);
    return 1;
}

double host_seconds(void)
{
    static LARGE_INTEGER freq;
    LARGE_INTEGER now;
    if (!freq.QuadPart)
        QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart / (double)freq.QuadPart;
}

void host_sleep_ms(uint32_t ms)
{
    /* Sleep() rounds up to the 15.6 ms scheduler tick; a high-resolution
     * waitable timer (Windows 10 1803+) sleeps for the requested time. */
    static HANDLE timer;
    static int tried;
    if (!tried) {
        tried = 1;
        timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                       TIMER_ALL_ACCESS);
    }
    LARGE_INTEGER due;
    due.QuadPart = -(LONGLONG)ms * 10000;   /* relative, 100 ns units */
    if (timer && SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE))
        WaitForSingleObject(timer, INFINITE);
    else
        Sleep(ms);
}

int host_temp_dir(const char *prefix, char *out, size_t out_len)
{
    char base[MAX_PATH + 1];
    DWORD len = GetTempPathA(sizeof base, base);
    if (!len || len > MAX_PATH)
        return -1;
    for (unsigned i = 0; i < 1000; i++) {
        unsigned tag = (unsigned)GetCurrentProcessId() * 7919u + (unsigned)GetTickCount() + i;
        if ((size_t)snprintf(out, out_len, "%s%s-%08x", base, prefix, tag) >= out_len)
            return -1;
        if (CreateDirectoryA(out, NULL))
            return 0;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            return -1;
    }
    return -1;
}

int host_remove_path(const char *path)
{
    DWORD attr = GetFileAttributesA(path);
    if (attr == INVALID_FILE_ATTRIBUTES)
        return -1;
    return (attr & FILE_ATTRIBUTE_DIRECTORY ? RemoveDirectoryA(path) : DeleteFileA(path)) ? 0 : -1;
}

int host_exists(const char *path)
{
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

/* Create each missing prefix (failures on a drive or server prefix are expected), then
 * require a directory at the end. */
static int make_dirs(char *path)
{
    for (char *c = path + 1; *c; c++)
        if ((*c == '\\' || *c == '/') && c[-1] != ':' && c[-1] != '\\') {
            char keep = *c;
            *c = 0;
            CreateDirectoryA(path, NULL);
            *c = keep;
        }
    CreateDirectoryA(path, NULL);
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) ? 0 : -1;
}

int host_user_dir(int kind, int create, char *out, size_t len, char *err, size_t err_len)
{
    const char *own = getenv("PYRO32_HOME"), *appdata = getenv("APPDATA");
    int n;
    (void)kind;
    if (own && *own)
        n = snprintf(out, len, "%s", own);
    else if (appdata && *appdata)
        n = snprintf(out, len, "%s\\Pyro-32", appdata);
    else {
        snprintf(err, err_len, "no per-user directory: APPDATA is not set (set PYRO32_HOME)");
        return -1;
    }
    if (n < 0 || (size_t)n >= len) {
        snprintf(err, err_len, "per-user directory path too long");
        return -1;
    }
    while (n > 3 && (out[n - 1] == '\\' || out[n - 1] == '/'))
        out[--n] = 0;
    if (create && make_dirs(out)) {
        snprintf(err, err_len, "cannot create %s (Windows error %lu)", out, (unsigned long)GetLastError());
        return -1;
    }
    return 0;
}

int host_stderr_unseen(void)
{
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    DWORD ids[2];
    if (!h || h == INVALID_HANDLE_VALUE)
        return 1;                                   /* no console at all */
    if (GetFileType(h) != FILE_TYPE_CHAR)
        return 0;                                   /* redirected: something collects it */
    return GetConsoleProcessList(ids, 2) == 1;      /* our own console, closed at exit */
}
#endif
