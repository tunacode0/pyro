#pragma once
void __pyro_assert_fail(void);
#define assert(x) ((x) ? (void)0 : __pyro_assert_fail())
