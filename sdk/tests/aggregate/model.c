#include "model.h"

Pair transform(int a,int b,int c,int d,int e, Pair value, Number unit, One delta) {
    value.a += a+b+c+d+e+delta.num;
    value.b += (unsigned)unit.bits & 255;
    return value;
}

Number bump(Number n) {
    ++n.bits;
    return n;
}
