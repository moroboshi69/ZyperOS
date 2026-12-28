/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zycast/castmsg.h: the messages of a Cast receiver's control channel,
 * as bytes. No sockets and no TLS here, so a host check can be the receiver,
 * and a hostile one (tools/zycast-check.c).
 *
 * The channel is a TLS connection to the receiver's port 8009. Each message
 * on it is a length in four bytes, most significant first, and then that
 * many bytes: one record of this shape (Protocol Buffers' wire format,
 * written and read here by hand, as it is seven fields):
 *
 *     1  protocol_version   a number, 0
 *     2  source_id          text: who sends ("sender-0", or a made name)
 *     3  destination_id     text: who it is for ("receiver-0", or a
 *                           running app's transport name)
 *     4  namespace          text: which conversation ("urn:x-cast:...")
 *     5  payload_type       a number: 0 text, 1 bytes
 *     6  payload_utf8       the text, JSON
 *     7  payload_binary     the bytes
 *
 * What is said in each conversation is JSON with a "type" (castctl.h). */
#ifndef ZYCAST_CASTMSG_H
#define ZYCAST_CASTMSG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A message's most, its four bytes of length not counted: the protocol's own */
#define CAST_MSG_MAX 65536

typedef struct {
	char           source[64], dest[64], ns[96];
	bool           binary;          /* payload_type 1 */
	const uint8_t *data;            /* the payload, in the bytes that were read: not ended by a 0 */
	size_t         len;
} cast_msg;

/* A text message with its length before it, ready to send: the bytes used,
 * or 0 when it does not fit in `room` or is more than CAST_MSG_MAX */
size_t cast_write(uint8_t *out, size_t room, const char *source, const char *dest, const char *ns, const char *json);

/* How much of `in` the first message takes, its four bytes too: 0 when it is
 * not all there yet, -1 for a length no message may have (the channel is
 * then closed: there is no finding the next message after that) */
long cast_whole(const uint8_t *in, size_t have);

/* One message's record (what follows the four bytes), read: false for bytes
 * that are not this record from end to end, or that lack a name, a
 * conversation or a payload, or whose names do not fit */
bool cast_read(const uint8_t *in, size_t n, cast_msg *m);

#endif
