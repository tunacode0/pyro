/* SPDX-License-Identifier: MIT */
#undef assert
#ifdef NDEBUG
#define assert(x) ((void)0)
#else
void __pyro_assert_fail(void);
#define assert(x) ((x) ? (void)0 : __pyro_assert_fail())
#endif
