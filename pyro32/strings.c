/* SPDX-License-Identifier: MIT */
// Freestanding ASCII routines used by the engine.
#include <string.h>
#include <ctype.h>
#include <stdlib.h>

int toupper(int c) {
    if (c >= 'a' && c <= 'z') return c - 'a' + 'A';
    return c;
}

int isspace(int c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

int atoi(const char *s) {
    while (isspace((unsigned char)*s)) ++s;
    int negative = *s == '-';
    if (negative || *s == '+') ++s;
    // Accumulate negative values so INT_MIN is representable.
    int n = 0;
    while (*s >= '0' && *s <= '9') n = n * 10 - (*s++ - '0');
    return negative ? n : -n;
}

static int compare(const char *a, const char *b, size_t n, int fold) {
    for (size_t i = 0; i < n; ++i) {
        int x = (unsigned char)a[i], y = (unsigned char)b[i];
        if (fold) {
            if (x >= 'A' && x <= 'Z') x += 'a' - 'A';
            if (y >= 'A' && y <= 'Z') y += 'a' - 'A';
        }
        if (x != y || !x) return x - y;
    }
    return 0;
}

int strcmp(const char *a, const char *b) { return compare(a,b,(size_t)-1,0); }
int strncmp(const char *a, const char *b, size_t n) { return compare(a,b,n,0); }
int strcasecmp(const char *a, const char *b) { return compare(a,b,(size_t)-1,1); }
int strncasecmp(const char *a, const char *b, size_t n) { return compare(a,b,n,1); }

char *strchr(const char *s, int c) {
    do {
        if (*s == (char)c) return (char *)s;
    } while (*s++);
    return NULL;
}

char *strrchr(const char *s, int c) {
    char *last = NULL;
    do {
        if (*s == (char)c) last = (char *)s;
    } while (*s++);
    return last;
}

char *strncpy(char *dest, const char *src, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        dest[i] = *src;
        if (*src) ++src;
    }
    return dest;
}

char *strstr(const char *s, const char *part) {
    if (!*part) return (char *)s;
    for (; *s; ++s) {
        size_t i = 0;
        while (part[i] && s[i] == part[i]) ++i;
        if (!part[i]) return (char *)s;
    }
    return NULL;
}

int tolower(int c) {
    return c >= 'A' && c <= 'Z' ? c + ('a'-'A') : c;
}

int isprint(int c) { return c >= 32 && c <= 126; }

int memcmp(const void *s, const void *t, size_t n) {
    const unsigned char *a = s, *b = t;
    for (size_t i=0; i<n; ++i)
        if (a[i] != b[i]) return a[i] - b[i];
    return 0;
}
