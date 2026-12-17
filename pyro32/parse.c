/* SPDX-License-Identifier: MIT */
#include <ctype.h>
#include <stdio.h>

static int digit(int c) {
    if (c >= '0' && c <= '9') return c-'0';
    if (c >= 'a' && c <= 'f') return c-'a'+10;
    if (c >= 'A' && c <= 'F') return c-'A'+10;
    return 16;
}

// Doom's configuration and command line parsers use single integer conversions.
int sscanf(const char *s, const char *fmt, ...) {
    int matched = 0;
    va_list ap;
    va_start(ap, fmt);
    while (*fmt) {
        if (isspace(*fmt)) {
            ++fmt;
            while (isspace(*s)) ++s;
            continue;
        }
        if (*fmt != '%') {
            if (*s != *fmt) break;
            ++s; ++fmt;
            continue;
        }
        ++fmt;
        while (isspace(*s)) ++s;
        int neg = *s == '-';
        if (neg || *s == '+') ++s;
        unsigned base = 10;
        if (*fmt == 'x' || *fmt == 'X') base = 16;
        else if (*fmt == 'o') base = 8;
        else if (*fmt == 'i' && *s == '0') {
            base = 8;
            if (s[1] == 'x' || s[1] == 'X') base = 16;
        } else if (*fmt != 'd' && *fmt != 'i' && *fmt != 'u') break;
        ++fmt;
        if (base == 16 && *s == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
        if ((unsigned)digit(*s) >= base) break;
        unsigned value = 0;
        while ((unsigned)digit(*s) < base) value = value*base+digit(*s++);
        if (neg) value = -value;
        *va_arg(ap, unsigned *) = value;
        ++matched;
    }
    va_end(ap);
    return matched;
}

// Decimal configuration values. Keep a normalized 60-bit significand while
// scaling by powers of ten, then return raw binary64 in R2:R1.
typedef unsigned long long U64;
U64 atof(const char *s) {
    while (isspace(*s)) ++s;
    U64 sign = 0, n = 0;
    if (*s == '-') sign = 1ULL << 63;
    if (*s == '-' || *s == '+') ++s;
    int point = 0, scale = 0;
    while (*s) {
        if (*s == '.' && !point) { point = 1; ++s; continue; }
        if (*s < '0' || *s > '9') break;
        if (n < (1ULL<<56)) n = n*10 + (*s-'0');
        else ++scale;
        scale -= point;
        ++s;
    }
    if (!n) return sign;
    if (*s == 'e' || *s == 'E') {
        ++s;
        int neg = *s == '-';
        if (neg || *s == '+') ++s;
        int e = 0;
        while (*s >= '0' && *s <= '9' && e < 10000) e = e*10 + (*s++-'0');
        scale += neg ? -e : e;
    }
    int exp = 1023+59;
    for (;;) {
        while (n < (1ULL<<59)) { n <<= 1; --exp; }
        while (n >= (1ULL<<60)) { n >>= 1; ++exp; }
        if (!scale) break;
        if (scale > 0) { n *= 10; --scale; }
        else { n /= 10; ++scale; }
        if (exp > 2052) break;
        if (exp < -55) return sign;
    }
    if (exp >= 2047) return sign | 0x7ff0000000000000ULL;
    if (exp < 1) {
        if (exp < -52) return sign;
        n >>= 1-exp;
        exp = 1;
    }
    return sign | (((U64)(exp-1)<<52) + ((n+63+((n>>7)&1))>>7));
}
