/* SPDX-License-Identifier: GPL-3.0-only */
/* How fast File Transfer was over the private network (meshspeed.h). */
#include "meshspeed.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef __linux__
#include <linux/tcp.h>
#include <linux/version.h>
#include <netinet/in.h>
#include <sys/socket.h>

/* What TCP_INFO answers, up to the last number read here. The headers an image
 * is built with are its own kernel's: 4.9's (the TrimUI Brick's and Smart
 * Pro's) end before the busy time, which came with 4.10. The answer only
 * grows, so its places are written here and one source compiles on each */
typedef struct {
	uint8_t first[8];                 /* states and flags */
	uint32_t rto, ato, snd_mss, rcv_mss;
	uint32_t unacked, sacked, lost, retrans, fackets;
	uint32_t last[4];                 /* since data and acks went and came */
	uint32_t pmtu, rcv_ssthresh, rtt, rttvar, snd_ssthresh, snd_cwnd, advmss, reordering;
	uint32_t rcv_rtt, rcv_space, total_retrans;
	uint64_t pacing_rate, max_pacing_rate, bytes_acked, bytes_received;
	uint32_t segs_out, segs_in, notsent_bytes, min_rtt, data_segs_in, data_segs_out;
	uint64_t delivery_rate, busy_time;
} tcp_answer;

#define SAME(mine, its) _Static_assert(offsetof(tcp_answer, mine) == offsetof(struct tcp_info, its), #its)
SAME(snd_mss, tcpi_snd_mss);
SAME(rtt, tcpi_rtt);
SAME(total_retrans, tcpi_total_retrans);
SAME(bytes_acked, tcpi_bytes_acked);
SAME(bytes_received, tcpi_bytes_received);
SAME(segs_out, tcpi_segs_out);
SAME(min_rtt, tcpi_min_rtt);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 10, 0)
SAME(busy_time, tcpi_busy_time);
#endif
#endif

bool meshspeed_read(int fd, meshspeed *s)
{
	memset(s, 0, sizeof *s);
#ifdef __linux__
	{
		tcp_answer t;
		socklen_t n = sizeof t;

		/* An older kernel fills less of it: the rest stays 0 */
		memset(&t, 0, sizeof t);
		if (fd < 0 || getsockopt(fd, IPPROTO_TCP, TCP_INFO, &t, &n)) return false;
		s->out = t.bytes_acked;
		s->in = t.bytes_received;
		s->busy_ms = (unsigned)(t.busy_time / 1000);
		s->rtt_us = t.rtt;
		s->least_us = t.min_rtt == ~0u ? 0 : t.min_rtt;
		s->again = t.total_retrans;
		s->packets = t.segs_out;
		s->packet = t.snd_mss;
		return true;
	}
#else
	(void)fd;
	return false;
#endif
}

void meshspeed_line(const meshspeed *s, bool mesh, char *out, size_t n)
{
	char busy[24] = "", least[24] = "";

	out[0] = '\0';
	if (s->out < MESHSPEED_MIN && s->in < MESHSPEED_MIN) return;
	if (s->busy_ms) snprintf(busy, sizeof busy, " in %u.%u s", s->busy_ms / 1000, s->busy_ms % 1000 / 100);
	if (s->least_us) snprintf(least, sizeof least, " (least %u)", s->least_us / 1000);
	snprintf(out, n, "mesh: File Transfer by the %s: %llu KB out%s, %llu KB in, open %u.%u s, "
	         "round trip %u ms%s, %u of %u packets sent again, %u bytes each",
	         mesh ? "private network" : "local network", s->out / 1024, busy, s->in / 1024,
	         s->open_ms / 1000, s->open_ms % 1000 / 100, s->rtt_us / 1000, least,
	         s->again, s->packets, s->packet);
}
