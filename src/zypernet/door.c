/* SPDX-License-Identifier: GPL-3.0-only */
#include "door.h"

#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static struct {
	char key[DOOR_KEY + 1], pin[DOOR_PIN + 1];
	int  wrong;
	door_state state;
} door;

static bool new_pin(void)
{
	uint32_t n;

	/* Every PIN as likely as every other one: the last, short run of
	 * numbers is drawn again */
	do {
		if (RAND_bytes((unsigned char *)&n, sizeof n) != 1) return false;
	} while (n >= UINT32_MAX / 10000u * 10000u);
	snprintf(door.pin, sizeof door.pin, "%04u", (unsigned)(n % 10000u));
	door.wrong = 0;
	return true;
}

static bool new_key(char out[DOOR_KEY + 1])
{
	static const char digits[] = "0123456789abcdef";
	unsigned char random[DOOR_KEY / 2];

	if (RAND_bytes(random, sizeof random) != 1) return false;
	for (size_t i = 0; i < sizeof random; i++) {
		out[i * 2] = digits[random[i] >> 4];
		out[i * 2 + 1] = digits[random[i] & 15];
	}
	out[DOOR_KEY] = 0;
	OPENSSL_cleanse(random, sizeof random);
	return true;
}

bool door_new(void)
{
	door_shut();
	if (!new_key(door.key) || !new_pin()) return false;
	door.state = DOOR_ASKS;
	return true;
}

bool door_again(const char *line)
{
	const size_t count = DOOR_KEY + 1 + DOOR_PIN + 1;

	door_shut();
	if (strlen(line) != count + 1 || strspn(line, "0123456789abcdef") != DOOR_KEY || line[DOOR_KEY] != ' ' ||
	    strspn(line + DOOR_KEY + 1, "0123456789") != DOOR_PIN || line[count - 1] != ' ' ||
	    line[count] < '0' || line[count] > '0' + DOOR_MAX) return false;
	memcpy(door.key, line, DOOR_KEY);
	memcpy(door.pin, line + DOOR_KEY + 1, DOOR_PIN);
	door.wrong = line[count] - '0';
	if (door.wrong == DOOR_MAX && !new_pin()) {
		door_shut();
		return false;
	}
	door.state = DOOR_ASKS;
	return true;
}

void door_shut(void)
{
	OPENSSL_cleanse(&door, sizeof door);
}

void door_open(void)
{
	door_shut();
	door.state = DOOR_OPEN;
}

door_state door_now(void) { return door.state; }
int door_wrong(void) { return door.wrong; }

door_says door_knock(const char *said, size_t n, int *left)
{
	*left = DOOR_MAX - door.wrong;
	if (door.state != DOOR_ASKS) return DOOR_WRONG;
	if (n == DOOR_KEY) return CRYPTO_memcmp(said, door.key, DOOR_KEY) ? DOOR_WRONG : DOOR_IN;
	if (n != DOOR_PIN) return DOOR_WRONG;
	if (door.wrong >= DOOR_MAX) return DOOR_CLOSED;
	if (!CRYPTO_memcmp(said, door.pin, DOOR_PIN)) return DOOR_IN;
	*left = DOOR_MAX - ++door.wrong;
	return *left ? DOOR_WRONG : DOOR_CLOSED;
}

bool door_key(char out[DOOR_KEY + 1])
{
	if (door.state != DOOR_ASKS) return new_key(out);
	memcpy(out, door.key, sizeof door.key);
	return true;
}

void door_line(char out[DOOR_LINE])
{
	snprintf(out, DOOR_LINE, "%s %s %c", door.key, door.pin, '0' + door.wrong);
}
