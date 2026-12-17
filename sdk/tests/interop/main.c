/* C half of the C <-> assembly ABI test; expected output is in the test. */
#include <stdio.h>

int asm_add3(int, int, int);
int asm_sum(const int *, int);
int asm_apply(int (*)(int), int);
long long asm_mul64(int, int);
long long asm_add64(long long, long long);
int asm_sum7(int, int, int, int, int, int, int);
void asm_hello(void);
void asm_clobber(void);
int asm_get_c(int);
extern int asm_counter;
extern int asm_table[4];

typedef struct { int x, y; } Pair;
Pair asm_swap(Pair p);
Pair c_adjust(Pair p) { p.y += 9; return p; }

int c_value = 42;
int c_square(int x) { return x * x; }
static int triple(int x) { return 3 * x; }

int main(void)
{
    int values[5] = {1, 2, 3, 4, 5};
    printf("add3 %d\n", asm_add3(10, 20, 30));
    printf("sum %d\n", asm_sum(values, 5));
    printf("apply %d\n", asm_apply(triple, 7));
    long long m = asm_mul64(-123456789, 987654321);
    printf("mul64 %08x%08x\n", (unsigned)(m >> 32), (unsigned)m);
    long long s = asm_add64(0x00000001ffffffffLL, 0x0000000200000001LL);
    printf("add64 %08x%08x\n", (unsigned)(s >> 32), (unsigned)s);
    printf("sum7 %d\n", asm_sum7(1, 2, 3, 4, 5, 6, 7));
    asm_counter += 1;
    asm_hello();
    printf("table %d %d\n", asm_table[2], ((int (*)(int, int, int))asm_table[3])(1, 2, 3));
    printf("get_c %d\n", asm_get_c(1));
    /* Values live across calls must survive a callee that trashes r1-r5. */
    int a = 11, b = 22, c = 33, d = 44, e = 55, total = 0;
    for (int i = 0; i < 3; i++) {
        asm_clobber();
        total += a + b * i + c - d + e;
        a++, b--, c += 2;
    }
    printf("live %d\n", total);
    Pair p = {3,5};
    Pair swapped = asm_swap(p);
    printf("aggregate %d %d %d %d\n", swapped.x, swapped.y, p.x, p.y);
    return asm_counter;
}
