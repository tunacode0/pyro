#include <math.h>
static float value = -2.5f;
static double magnitude(float x) { return fabs(x); }
int main(void) {
    union { double d; unsigned long long bits; } result;
    result.d = magnitude(value);
    if (result.bits != 0x4004000000000000ULL) return 1;
    union { float f; unsigned bits; } subnormal;
    subnormal.bits = 1;
    result.d = magnitude(subnormal.f);
    if (result.bits != 0x36a0000000000000ULL) return 2;
    return 42;
}
