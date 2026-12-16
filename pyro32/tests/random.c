#include "m_random.h"
int main(void) {
    M_ClearRandom();
    if (P_Random() != 8) return 1;
    if (M_Random() != 8) return 2;
    if (M_Random() != 109) return 3;
    for (int i=0; i<254; ++i) P_Random();
    return P_Random();
}
