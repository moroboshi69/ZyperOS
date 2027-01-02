/* SPDX-License-Identifier: GPL-3.0-only */
#include "radio.h"

#ifdef __linux__
#include <linux/sched/types.h>
#include <linux/sched.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

/* A short normal-class slice lets the dedicated DS browser broker
 * service short bursts under contention on EEVDF. Preserve the existing
 * policy, nice level and CPU affinity. No real-time policy or extended
 * wireless timeout. Older kernels can keep the system default. */
bool zn_radio_short_slice(void)
{
#if defined(__linux__) && defined(SYS_sched_getattr) && defined(SYS_sched_setattr)
	struct sched_attr attr = { .size = sizeof attr };
	if (syscall(SYS_sched_getattr, 0, &attr, sizeof attr, 0) ||
	    attr.sched_policy != SCHED_NORMAL || !attr.sched_runtime) return false;
	const unsigned slice_ns = 200000;
	if (attr.sched_runtime <= slice_ns) return true;
	attr.sched_runtime = slice_ns;
	return syscall(SYS_sched_setattr, 0, &attr, 0) == 0;
#else
	return false;
#endif
}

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
	case 6: /* the time of a console */
		return p[5] == 255 && !aid && !body;
	default:
		return false;
	}
}

const zn_radio_profile zn_ds_radio = {
	.seats = 2, .min = ZN_DS_HEADER, .max = ZN_DS_MAX, .valid = ds_packet
};
