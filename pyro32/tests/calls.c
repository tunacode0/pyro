static int fact(int n) {
    if (n <= 1) return 1;
    return n * fact(n - 1);
}
int main(void) {
    int sum = 0;
    for (int i = 1; i <= 6; ++i) sum += fact(i);
    return sum;
}
