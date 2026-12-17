/* Integer arithmetic vectors, printed identically by the host and by Pyro-32.
 * Differences point at compiler or runtime lowering, not at the engine. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef int fixed_t;

static fixed_t FixedMul(fixed_t a, fixed_t b) { return ((int64_t)a * (int64_t)b) >> 16; }

static fixed_t FixedDiv(fixed_t a, fixed_t b)   /* m_fixed.c */
{
    if ((abs(a) >> 14) >= abs(b))
        return (a ^ b) < 0 ? INT32_MIN : INT32_MAX;
    int64_t result = ((int64_t)a << 16) / b;
    return (fixed_t)result;
}

static uint32_t seed = 12345;
static uint32_t next(void)
{
    seed = seed * 1103515245u + 12345u;
    uint32_t hi = seed >> 16;
    seed = seed * 1103515245u + 12345u;
    return hi << 16 | seed >> 16;
}

/* Mix of small, boundary and random values. */
static uint32_t pick(void)
{
    static const uint32_t edge[] = {0, 1, 2, 0xffffffffu, 0x7fffffffu, 0x80000000u, 0x10000u,
                                    0xffff0000u, 0x8000u, 0xffff8000u, 3, 0xfffffffdu};
    uint32_t r = next();
    switch (r % 4) {
    case 0: return edge[(r >> 8) % 12];
    case 1: return (uint32_t)((int32_t)(r >> 8) >> (r % 24));   /* small signed */
    default: return next();
    }
}

static void out64(const char *op, int i, uint64_t v)
{
    printf("%s %d %08x%08x\n", op, i, (unsigned)(v >> 32), (unsigned)v);
}

int main(void)
{
    int n = 3000;
    for (int i = 0; i < n; i++) {
        uint32_t a = pick(), b = pick(), c = pick(), d = pick();
        int64_t x = (int64_t)((uint64_t)a << 32 | c), y = (int64_t)((uint64_t)b << 32 | d);
        int64_t sx = (int32_t)a, sy = (int32_t)b;
        unsigned sh = next() % 64;
        printf("fixedmul %d %08x\n", i, (unsigned)FixedMul((int)a, (int)b));
        if (b) printf("fixeddiv %d %08x\n", i, (unsigned)FixedDiv((int)a, (int)b));
        out64("mul64", i, (uint64_t)(x * y));
        out64("smul32to64", i, (uint64_t)(sx * sy));
        out64("umul32to64", i, (uint64_t)a * b);
        out64("shl64", i, (uint64_t)x << sh);
        out64("lshr64", i, (uint64_t)x >> sh);
        out64("ashr64", i, (uint64_t)(x >> sh));
        out64("ashr48", i, (uint64_t)(((int64_t)(int32_t)a << 16) >> (sh % 48)));
        if (y && !(x == INT64_MIN && y == -1)) {
            out64("sdiv64", i, (uint64_t)(x / y));
            out64("srem64", i, (uint64_t)(x % y));
        }
        if (y) {
            out64("udiv64", i, (uint64_t)x / (uint64_t)y);
            out64("urem64", i, (uint64_t)x % (uint64_t)y);
        }
        if (sy) {
            int64_t num = sx << 16;      /* FixedDiv's dividend shape */
            out64("sdiv48by32", i, (uint64_t)(num / sy));
        }
        if (b && !(a == 0x80000000u && b == 0xffffffffu)) {
            printf("sdiv32 %d %08x %08x\n", i, (unsigned)((int)a / (int)b), (unsigned)((int)a % (int)b));
            printf("udiv32 %d %08x %08x\n", i, a / b, a % b);
        }
        printf("cmp %d %d%d%d%d\n", i, x < y, (uint64_t)x < (uint64_t)y, (int)a < (int)b, a < b);
    }
    printf("done\n");
    return 0;
}
