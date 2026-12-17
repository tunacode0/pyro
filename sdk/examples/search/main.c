#include <stdio.h>
#include <stdlib.h>

static int compare(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    return (x>y)-(x<y);
}

int main(void) {
    int inventory[] = {45,9,1,45,27,-3,0,9,-2147483647-1,2147483647,17};
    int expected[] = {-2147483647-1,-3,0,1,9,9,17,27,45,45,2147483647};
    qsort(inventory,0,sizeof(int),compare);
    qsort(inventory,1,sizeof(int),compare);
    if (inventory[0] != 45 || inventory[1] != 9) return 1;
    qsort(inventory,11,sizeof(int),compare);
    for (int i=0; i<11; ++i) {
        if (inventory[i] != expected[i]) return 2;
        const int *found = bsearch(expected+i,inventory,11,sizeof(int),compare);
        if (!found || *found != expected[i]) return 3;
    }
    int missing = 12;
    if (bsearch(&missing,inventory,11,sizeof(int),compare) ||
        bsearch(inventory,inventory,0,sizeof(int),compare)) return 4;
    puts("sorted 11 records and verified every search");
    return 0;
}
