/* SPDX-License-Identifier: GPL-3.0-only */
#include "radio.h"

/* The DS adapter owns the emulated timestamps (bytes 8..15, big-endian
 * microseconds) and the radio payload. Neither is rewritten or clocked by
 * the network. A reply is addressed to the other player. Broadcast
 * traffic stays inside this one two-player room. */
static bool ds_packet(const uint8_t *p, size_t n, unsigned from, unsigned to)
{
	if (!p || n < ZN_DS_HEADER || n > ZN_DS_MAX || from > 1 || to > 1 || from == to ||
	    p[0] != 'D' || p[1] != 'S' || p[2] != ZN_DS_VERSION || p[4] != from) return false;
	/* A command, its reply (even an empty slot), and its ACK carry
	 * one nonzero ID. Only the emulators assign and consume IDs. */
	const bool transaction = p[3] >= 1 && p[3] <= 3;
	if (transaction != (p[6] != 0)) return false;
	const unsigned aid = p[7];
	const size_t body = n - ZN_DS_HEADER;
	switch (p[3]) {
	case 0: /* ordinary data */
	case 1: /* command */
	case 3: /* acknowledgement */
		return p[5] == 255 && !aid && body > 0;
	case 2: /* reply, or an empty slot */
		return p[5] == to && body <= 1024 && (body ? aid >= 1 && aid <= 15 : aid == 0);
	case 4: /* radio on */
	case 5: /* radio off */
		return p[5] == 255 && !aid && !body;
	default:
		return false;
	}
}

const zn_radio_profile zn_ds_radio = {
	.seats = 2, .min = ZN_DS_HEADER, .max = ZN_DS_MAX, .valid = ds_packet
};
