/* SPDX-License-Identifier: GPL-3.0-only */
/* The code of a network that one handheld makes for another (src/ownnet.h) */
#include "ownnet.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* Two bytes at a time, and a pair of 60000 or more read again, so 0000 to
 * 9999 come equally often. (The security review: the first password was made
 * from the network's name.) */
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

bool ownnet_code_typed(const char *typed, char *out, unsigned n)
{
	char c[OWNNET_CODE_LEN + 1];
	int k = 0;

	if (n) out[0] = '\0';
	for (; typed && *typed; typed++) {
		unsigned char ch = (unsigned char)*typed;

		if (ch == ' ' || ch == '-') continue;
		if (!isdigit(ch) || k == OWNNET_CODE_LEN) return false;
		c[k++] = (char)ch;
	}
	if (k != OWNNET_CODE_LEN || n < OWNNET_CODE_LEN + 1) return false;
	c[OWNNET_CODE_LEN] = '\0';
	snprintf(out, n, "%s", c);
	return true;
}

void ownnet_pass(const char *code, char *out, unsigned n)
{
	snprintf(out, n, "zyperlink%s", code ? code : "");
}

bool ownnet_same(const char *a, const char *b)
{
	unsigned char oa[4], ob[4];

	return a && b && inet_pton(AF_INET, a, oa) == 1 && inet_pton(AF_INET, b, ob) == 1 && !memcmp(oa, ob, 3);
}
