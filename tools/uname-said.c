/* SPDX-License-Identifier: GPL-3.0-only */
/* uname() for check-zyrun and check-zyapp, whose computer's kernel states no
 * level for apps: zyrun and zyapp built a second time with -Duname=uname_said
 * and this file read the version text from the environment, and everything
 * else of the kernel as it is. Never in an image: mk/cross.mk builds neither
 * with it. */
#include <stdio.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <unistd.h>

int uname_said(struct utsname *u)
{
	const char *said = getenv("ZYPEROS_CHECK_UNAME");

	if (syscall(SYS_uname, u) != 0) return -1;
	if (said) snprintf(u->version, sizeof u->version, "%s", said);
	return 0;
}
