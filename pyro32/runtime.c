/* SPDX-License-Identifier: MIT */
// Freestanding restoring division. All magnitude arithmetic wraps unsigned.
typedef unsigned long long U64;
typedef long long I64;
void __pyro_divzero(void);

U64 __pyro_div(U64 a, U64 b) {
    if (b == 0) __pyro_divzero();
    U64 r = 0;
    for (int i = 0; i < 64; ++i) {
        r = (r << 1) | (a >> 63);
        a <<= 1;
        if (r >= b) {
            r -= b;
            a |= 1;
        }
    }
    return a;
}

I64 __pyro_sdiv(I64 a, I64 b) {
    U64 x = a, y = b;
    if (a < 0) x = -x;
    if (b < 0) y = -y;
    U64 q = __pyro_div(x, y);
    if ((a ^ b) < 0) q = -q;
    return (I64)q;
}

U64 __pyro_rem(U64 a, U64 b) {
    return a - __pyro_div(a, b) * b;
}

I64 __pyro_srem(I64 a, I64 b) {
    return (I64)((U64)a - (U64)__pyro_sdiv(a, b) * (U64)b);
}
