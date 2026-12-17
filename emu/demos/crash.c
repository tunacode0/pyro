// Debugging: a null-pointer load three calls deep. Run with --debug to get
// the check failure, the faulting instruction and the call stack.
static int depth(int n, int *p) {
    if (n == 0) return *p;
    return depth(n - 1, p) + 1;
}

int main(void) {
    return depth(3, 0);
}
