/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <stdlib.h>

typedef int (*Compare)(const void *, const void *);

static void sift(unsigned char *base, size_t count, size_t width, size_t root, Compare cmp) {
    while (root < count/2) {
        size_t child = 2*root+1;
        if (child+1 < count && cmp(base+child*width, base+(child+1)*width) < 0)
            ++child;
        unsigned char *a = base+root*width, *b = base+child*width;
        if (cmp(a,b) >= 0) break;
        for (size_t i=0; i<width; ++i) {
            unsigned char temp = a[i];
            a[i] = b[i];
            b[i] = temp;
        }
        root = child;
    }
}

void qsort(void *data, size_t count, size_t width, Compare cmp) {
    if (!width || count < 2) return;
    if (count > (size_t)-1/width) { errno = EOVERFLOW; return; }
    unsigned char *base = data;
    for (size_t i=count/2; i; --i) sift(base,count,width,i-1,cmp);
    for (size_t end=count-1; end; --end) {
        unsigned char *last = base+end*width;
        for (size_t i=0; i<width; ++i) {
            unsigned char temp = base[i];
            base[i] = last[i];
            last[i] = temp;
        }
        sift(base,end,width,0,cmp);
    }
}

void *bsearch(const void *key, const void *data, size_t count, size_t width, Compare cmp) {
    if (!width || !count) return NULL;
    if (count > (size_t)-1/width) { errno = EOVERFLOW; return NULL; }
    const unsigned char *base = data;
    size_t lo=0, hi=count;
    while (lo < hi) {
        size_t mid = lo+(hi-lo)/2;
        const void *record = base+mid*width;
        int status = cmp(key,record);
        if (status == 0) return (void *)record;
        if (status > 0) lo=mid+1;
        else hi=mid;
    }
    return NULL;
}
