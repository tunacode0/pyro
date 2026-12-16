#include "d_mode.h"

struct Outer { int pad; struct Inner { short x, y; } data; };
static struct Outer table[2];

static int classify(int a, int b) {
    int v = a && b ? 1 : 2;
    switch (a) {
    case -1: return v;
    case 0: v += 5;
    case 3: return v + 7;
    default: return b ? 99 : 10;
    }
}

int main(void) {
    if (classify(-1, 0) != 2) return 1;
    if (classify(-1, 1) != 1) return 2;
    if (classify(0, 0) != 14) return 3;
    if (classify(3, 0) != 9) return 4;
    if (classify(7, 1) != 99) return 5;
    unsigned char n = 243;
    table[1].data.y = n;
    if (table[1].data.y != 243) return 6;
    if (!D_ValidGameMode(doom, shareware)) return 7;
    if (D_ValidGameMode(doom2, shareware)) return 8;
    if (D_GameMissionString(doom2)[4] != '2') return 9;
    return 42;
}
