#include <stdio.h>
#include <stdlib.h>

int main(void) {
    unsigned *v = calloc(4, sizeof *v);
    unsigned *prefix = malloc(512 * sizeof *prefix);
    if (!v || !prefix) return 1;
    for (int j = 0; j < 4; ++j) if (v[j]) return 2;
    int capacity = 4;
    unsigned sum = 0;
    for (int i = 0; i < 512; ++i) {
        if (i == capacity) {
            capacity *= 2;
            unsigned *next = realloc(v, capacity * sizeof *v);
            if (!next) return 3;
            v = next;
        }
        v[i] = i*i;
        sum += v[i];
        prefix[i] = sum;
    }
    for (int j = 511; j >= 0; --j) {
        if (prefix[j] != sum) return 4;
        sum -= v[j];
    }
    printf("sum of 512 squares %u\n", prefix[511]);
    free(prefix);
    free(v);
    return sum != 0;
}
