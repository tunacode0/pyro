#include <string.h>
int main(void) {
    unsigned char src[20], dst[20];
    for (int i=0; i<20; ++i) src[i] = 17+i;
    for (int from=0; from<4; ++from)
    for (int to=0; to<4; ++to)
    for (int n=0; n<=13; ++n) {
        for (int i=0; i<20; ++i) dst[i] = 123;
        if (memset(dst+to, 0x1fe, n) != dst+to) return 1;
        for (int i=0; i<20; ++i)
            if (dst[i] != (i>=to && i<to+n ? 254 : 123)) return 2;
        if (memcpy(dst+to, src+from, n) != dst+to) return 3;
        for (int i=0; i<20; ++i)
            if (dst[i] != (i>=to && i<to+n ? src[from+i-to] : 123)) return 4;
    }
    return 42;
}
