/* SPDX-License-Identifier: GPL-3.0-only */
/* The library tools/crashcode-check.c crashes in: a page of code and more
 * before its end, so a byte can be wrong far from the one that stops. */
__attribute__((noinline, aligned(4096))) void crashcode_lib_fault(int *p)
{
	*(volatile int *)p = 1;
#if defined(__x86_64__) || defined(__aarch64__) || defined(__arm__)
	__asm__ volatile(".fill 1200, 4, 0x12345678");
#endif
}

/* Far from it, so no read of the one brings the other: where a call comes
 * from whose page is no longer in memory */
__attribute__((noinline, aligned(65536))) int crashcode_lib_far(int n)
{
	return n + 1;
}
