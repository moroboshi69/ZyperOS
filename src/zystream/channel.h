/* SPDX-License-Identifier: GPL-3.0-only */
/* Share Screen's optional, negotiated WebRTC data channel on stream 0.
 * A single zystream event loop owns all channels. The peer and its DTLS
 * certificate must be accepted before opening one. No network sockets here. */
#ifndef ZYSTREAM_CHANNEL_H
#define ZYSTREAM_CHANNEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ZS_CHUNK 16384u    /* RFC 8831 section 6.6: no interleaving required */
#define ZS_REPLY 64u       /* only acknowledgements come from a viewer */

typedef struct zs_channel zs_channel;
typedef bool (*channel_cb)(void *, const uint8_t *, size_t);

/* output hands one SCTP datagram to DTLS. receive takes one complete binary
 * message of `longest` bytes at most. Neither callback may call into this
 * module. A false return closes the path. Drop that viewer outside the
 * callback. */
zs_channel *channel_open(void *ctx, channel_cb output, channel_cb receive, size_t longest);
void channel_close(zs_channel *ch);
void channel_tick(int64_t now_ms);  /* once per poll, for all channels */
bool channel_input(zs_channel *ch, const uint8_t *packet, size_t n);
bool channel_ready(const zs_channel *ch);
bool channel_failed(const zs_channel *ch);
/* 1 queued, 0 no space yet, -1 failed. No partial messages. */
int channel_send(zs_channel *ch, const uint8_t *message, size_t n);
/* Something sent is not acknowledged yet */
bool channel_unsent(const zs_channel *ch);

#endif
