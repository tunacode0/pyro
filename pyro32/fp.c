// Bit-pattern ABI. Pyro passes float like unsigned and double like a word pair.
typedef unsigned long long U64;

U64 fabs(U64 x) {
    return x & 0x7fffffffffffffffULL;
}

U64 __extendsfdf2(unsigned x) {
    U64 sign = (U64)(x & 0x80000000u) << 32;
    unsigned fraction = x & 0x7fffffu;
    int exponent = (x >> 23) & 255;
    if (exponent == 255) {
        if (fraction) fraction |= 0x400000u;
        exponent = 2047;
    } else {
        if (!exponent) {
            if (!fraction) return sign;
            exponent = 1;
            while (!(fraction & 0x800000u)) {
                fraction <<= 1;
                --exponent;
            }
            fraction &= 0x7fffffu;
        }
        exponent += 1023 - 127;
    }
    return sign | ((U64)exponent << 52) | ((U64)fraction << 29);
}

#define SIGN 0x80000000u
#define INF  0x7f800000u
#define NAN32 0x7fc00000u
#define ONE 0x800000u

// Keep a sticky low bit for round-to-nearest, ties-to-even.
static U64 jam(U64 n, unsigned bits) {
    if (!bits) return n;
    if (bits >= 64) return n != 0;
    return (n >> bits) | ((n << (64-bits)) != 0);
}

// Convert sign * magnitude * 2^power to binary32.
static unsigned pack(unsigned sign, U64 magnitude, int power) {
    if (!magnitude) return sign;
    while (magnitude >= (1ULL << 27)) {
        magnitude = jam(magnitude, 1);
        ++power;
    }
    while (magnitude < (1ULL << 26)) {
        magnitude <<= 1;
        --power;
    }
    int exp = power + 26 + 127;
    if (exp >= 255) return sign | INF;
    if (exp < 1) {
        magnitude = jam(magnitude, 1-exp);
        exp = 1;
    }
    unsigned m = (unsigned)magnitude;
    unsigned rounded = (m + 3 + ((m >> 3) & 1)) >> 3;
    return sign | (((unsigned)(exp-1) << 23) + rounded);
}

static unsigned unpack(unsigned x, int *power) {
    unsigned e = (x >> 23) & 255;
    unsigned m = x & (ONE-1);
    *power = (int)e - 150;
    if (e) return m | ONE;
    *power = -149;
    while (m && m < ONE) {
        m <<= 1;
        --*power;
    }
    return m;
}

unsigned __floatsisf(int x) {
    unsigned a = x;
    if (x < 0) a = -a;
    return pack((unsigned)x & SIGN, a, 0);
}

int __fixsfsi(unsigned x) {
    int p;
    unsigned m = unpack(x, &p);
    if (p < -23) return 0;
    if (p > 7) return x & SIGN ? (-2147483647-1) : 2147483647;
    if (p < 0) m >>= -p;
    else m <<= p;
    if (x & SIGN) m = -m;
    return (int)m;
}

unsigned __truncdfsf2(U64 x) {
    unsigned sign = (unsigned)(x >> 32) & SIGN;
    int exp = (x >> 52) & 2047;
    U64 m = x & ((1ULL << 52)-1);
    if (exp == 2047) return sign | (m ? NAN32 : INF);
    if (!exp) return sign;
    return pack(sign, m | (1ULL << 52), exp-1075);
}

int __ltdf2(U64 a, U64 b) {
    U64 x = fabs(a), y = fabs(b);
    if (x > 0x7ff0000000000000ULL || y > 0x7ff0000000000000ULL) return 1;
    if (a == b || !(x | y)) return 0;
    if ((a ^ b) >> 63) return a >> 63 ? -1 : 1;
    if (a >> 63) return x > y ? -1 : 1;
    return x < y ? -1 : 1;
}

unsigned __mulsf3(unsigned a, unsigned b) {
    unsigned sign = (a ^ b) & SIGN;
    unsigned x = a & ~SIGN, y = b & ~SIGN;
    if (x > INF || y > INF) return NAN32;
    if (x == INF || y == INF) return x && y ? sign | INF : NAN32;
    if (!x || !y) return sign;
    int p, q;
    unsigned m = unpack(x, &p), n = unpack(y, &q);
    return pack(sign, (U64)m*n, p+q);
}

unsigned __divsf3(unsigned a, unsigned b) {
    unsigned sign = (a ^ b) & SIGN;
    unsigned x = a & ~SIGN, y = b & ~SIGN;
    if (x > INF || y > INF || (x == y && (!x || x == INF))) return NAN32;
    if (!y || x == INF) return sign | INF;
    if (!x || y == INF) return sign;
    int p, q;
    U64 m = (U64)unpack(x, &p) << 32;
    unsigned n = unpack(y, &q);
    U64 quotient = m / n;
    if (quotient*n != m) quotient |= 1;
    return pack(sign, quotient, p-q-32);
}

unsigned __subsf3(unsigned a, unsigned b) {
    b ^= SIGN;
    if ((a & ~SIGN) < (b & ~SIGN)) {
        unsigned t = a; a = b; b = t;
    }
    unsigned x = a & ~SIGN, y = b & ~SIGN;
    unsigned opposite = (a ^ b) & SIGN;
    if (x > INF || (x == INF && y == INF && opposite)) return NAN32;
    if (x == y && opposite) return 0;
    if (x == INF || !y) return a;
    int p, q;
    U64 m = (U64)unpack(x, &p) << 3;
    U64 n = jam((U64)unpack(y, &q) << 3, p-q);
    if (opposite) m -= n;
    else m += n;
    return pack(a & SIGN, m, p-3);
}
