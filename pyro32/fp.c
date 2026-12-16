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
