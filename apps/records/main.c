#include <stdio.h>
void sort(int *, int);

// Return the first match, including when a key occurs multiple times.
static int find(const int *v, int n, int key) {
    int lo = 0, hi = n;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (v[mid] < key) lo = mid + 1;
        else hi = mid;
    }
    return lo < n && v[lo] == key ? lo : -1;
}

int main(void) {
    int v[256];
    for (int i = 0; i < 256; ++i) v[i] = (73*i) % 128 - 64;
    sort(v, 256);
    for (int i = 0; i < 256; ++i)
        if (v[i] != i/2 - 64 || find(v, 256, v[i]) != (i & ~1)) return 1;
    if (find(v, 0, 0) != -1 || find(v, 256, 64) != -1 || find(v, 256, -65) != -1) return 2;
    printf("256 sorted keys, first 17 at %d\n", find(v, 256, 17));
    return 0;
}
