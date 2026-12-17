/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <pyro_platform.h>

// Blocks are address ordered. Split on allocation and merge adjacent free blocks.
typedef struct Block {
    unsigned size, requested;
    struct Block *next, *prev;
} Block;
static Block *first;

void *malloc(size_t n) {
    if (!n) return NULL;
    if (n > PYRO_HEAP_END-PYRO_HEAP_BASE-sizeof(Block)) { errno = ENOMEM; return NULL; }
    unsigned requested = n;
    n = (n+15u) & ~15u;
    if (!first) {
        first = (Block *)PYRO_HEAP_BASE;
        first->size = PYRO_HEAP_END-PYRO_HEAP_BASE-sizeof(Block);
        first->requested = 0;
        first->next = first->prev = NULL;
    }
    for (Block *b = first; b; b = b->next) {
        if (b->requested || b->size < n) continue;
        if (b->size >= n+sizeof(Block)+16) {
            Block *tail = (Block *)((char *)(b+1)+n);
            tail->size = b->size-n-sizeof(Block);
            tail->requested = 0;
            tail->prev = b;
            tail->next = b->next;
            if (tail->next) tail->next->prev = tail;
            b->next = tail;
            b->size = n;
        }
        b->requested = requested;
        return b+1;
    }
    errno = ENOMEM;
    return NULL;
}

static void merge(Block *b) {
    Block *next = b->next;
    if (!next || next->requested) return;
    b->size += next->size+sizeof(Block);
    b->next = next->next;
    if (b->next) b->next->prev = b;
}

void free(void *ptr) {
    if (!ptr) return;
    Block *b = (Block *)ptr-1;
    b->requested = 0;
    merge(b);
    if (b->prev && !b->prev->requested) merge(b->prev);
}

void *calloc(size_t n, size_t width) {
    if (!width) return NULL;
    if (n > (size_t)-1 / width) { errno = ENOMEM; return NULL; }
    void *p = malloc(n*width);
    if (p) memset(p,0,n*width);
    return p;
}

void *realloc(void *ptr, size_t n) {
    if (!ptr) return malloc(n);
    if (!n) { free(ptr); return NULL; }
    Block *b = (Block *)ptr-1;
    if (n <= b->size) { b->requested = n; return ptr; }
    void *next = malloc(n);
    if (next) {
        memcpy(next,ptr,b->requested);
        free(ptr);
    }
    return next;
}

char *strdup(const char *s) {
    size_t n = strlen(s)+1;
    char *out = malloc(n);
    if (out) memcpy(out,s,n);
    return out;
}
