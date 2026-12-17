// Timer: TICKS is virtual time by default (cycles / clock + slept ms), so the
// numbers printed here are the same on every run with the same --clock-mhz.
#include <stdio.h>
#include <pyro_platform.h>

int main(void) {
    unsigned t0 = pyro_read(PYRO_TICKS);
    pyro_write(PYRO_SLEEP, 250);
    unsigned t1 = pyro_read(PYRO_TICKS);
    int sum = 0; // -O0 keeps the loop; cc.py has no volatile stores
    for (int i = 0; i < 100000; ++i) sum += i;
    unsigned t2 = pyro_read(PYRO_TICKS);
    printf("start %u ms, after sleep(250) %u ms, after a 100000-step loop %u ms (sum %d)\n",
           t0, t1, t2, sum);
    return t1 - t0 >= 250 && t2 >= t1 ? 0 : 1;
}
