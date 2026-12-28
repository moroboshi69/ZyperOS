/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zycast/castlink.h: the control channel to one Cast receiver as a
 * socket: TLS by OpenSSL to its address and port, and castmsg.h's messages
 * on it. Nothing here waits: the caller polls castlink_fd for
 * castlink_wants and then calls castlink_turn.
 *
 * A receiver's certificate is of its own making, one a device, signed by
 * nobody a sender could know: no sender can check it against a name. What a
 * receiver can prove is that Google made it, on the sender's asking (the
 * "device auth" conversation), and like the open senders in wide use this
 * one does not ask. So the channel is private against who only listens, and
 * proves nothing about who answers: the caller connects only to an address
 * in the handheld's own subnet that answered the search, and nothing secret
 * of the player's goes over it. The mirrored picture's keys do, which is why
 * a screen that is private is never mirrored (the capture gives a card). */
#ifndef ZYCAST_CASTLINK_H
#define ZYCAST_CASTLINK_H

#include "castmsg.h"

#define CASTLINK_OUT 8192            /* what waits to be sent, at most */

typedef struct {
	int      fd;
	void    *ssl;                    /* SSL */
	bool     shaken;                 /* the TLS handshake is done */
	short    wants;                  /* POLLIN, POLLOUT */
	uint8_t  in[4 + CAST_MSG_MAX];
	size_t   have;
	uint8_t  out[CASTLINK_OUT];
	size_t   waiting;
	bool     more;                   /* a turn ended with messages still to read */
} castlink;

typedef void (*castlink_got)(const cast_msg *m, void *ctx);

/* Starts to connect; false when it cannot even start. With `ifname` the
 * connection is that interface's and no other's (castlink_hold): false when
 * the system does not hold it there. */
bool castlink_open(castlink *l, const uint8_t addr[4], uint16_t port, const char *ifname);
/* A socket held to one interface: what leaves it leaves there, whatever the
 * routes say. With the Wi-Fi gone and a phone's network or a private one up,
 * the route would else decide where a TV's number leads. True for no name
 * (a computer's test), false where it was asked for and is not to be had. */
bool castlink_hold(int fd, const char *ifname);
/* The connection's own end: the handheld's address on it, once it is known */
bool castlink_own(const castlink *l, uint8_t addr[4]);
int castlink_fd(const castlink *l);
short castlink_wants(const castlink *l);
/* True once messages can be sent */
bool castlink_ready(const castlink *l);
/* What can be done now: the handshake, what waits to be sent, and the whole
 * messages that came, each to `got`, CASTLINK_TURN of them at most: a
 * receiver that talks without end does not keep the caller from its other
 * work, or from ending. False when the channel is over: closed by the
 * receiver, broken, or it sent what is no message. */
#define CASTLINK_TURN 16
/* More is there to read without the socket saying so: call castlink_turn
 * again without waiting on the descriptor */
bool castlink_more(const castlink *l);
bool castlink_turn(castlink *l, castlink_got got, void *ctx);
/* One message of cast_say_*'s making; false when it does not fit behind what
 * still waits (the receiver does not read: the caller gives up on it) */
bool castlink_send(castlink *l, const uint8_t *msg, size_t n);
void castlink_close(castlink *l);

#endif
