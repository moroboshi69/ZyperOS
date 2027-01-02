/* SPDX-License-Identifier: GPL-3.0-only */
/* The code of a network that one handheld makes for another (src/ownnet.h) */
#include "ownnet.h"

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

/* Two bytes at a time, and a pair of 60000 or more read again, so 0000 to
 * 9999 come equally often. (The security review: the first password was made
 * from the network's name. Four digits are my choice for typing them,
 * src/zypernet/launcher/link.h says what they cost.) */
bool ownnet_code(char *out, unsigned n)
{
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC), k;
	bool ok = false;

	if (fd < 0 || n < 5) {
		if (fd >= 0) close(fd);
		return false;
	}
	for (k = 0; k < 16 && !ok; k++) {
		uint8_t b[2];
		unsigned v;

		if (read(fd, b, sizeof b) != (ssize_t)sizeof b) break;
		v = (unsigned)b[0] << 8 | b[1];
		if (v >= 60000u) continue;
		snprintf(out, n, "%04u", v % 10000u);
		ok = true;
	}
	close(fd);
	return ok;
}
