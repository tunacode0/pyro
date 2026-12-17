/* SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <stdlib.h>

void abort(void) {
    fwrite("Aborted\n", 1, 8, stderr);
    exit(134);
}

void __pyro_assert_fail(void) {
    fwrite("Assertion failed\n", 1, 17, stderr);
    abort();
}
