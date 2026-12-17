static int f(int a, int b) {
    char buf[3];
    buf[0] = a;
    return (a || b) + buf[0];
}
static long long choose(int a) {
    short tail[3];
    tail[0] = a;
    return tail[0] ? 0x100000002LL : -3LL;
}
int main(void) {
    if (f(0,0) || f(0,1) != 1 || f(4,0) != 5) return 1;
    if (choose(1) != 0x100000002LL || choose(0) != -3LL) return 2;
    return 42;
}
