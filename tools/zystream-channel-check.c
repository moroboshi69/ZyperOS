/* SPDX-License-Identifier: GPL-3.0-only */
/* Share Screen's negotiated channel, two pairs and no network or DTLS.
 * Build separately from the sender with a host copy of usrsctp:
 *
 *   cc -std=gnu11 -DZS_SCTP $(pkg-config --cflags usrsctp) \
 *      tools/zystream-channel-check.c src/zystream/channel.c \
 *      $(pkg-config --libs usrsctp) -lpthread -o /tmp/zs-channel
 *   /tmp/zs-channel
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/zystream/channel.h"

#ifndef ZS_SCTP
#error This test needs the real channel and usrsctp.
#endif
#ifdef NDEBUG
#error The test needs assertions.
#endif

typedef struct {
	zs_channel *ch;
	int count, received;
	uint8_t peer;
	struct {
		size_t n;
		uint8_t packet[1200];
	} pending[128];
} endpoint;

static endpoint ends[4];

static bool packet(void *ctx, const uint8_t *data, size_t n)
{
	endpoint *e = ctx;

	assert(e->count < 128 && n <= sizeof e->pending[0].packet);
	memcpy(e->pending[e->count].packet, data, n);
	e->pending[e->count++].n = n;
	return true;
}

static bool acknowledgement(void *ctx, const uint8_t *data, size_t n)
{
	endpoint *e = ctx;

	assert(n == 1 && data[0] == e->peer);
	e->received++;
	return true;
}

static bool pump(void)
{
	static int64_t now = 1;

	for (int j = 0; j < 100; j++) {
		channel_tick(now);
		now += 10;
		for (int i = 0; i < 4; i++) {
			endpoint *a = &ends[i], *b = &ends[a->peer];

			for (int k = 0; k < a->count; k++)
				if (!channel_input(b->ch, a->pending[k].packet, a->pending[k].n)) return false;
			a->count = 0;
		}
	}
	return true;
}

int main(void)
{
	uint8_t bytes[ZS_CHUNK + 1] = {0};

	/* Over five minutes of simulated SCTP ticks. An unfinished session
	 * between rounds must not retain its address or receive a new ACK. */
	for (int round = 0; round < 160; round++) {
		int accepted = 0, rc;
		endpoint *first = &ends[0];

		first->count = 0;
		first->ch = channel_open(first, packet, acknowledgement, ZS_REPLY);
		assert(first->ch);
		channel_close(first->ch);
		memset(ends, 0, sizeof ends);
		for (int i = 0; i < 4; i++) {
			ends[i].peer = (uint8_t)(i ^ 1);
			ends[i].ch = channel_open(&ends[i], packet, acknowledgement, ZS_REPLY);
			assert(ends[i].ch && !channel_ready(ends[i].ch));
		}
		assert(pump());
		for (uint8_t i = 0; i < 4; i++) {
			assert(channel_ready(ends[i].ch));
			assert(channel_send(ends[i].ch, &i, 1) == 1);
		}
		assert(pump());
		for (int i = 0; i < 4; i++) assert(ends[i].received == 1);
		/* A slow recipient cannot grow the queue. The opposite direction
		 * accepts only acknowledgements, never a full picture message. */
		assert(channel_send(ends[0].ch, bytes, sizeof bytes) == -1);
		while ((rc = channel_send(ends[0].ch, bytes, ZS_CHUNK)) > 0)
			assert(++accepted <= 8);
		assert(rc == 0 && accepted);
		assert(!pump() && channel_failed(ends[1].ch));
		assert(!channel_failed(ends[2].ch) && !channel_failed(ends[3].ch));
		for (int i = 0; i < 4; i++) channel_close(ends[i].ch);
	}
	puts("zystream-channel-check: independent peers, backpressure, receive limits and reopen passed");
	return 0;
}
