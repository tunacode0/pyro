#include "model.h"
#include <stdio.h>

int main(void) {
    Pair value = {7, 13};
    Number unit;
    unit.bits = 0x1122334455667788ULL;
    Pair (*call)(int,int,int,int,int,Pair,Number,One) = transform;
    One delta = {11};
    Pair out = call(1,2,3,4,5,value,unit,delta);
    Number next = bump(unit);
    printf("%d %d %d %d %08x %08x\n", out.a,out.b,value.a,value.b,
           (unsigned)(next.bits>>32),(unsigned)next.bits);
    return out.a != 33 || out.b != 149 || value.a != 7 || value.b != 13 ||
           unit.bits != 0x1122334455667788ULL || next.bits != 0x1122334455667789ULL;
}
