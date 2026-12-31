/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zycast/castfind.h: which Cast receivers are on the network. They say
 * so by multicast DNS (RFC 6762, 6763) under "_googlecast._tcp.local": one
 * question to the group, and each receiver answers with its name as people
 * know it ("fn" in its TXT record: "Living Room TV"), its model ("md"), an
 * id, what it can do ("ca", a number of bits: 1 shows pictures, 4 plays
 * sound), and where its control channel is (SRV and A).
 *
 * Packets as bytes, no sockets: a host check is the network. The caller
 * sends the question to 224.0.0.251:5353 and gives each answer here; it
 * takes an answer only from the handheld's own subnet (mdns_accept's rule),
 * and connects only to an address in it. */
#ifndef ZYCAST_CASTFIND_H
#define ZYCAST_CASTFIND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CAST_CAN_VIDEO 1u
#define CAST_CAN_SOUND 4u

typedef struct {
	char     name[64];       /* as people know it; shown on the handheld's screen */
	char     model[48];
	char     id[40];
	uint8_t  addr[4];
	uint16_t port;
	unsigned can;
} cast_tv;

/* The question, ready to send: its bytes, or 0 when it does not fit */
size_t castfind_ask(uint8_t *out, size_t room);

/* One receiver from an answer: false for a packet that is not an answer
 * about a Cast receiver with all of a name, a port and an IPv4 address. A
 * name is text for the screen: bytes that are not printable UTF-8 text are
 * not taken into it. */
bool castfind_read(const uint8_t *p, size_t n, cast_tv *tv);

#endif
