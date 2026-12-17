/* SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <pyro_platform.h>

struct PyroFile { int handle, pos, writable, eof; };
static FILE input, output, errors, files[16];
FILE *stdin = &input, *stdout = &output, *stderr = &errors;

int fileno(FILE *f) {
    if (f == &input) return 0;
    if (f == &output) return 1;
    if (f == &errors) return 2;
    for (int i=0; i<16; ++i)
        if (f == files+i && f->handle) return i+3;
    errno = EBADF;
    return -1;
}

int isatty(int fd) {
    // The console is a byte sink, with no terminal driver or line discipline.
    if (fd < 0 || fd >= 19 || (fd >= 3 && !files[fd-3].handle)) errno = EBADF;
    else errno = ENOTTY;
    return 0;
}

int feof(FILE *f) { return f->eof; }

static int fail(int code) {
    errno = code;
    return -1;
}


static int command(unsigned op) {
    pyro_write(PYRO_CMD,op);
    int result = pyro_read(PYRO_RESULT);
    if (result < 0) errno = -result;
    return result;
}

FILE *fopen(const char *path, const char *mode) {
    if ((*mode != 'r' && *mode != 'w') ||
        (mode[1] && (mode[1] != 'b' || mode[2]))) { errno=EINVAL; return NULL; }
    for (int i=0; i<16; ++i) {
        FILE *f = &files[i];
        if (f->handle) continue;
        pyro_write(PYRO_PATH,(unsigned)path);
        f->writable = *mode == 'w';
        int h = command(f->writable ? PYRO_OPEN_W : PYRO_OPEN_R);
        if (h <= 0) return NULL;
        f->handle = h;
        f->pos = f->eof = 0;
        return f;
    }
    errno = EMFILE;
    return NULL;
}

int fclose(FILE *f) {
    if (!f->handle) return fail(EBADF);
    pyro_write(PYRO_HANDLE,f->handle);
    f->handle = 0;
    return command(PYRO_CLOSE) < 0 ? EOF : 0;
}

int fflush(FILE *f) { return 0; } // All transactions complete synchronously.
long ftell(FILE *f) { return f->handle ? f->pos : fail(ESPIPE); }

int fseek(FILE *f, long off, int origin) {
    if (!f->handle) return fail(ESPIPE);
    int base = 0;
    if (origin == SEEK_CUR) base = f->pos;
    else if (origin == SEEK_END) {
        pyro_write(PYRO_HANDLE,f->handle);
        base = command(PYRO_SIZE);
        if (base < 0) return -1;
    } else if (origin != SEEK_SET) return fail(EINVAL);
    if (off < -base) return fail(EINVAL);
    if (off > 2147483647-base) return fail(EOVERFLOW);
    f->eof = 0;
    f->pos = base+off;
    return 0;
}

static size_t transfer(FILE *f, unsigned addr, size_t width, size_t count, int writing) {
    if (!width || !count) return 0;
    if (width > 2147483647u/count) { errno = EOVERFLOW; return 0; }
    unsigned n = width*count;
    if (writing && (f == &output || f == &errors)) {
        for (unsigned i=0; i<n; ++i) pyro_write(PYRO_TX,((unsigned char *)addr)[i]);
        return count;
    }
    if (f == &input && !writing) { errno = ENOSYS; return 0; }
    if (!f->handle || f->writable != writing) { errno = EBADF; return 0; }
    if (!writing && f->eof) return 0;
    if (n > 2147483647u-f->pos) { errno = EOVERFLOW; return 0; }
    pyro_write(PYRO_HANDLE,f->handle);
    pyro_write(PYRO_OFFSET,f->pos);
    pyro_write(PYRO_BUFFER,addr);
    pyro_write(PYRO_COUNT,n);
    int done = command(writing ? PYRO_WRITE : PYRO_READ);
    if (done < 0) return 0;
    if ((unsigned)done > n) { errno = EIO; return 0; }
    if (!writing && (unsigned)done < n) f->eof = 1;
    f->pos += done;
    return (unsigned)done/width;
}

size_t fread(void *s, size_t width, size_t count, FILE *f) {
    return transfer(f,(unsigned)s,width,count,0);
}
size_t fwrite(const void *s, size_t width, size_t count, FILE *f) {
    return transfer(f,(unsigned)s,width,count,1);
}
int putchar(int c) {
    pyro_write(PYRO_TX,c&255);
    return c&255;
}
int puts(const char *s) {
    while (*s) putchar(*s++);
    return putchar('\n');
}
int remove(const char *path) {
    pyro_write(PYRO_PATH,(unsigned)path);
    return command(PYRO_REMOVE);
}
int rename(const char *old, const char *next) {
    pyro_write(PYRO_PATH,(unsigned)old);
    pyro_write(PYRO_BUFFER,(unsigned)next);
    return command(PYRO_RENAME);
}
int mkdir(const char *path, mode_t mode) {
    pyro_write(PYRO_PATH,(unsigned)path);
    return command(PYRO_MKDIR);
}
// No shell is exposed by the freestanding platform.
int system(const char *cmd) { return cmd ? fail(ENOSYS) : 0; }
