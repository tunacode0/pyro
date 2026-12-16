#include <stdlib.h>
#include <string.h>
#include <pyro_platform.h>

// Blocks are address ordered. Split on allocation and merge adjacent free blocks.
typedef struct Block {
    unsigned size, used;
    struct Block *next, *prev;
} Block;
static Block *first;

void *malloc(size_t n) {
    if (!n || n > PYRO_HEAP_END-PYRO_HEAP_BASE-sizeof(Block)) return NULL;
    n = (n+15u) & ~15u;
    if (!first) {
        first = (Block *)PYRO_HEAP_BASE;
        first->size = PYRO_HEAP_END-PYRO_HEAP_BASE-sizeof(Block);
        first->used = 0;
        first->next = first->prev = NULL;
    }
    for (Block *b = first; b; b = b->next) {
        if (b->used || b->size < n) continue;
        if (b->size >= n+sizeof(Block)+16) {
            Block *tail = (Block *)((char *)(b+1)+n);
            tail->size = b->size-n-sizeof(Block);
            tail->used = 0;
            tail->prev = b;
            tail->next = b->next;
            if (tail->next) tail->next->prev = tail;
            b->next = tail;
            b->size = n;
        }
        b->used = 1;
        return b+1;
    }
    return NULL;
}

static void merge(Block *b) {
    Block *next = b->next;
    if (!next || next->used) return;
    b->size += next->size+sizeof(Block);
    b->next = next->next;
    if (b->next) b->next->prev = b;
}

void free(void *ptr) {
    if (!ptr) return;
    Block *b = (Block *)ptr-1;
    b->used = 0;
    merge(b);
    if (b->prev && !b->prev->used) merge(b->prev);
}

void *calloc(size_t n, size_t width) {
    if (!width || n > (size_t)-1 / width) return NULL;
    void *p = malloc(n*width);
    if (p) memset(p,0,n*width);
    return p;
}

void *realloc(void *ptr, size_t n) {
    if (!ptr) return malloc(n);
    if (!n) { free(ptr); return NULL; }
    Block *b = (Block *)ptr-1;
    if (n <= b->size) return ptr;
    void *next = malloc(n);
    if (next) {
        memcpy(next,ptr,b->size);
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
