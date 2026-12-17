// Console and title: printf goes to the TX register through the guest runtime.
#include <stdio.h>
#include <pyro_platform.h>

int main(void) {
    const char *title = "hello"; // cc.py cannot pass (unsigned)"literal" directly
    pyro_write(PYRO_TITLE, (unsigned)title);
    printf("Hello from Pyro-32: %d + %d = %d\n", 40, 2, 40 + 2);
    return 0;
}
