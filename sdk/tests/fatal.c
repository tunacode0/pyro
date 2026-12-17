#include <assert.h>
#include <stdlib.h>
#ifdef HOST
#include <signal.h>
static void caught(int sig) { _Exit(sig == SIGABRT ? 134 : 1); }
#endif
int main(void) {
#ifdef HOST
    signal(SIGABRT, caught);
#endif
#ifdef TEST_ASSERT
    assert(0);
#else
    abort();
#endif
    return 7;
}
