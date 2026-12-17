// Guest-specific limits and error paths independent of host resource limits.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(void) {
    if (getenv("PATH") || getenv("") || getenv("x=y")) return 1;
    char *p = malloc(3);
    if (!p) return 2;
    p[0] = 'a'; p[1] = 'b'; p[2] = 'c';
    errno = 0;
    if (realloc(p, 16u<<20) || errno != ENOMEM || p[2] != 'c') return 3;
    p = realloc(p, 5);
    if (!p) return 4;
    p[3] = 'd'; p[4] = 'e';
    p = realloc(p, 48);
    if (!p || p[0] != 'a' || p[4] != 'e') return 5;
    free(p);
    errno = 0;
    if (calloc(0x80000000u, 2) || errno != ENOMEM) return 6;
    if (isatty(-1) || errno != EBADF) return 7;
    if (isatty(1) || errno != ENOTTY) return 8;
    char c;
    if (fread(&c,1,1,stdin) || errno != ENOSYS) return 9;
    if (fopen("unsupported","a") || errno != EINVAL) return 10;
    FILE *f = fopen("fixture","rb");
    if (!f) return 11;
    errno = 0;
    if (fprintf(f, "x") >= 0 || errno != EBADF) return 12;
    if (fseek(f, 2147483647, SEEK_SET)) return 13;
    if (fseek(f, 1, SEEK_CUR) != -1 || errno != EOVERFLOW) return 14;
    if (fclose(f)) return 15;
    return 0;
}
