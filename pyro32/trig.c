/* SPDX-License-Identifier: MIT */
// Binary64 bit ABI, like fp.c. These constants use pi = 16 atan(1/5) - 4 atan(1/239).
#include <errno.h>
typedef unsigned long long U;
typedef long long S;
#define SIGN (1ULL << 63)
#define ONE (1ULL << 52)

// Little-endian words of floor(2^1152 / (2*pi)).
static const unsigned reciprocal[] = {
    0x47e35742u, 0x9afed7ecu, 0xe294a4bau, 0xcf41ce7du, 0xfaf97c5eu, 0x5d49eeb1u,
    0xa797fa8bu, 0xd3d18fd9u, 0xc9f2c26du, 0xdb4d9fb3u, 0xd6829b47u, 0xfbcbc462u,
    0xf7816603u, 0xc7fe25ffu, 0xef7e4a0eu, 0x272117e2u, 0x60d4ce7du, 0x4e64758eu,
    0xad17df90u, 0x3a671c09u, 0x4baed121u, 0xba208d7du, 0x2c4a69cfu, 0x3f877ac7u,
    0x82746487u, 0x01924bbau, 0x909374b8u, 0x6dc91b8eu, 0xf7aef158u, 0x7f9458eau,
    0x4f10e410u, 0x36d8a566u, 0x7d4d3770u, 0x7f09d5f4u, 0x9391054au, 0x28be60dbu,
};
// atan(2^-i) in turns scaled by 2^64.
static const S turns[] = {
    2305843009213693952LL, 1361218612134873190LL, 719230530580881038LL, 365092647525521947LL,
    183254791493294829LL, 91716730292036216LL, 45869556482713130LL, 22936177926750895LL,
    11468263948075831LL, 5734153847876408LL, 2867079658191483LL, 1433540170878135LL,
    716770128161890LL, 358385069421298LL, 179192535378193LL, 89596267772540LL,
    44798133896700LL, 22399066949654LL, 11199533474990LL, 5599766737515LL,
    2799883368760LL, 1399941684380LL, 699970842190LL, 349985421095LL,
    174992710548LL, 87496355274LL, 43748177637LL, 21874088818LL,
    10937044409LL, 5468522205LL, 2734261102LL, 1367130551LL,
    683565276LL, 341782638LL, 170891319LL, 85445659LL,
    42722830LL, 21361415LL, 10680707LL, 5340354LL,
    2670177LL, 1335088LL, 667544LL, 333772LL,
    166886LL, 83443LL, 41722LL, 20861LL,
    10430LL, 5215LL, 2608LL, 1304LL,
    652LL, 326LL, 163LL, 81LL,
    41LL, 20LL, 10LL, 5LL,
    3LL, 1LL,
};
// atan(2^-i) in radians scaled by 2^61.
static const S radians[] = {
    1811004864519280711LL, 1069098597953152948LL, 564882337777596249LL, 286743094836456889LL,
    143927976672616092LL, 72034151524184357LL, 36025865417378411LL, 18014032019027246LL,
    9007153442175927LL, 4503593900760542LL, 2251799097857775LL, 1125899817364151LL,
    562949942236502LL, 281474975312555LL, 140737488180565LL, 70368744155819LL,
    35184372086101LL, 17592186044075LL, 8796093022165LL, 4398046511099LL,
    2199023255551LL, 1099511627776LL, 549755813888LL, 274877906944LL,
    137438953472LL, 68719476736LL, 34359738368LL, 17179869184LL,
    8589934592LL, 4294967296LL, 2147483648LL, 1073741824LL,
    536870912LL, 268435456LL, 134217728LL, 67108864LL,
    33554432LL, 16777216LL, 8388608LL, 4194304LL,
    2097152LL, 1048576LL, 524288LL, 262144LL,
    131072LL, 65536LL, 32768LL, 16384LL,
    8192LL, 4096LL, 2048LL, 1024LL,
    512LL, 256LL, 128LL, 64LL,
    32LL, 16LL, 8LL, 4LL,
    2LL, 1LL,
};
#define INV_GAIN 2800459870029452954LL

// Convert an unsigned fixed-point magnitude to binary64, ties to even.
static U pack(U sign, U n, int bits) {
    if (!n) return sign;
    int e = 1023 + 52 - bits;
    U sticky = 0, guard = 0;
    while (n >= 2*ONE) {
        sticky |= guard;
        guard = n & 1;
        n >>= 1;
        ++e;
    }
    while (n < ONE) { n <<= 1; --e; }
    if (guard && (sticky || (n & 1))) ++n;
    return sign | (((U)(e-1) << 52) + n);
}

// Multiply a 53-bit significand by the reciprocal. Extract the fractional
// turn below the binary point, even at the largest finite exponent.
static U phase(U mant, int exp) {
    unsigned product[39] = {0};
    for (int j=0; j<2; ++j) {
        U carry = 0;
        for (int i=0; i<36; ++i) {
            U t = (U)reciprocal[i]*(unsigned)mant + product[i+j] + carry;
            product[i+j] = t;
            carry = t >> 32;
        }
        product[36+j] = carry;
        mant >>= 32;
    }
    int bit = 1152 + 52 - exp - 64;
    int i = bit / 32, shift = bit % 32;
    U low = product[i] | ((U)product[i+1] << 32);
    if (!shift) return low;
    return (low >> shift) | ((U)product[i+2] << (64-shift));
}

U sin(U input) {
    U sign = input & SIGN, mag = input & ~SIGN;
    int e = (int)(mag >> 52) - 1023;
    if (e < -26) return input;  // Includes signed zero and subnormals.
    if (e == 1024) {
        if (mag != (2047ULL << 52)) return input | (ONE >> 1);
        errno = EDOM;
        return 0x7ff8000000000000ULL;
    }
    U angle = phase(ONE | (mag & (ONE-1)), e);
    sign ^= angle & SIGN;
    angle &= ~SIGN;
    if (angle > SIGN/2) angle = SIGN-angle;
    S x = INV_GAIN, y = 0, z = angle;
    for (int i=0; i<62; ++i) {
        S dx = y >> i, dy = x >> i;
        if (z >= 0) { x -= dx; y += dy; z -= turns[i]; }
        else { x += dx; y -= dy; z += turns[i]; }
    }
    return pack(sign, y < 0 ? 0 : y, 62);
}

U atan(U input) {
    U sign = input & SIGN, mag = input & ~SIGN;
    int e = (int)(mag >> 52) - 1023;
    if (e < -26) return input;
    if (mag > (2047ULL << 52)) return input | (ONE >> 1);
    if (e >= 56) return sign | 0x3ff921fb54442d18ULL;
    S x = 1LL << 61, y = (ONE | (mag & (ONE-1))) << 9, z = 0;
    if (e > 0) x >>= e;
    else y >>= -e;
    for (int i=0; i<62; ++i) {
        S dx = y >> i, dy = x >> i;
        if (y > 0) { x += dx; y -= dy; z += radians[i]; }
        else { x -= dx; y += dy; z -= radians[i]; }
    }
    return pack(sign, z, 61);
}
