/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_IMMICHFIND_H
#define ZYPEROS_IMMICHFIND_H

/* Immich's server looked for on the network the handheld is on (DESIGN.md
 * 11.68, "Connecting"): each address of its own /24 is asked once, on
 * Immich's port, for Immich's greeting (GET /api/server/ping, which answers
 * {"res":"pong"}), and nothing else is said to anybody. Only when the player
 * presses A on Connect. A worker's: home it takes IMMF_MS at most. */
#include <stdbool.h>

#define IMMF_MAX 4        /* the servers found that are kept */
#define IMMF_MS  3500
/* The asks that begin together, and how long after each such wave the next
 * does: 254 of them over about half a second, never all in one moment */
#define IMMF_WAVE    32
#define IMMF_WAVE_MS 60

/* Where it looks, addresses in host order: the devices of the player's private
 * network one by one, and the /24 of each of `own`. That network's own
 * address is no home network's, though the handheld has it too: a /24 of it
 * is strangers' numbers, which would be asked for by the Wi-Fi. A device is
 * asked only while `carries` says that what is sent to it goes inside, and
 * by that interface alone.
 *
 * The devices are asked first, and have a time of their own: the way to one
 * may have to be made first, across the internet, and the first words lost on
 * it come again only after one second, three and seven. The network can be on
 * its way up too, or a device without its address yet: the list is looked at
 * again for that long, and each device asked once, when it can be. */
#define IMMF_DEVICES    64
#define IMMF_PRIVATE_MS 12000
#define IMMF_AGAIN_MS   250
typedef struct {
	const unsigned *own;
	int nown;
	/* The devices that have an address, into ip; how many. *known: all there
	 * are. *settled: the network is up, so this is the list. False with no
	 * private network on (NULL for none ever). */
	bool (*devices)(unsigned *ip, int max, int *n, int *known, bool *settled);
	bool (*carries)(const char *host);
	/* The check's own way to a device; NULL for MESH_IF's */
	int  (*dial)(int fd, unsigned ip);
} immf_where;

/* What became of the asks, for the log: numbers alone. One that refused is a
 * machine that is there with that port closed: a server on another port. One
 * that connected and did not greet is another program, or one that wants
 * https. */
typedef struct {
	int asked, refused, connected, greeted;
} immf_asks;
typedef struct {
	immf_asks home;
	bool on;               /* a private network, the devices known there, and theirs */
	int known;
	immf_asks inside;
} immf_count;

/* The servers there, at `port`: `found` is told of each as it answers. `stop`
 * ends it early (NULL for never). */
void immf_look(const immf_where *w, int port, void (*found)(void *ctx, unsigned ip),
               bool (*stop)(void *ctx), void *ctx, immf_count *count);

#endif
