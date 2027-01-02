/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SHARECABLE_H
#define ZYPEROS_SHARECABLE_H

/* Share Games over one USB-C cable between the two handhelds (src/share.h),
 * beside a shared Wi-Fi and the receiver's own network: the cable's network
 * brought up with nothing to choose. Each end finds its own job from its port, while Send To or Receive is open and for
 * as long as games that began on the cable move:
 *
 *   the port gives power (a plug asks for it, or the port is a USB host
 *   already): it is made the host for that plug, once, and the other
 *   handheld's network gadget is asked for an address (src/cablelink.h);
 *   the other one's address is the other end of the lease it gives. A port
 *   that is a host already, with something else on it (a Wi-Fi adapter, a
 *   DAC) or nothing, is left as it is: nothing is done on it before a
 *   handheld is on its bus.
 *
 *   the port is fed with data: this one's own network gadget is bound; its address is its own and the other
 *   one's is its udhcpd's one lease.
 *
 *   nothing on the port: it waits. An end that waits for power sees nothing
 *   until the other one gives it, so with both pages open, in either order,
 *   the cable comes up by itself.
 *
 * Up, the screen names the other end's address to the engine: a datagram to
 * everyone does not leave on the cable, whose lease has no router. The cable
 * out, it waits again, and comes up again when the cable is back, so games
 * held halfway go on from the byte kept. Leaving undoes what was done on the
 * port, and nothing else.
 *
 * What is on the port must be a ZyperOS handheld. On the end that gives
 * power the device on its bus says so (its maker), and until it does its
 * network is left alone: a phone that shares its network is asked about on
 * the shelf, never joined from here. On the fed end, where usbrole tells a
 * computer that configured the gadget from a handheld, a computer's cable is
 * never said to be up.
 *
 * The port is looked at five times a second at most. No SDL and no system
 * calls of its own: everything it does on the port goes through
 * sharecable_ops, which src/sharecable_port.c fills with the real ones
 * (src/cablelink.h's) and tools/sharecable-check.c with fakes. */

#include <stdbool.h>

#define SHARECABLE_LOOK_MS  200u
#define SHARECABLE_ADDR_MAX 16

typedef enum {
	SHARECABLE_OFF,       /* not wanted, or this handheld has no cable ends */
	SHARECABLE_WAITING,   /* nothing on the port it can use yet */
	SHARECABLE_COMING,    /* its end begun: the network on its way */
	SHARECABLE_UP,        /* both addresses known (sharecable_addrs) */
	SHARECABLE_GONE       /* it was up and the cable went: it waits for it again */
} sharecable_state;

/* This end of the cable, as the port tells it */
typedef enum { SHARECABLE_END_NONE, SHARECABLE_END_GIVES, SHARECABLE_END_FED } sharecable_end;
/* The port that wants to give power (`asks`, a plug that asks for it) or is a
 * host already gives it, whatever else it reads: once a host, its own 5 V is
 * what the power reading says. A port that a computer's or another handheld's
 * host feeds with data (`fed`) is the other end. */
sharecable_end sharecable_end_of(bool asks, bool host, bool fed);

/* What was done on the port and is still to undo: the giving end's join
 * (join_end), the fed end's gadget (host_down) */
typedef enum { SHARECABLE_OWES_NOTHING, SHARECABLE_OWES_JOIN, SHARECABLE_OWES_HOST } sharecable_owed;

/* One look at the port */
typedef struct {
	bool           can;        /* this handheld has cable ends, and its port's state was read */
	sharecable_end end;
	unsigned       plug;       /* the plug's number, so a new plug is a new try; 0 none */
	bool           asks;       /* the giving end: a plug asks for power the port does not
	                            * give yet. False on a port that is a host already. */
	bool           handheld;   /* the giving end: the device it powers says it is a ZyperOS
	                            * handheld. The fed end: nothing says a computer feeds it. */
} sharecable_port;

typedef struct {
	void (*port)(sharecable_port *out);
	/* The giving end: the port the host for the plug on it (false, nothing
	 * done, when it may not be); the other's network asked for (1 with this
	 * end's address in `self` and the other's in `other`, 0 not yet, -1 the
	 * port gives no power any more); and its end */
	bool (*join_start)(void);
	int  (*join_poll)(char *self, unsigned sn, char *other, unsigned on);
	void (*join_end)(void);
	/* The fed end: its gadget bound (false when it cannot be); its own
	 * address on it yet, with the other's; and let go */
	bool (*host_up)(void);
	bool (*host_addr)(char *self, unsigned sn, char *other, unsigned on);
	void (*host_down)(void);
	/* While up: the cable out, on the fed end (`fed`) or the giving one */
	bool (*out)(bool fed);
	unsigned (*now)(void);     /* milliseconds */
} sharecable_ops;

/* The real ones (src/sharecable_port.c), and whether this handheld has the
 * cable's ends at all (its profile says so and usbrole's state can be
 * read): where it has not, nothing of the cable runs and no page speaks of
 * one */
extern const sharecable_ops sharecable_port_ops;
bool sharecable_port_can(void);

/* One cable's state: the launcher has one; the check has one for each of
 * its two handhelds. All zeros is off, with nothing to do it with. */
typedef struct {
	const sharecable_ops *ops;
	sharecable_state st;
	sharecable_end   end;                /* the end it is coming up or up as */
	sharecable_owed  owes;
	unsigned         at;                 /* the last look, 0 none yet */
	sharecable_end   refused;            /* a start the port refused: not made again... */
	unsigned         refused_plug;       /* ...until the port reads another end or another plug */
	char             self[SHARECABLE_ADDR_MAX], other[SHARECABLE_ADDR_MAX];
	unsigned         ups;
} sharecable;

void sharecable_use(sharecable *c, const sharecable_ops *ops);
/* One pass, as often as the caller likes. `want`: a page that uses the cable
 * is open, or games that began on it move. Not wanted, what was done on the
 * port is undone at once and it is off; wanted, the port is looked at
 * (SHARECABLE_LOOK_MS apart at most) and its end moved along. */
void sharecable_tick(sharecable *c, bool want);
sharecable_state sharecable_now(const sharecable *c);
/* The end it is coming up or up as; SHARECABLE_END_NONE otherwise */
sharecable_end   sharecable_end_now(const sharecable *c);
sharecable_owed  sharecable_owes(const sharecable *c);
/* While up: this end's address and the other handheld's. False, and both
 * empty, otherwise. */
bool sharecable_addrs(const sharecable *c, char *self, unsigned sn, char *other, unsigned on);
/* How many times it came up since sharecable_use: the screen names the
 * other's address to the engine at each */
unsigned sharecable_ups(const sharecable *c);

#endif
