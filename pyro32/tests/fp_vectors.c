// Host oracle for the integer-only helpers (also exercised on Pyro in fp_lower.c).
#include <stdint.h>
#include <stdio.h>
#define fabs pyro_abs_bits
#include "../fp.c"

typedef union { float f; unsigned u; } F;
typedef union { double d; U64 u; } D;
static unsigned state = 12345;
static unsigned next(void) { return state = state*1664525u+1013904223u; }
static int equal(unsigned x, F y) {
    return x == y.u || ((x & ~SIGN) > INF && (y.u & ~SIGN) > INF);
}
int main(void) {
    for (int i = 0; i < 50000; ++i) {
        F a = {.u=next()}, b = {.u=next()};
        D d = {.u=(U64)a.u << 32 | b.u};
        if (!equal(__mulsf3(a.u,b.u), (F){a.f*b.f}) ||
            !equal(__divsf3(a.u,b.u), (F){a.f/b.f}) ||
            !equal(__subsf3(a.u,b.u), (F){a.f-b.f}) ||
            !equal(__truncdfsf2(d.u), (F){(float)d.d}) ||
            !equal(__floatsisf((int)a.u), (F){(float)(int)a.u}) ||
            (a.f >= -2147483648.f && a.f < 2147483648.f && __fixsfsi(a.u) != (int)a.f) ||
            ((__ltdf2(d.u,__extendsfdf2(a.u)) < 0) != (d.d < a.f))) {
            printf("mismatch %08x %08x\n",a.u,b.u);
            return 1;
        }
    }
    puts("soft float: 50000 host comparisons passed");
}
