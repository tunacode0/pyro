#include "m_fixed.h"
#include <limits.h>

int main(void) {
    if (FixedMul(98304, 147456) != 221184) return 1;
    if (FixedMul(-98304, 147456) != -221184) return 2;
    if (FixedMul(-1, 1) != -1) return 3;
    if (FixedMul(INT_MIN, FRACUNIT) != INT_MIN) return 4;
    if (FixedMul(-FRACUNIT, -FRACUNIT) != FRACUNIT) return 5;
    if (FixedDiv(1, 3) != 21845) return 6;
    if (FixedDiv(-1, 3) != -21845) return 7;
    if (FixedDiv(1, -3) != -21845) return 8;
    if (FixedDiv(-98304, -FRACUNIT) != 98304) return 9;
    if (FixedDiv(16383, 1) != 1073676288) return 10;
    if (FixedDiv(16384, 1) != INT_MAX) return 11;
    if (FixedDiv(-16384, 1) != INT_MIN) return 12;
    if (FixedDiv(0, 0) != INT_MAX) return 13;
    if (FixedDiv(-1, 0) != INT_MIN) return 14;
    if (FixedDiv(1, 0) != INT_MAX) return 15;
    return 0;
}
