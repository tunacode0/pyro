#include <stdarg.h>
#include <string.h>

static int sum(int a, int b, int c, int d, int e, int f, long long g) {
    return a+b+c+d+e+f+(int)(g >> 32);
}
static int (*fp)(int,int,int,int,int,int,long long) = sum;

static int variadic(int first, ...) {
    va_list ap;
    va_start(ap, first);
    int second = va_arg(ap, int);
    long long third = va_arg(ap, long long);
    va_end(ap);
    return first + second + (int)(third >> 32);
}

static signed char narrow(signed char value) { return value; }

int main(void) {
    if (fp(1,2,3,4,5,6,7LL << 32) != 28) return 1;
    if (variadic(1, 2, 3LL << 32) != 6) return 2;
    if (narrow(-11) != -11) return 3;
    char text[8];
    memset(text, 0, sizeof text);
    memcpy(text, "abc", 3);
    memmove(text+1, text, 3);
    if (text[2] != 'b') return 4;
    if (strlen(text) != 4) return 5;
    return 42;
}
