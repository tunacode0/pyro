static int first(unsigned p) { return *(const char *)p; }
int main(void) {
    if (first((unsigned)"abc") != 'a') return 1;
    return first((unsigned)("x*" + 1));
}
