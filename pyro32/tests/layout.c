#include <pyro_platform.h>
#include <stdlib.h>
#include <string.h>
static int bss[18000];
static unsigned init = 0x89abcdef;
static unsigned *ref = &init;
int main(void) {
    int local;
    if ((unsigned)&local < PYRO_HEAP_END || (unsigned)&local >= PYRO_STACK_TOP) return 1;
    if (*ref != 0x89abcdef || bss[17999]) return 2;
    bss[17999] = 42;
    char *zone = malloc(6u<<20);
    if ((unsigned)zone != PYRO_HEAP_BASE+16) return 3;
    zone[(6u<<20)-1] = 98;
    int *p = calloc(4,4);
    if (!p || p[3] || ((unsigned)p & 15)) return 4;
    p[2] = 15;
    p = realloc(p,100);
    if (!p || p[2] != 15 || zone[(6u<<20)-1] != 98) return 5;
    char *s = strdup("pyro");
    if (!s || s[3] != 'o') return 6;
    if (calloc(0x80000000u,2) || malloc(14u<<20)) return 7;
    free(zone); free(s); free(p);
    if (malloc(12u<<20) != zone) return 8;
    return bss[17999];
}
