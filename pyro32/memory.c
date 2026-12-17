/* SPDX-License-Identifier: MIT */
#include <string.h>

#ifndef WORD_MEMCPY
void *memcpy(void *out, const void *in, size_t n) {
    unsigned char *d = out;
    const unsigned char *s = in;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
    return out;
}

#endif

void *memmove(void *out, const void *in, size_t n) {
    unsigned char *d = out;
    const unsigned char *s = in;
    if ((unsigned long)d < (unsigned long)s) return memcpy(out, in, n);
    while (n) {
        --n;
        d[n] = s[n];
    }
    return out;
}

#ifndef WORD_MEMSET
void *memset(void *out, int value, size_t n) {
    unsigned char *d = out;
    for (size_t i = 0; i < n; ++i) d[i] = value;
    return out;
}

#endif

size_t strlen(const char *s) {
    size_t i = 0;
    while (s[i]) ++i;
    return i;
}
