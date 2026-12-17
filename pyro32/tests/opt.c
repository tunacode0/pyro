// Cross a call, an aliasing write, a back edge, a volatile access and a join.
static volatile int ticks;
static int bump(int *p) {
    ++ticks;
    return ++*p;
}
static unsigned sum(int n, int (*update)(int *)) {
    int local = 3, changing = 0;
    unsigned long long pair = 0;
    for (int i = 0; i < n; ++i) {
        int old = local;
        changing += (i & 1) ? update(&local) : old;
        pair += (unsigned long long)(old + local) << 33;
    }
    return changing + (pair >> 33) + local + ticks;
}
int main(void) {
    // changing = 3+4+4+5, high sum = 6+7+8+9
    return sum(4, bump) == 53 && ticks == 2 ? 42 : 1;
}
