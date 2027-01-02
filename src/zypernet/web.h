/* SPDX-License-Identifier: GPL-3.0-only */
/* The browser server, one for every system: the guest's page, its address,
 * its WebSocket and who may play (door.h). What a guest plays comes after it:
 * the game's own picture and sound (stream.h), or a Nintendo DS of its own
 * that meets the handheld's by radio (ds.h).
 *
 * It listens on one address alone, the handheld's on the way that the player
 * chose, and answers only addresses of that network: on the cable, the
 * handheld's Wi-Fi may still be on a public one. Every other name leads to
 * the page at its number. On the hotspot each name is the handheld (captive.h),
 * so a phone's internet check lands here and opens its sign-in sheet on the
 * page. The page is never drawn inside another site's, and only the page
 * itself may open the socket, so a site in another tab can neither hold the
 * second player's place nor watch the game.
 *
 * A browser can have the same page from https://zyperos.com/play/, as Safari
 * on iOS 27 compiles no code on a page from a plain http address. That page
 * may open no WebSocket to here, so it comes over the direct link (direct.h),
 * which is one more way to the same door.
 *
 * It says to the launcher, a line each: "PORT n"; "DIRECT port certificate
 * key" where the direct link is open; and "DOOR key pin wrong" (door_line)
 * where a guest is asked for one of the two, or "OPEN" where not. After each
 * wrong PIN "WRONG n" says how many there were. "SECURE", once: a phone on
 * this page needs the other one. "KEPT address", on the hotspot while nobody is
 * in: that phone has the other page, and is to join again (web.c, kept).
 *
 * Nothing here waits, but for the last words over the direct link (direct.h).
 * The caller's loop owns poll(). */
#ifndef ZYPERNET_WEB_H
#define ZYPERNET_WEB_H

#include <netinet/in.h>
#include <poll.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "direct.h"

enum { WEB_NEWCOMERS = 4, WEB_FDS = 2 + WEB_NEWCOMERS };

typedef struct {
	struct in_addr own, mask;   /* in network order */
	int port;                   /* -1: 80, or ZyperNet's own where that is taken */
	const char *root, *lang;    /* res/web, and the language's code */
	const char *theme;          /* the handheld's own look, read at each request; NULL for none */
	bool ds;                    /* the page runs a DS of its own */
	bool hotspot;               /* the network is the handheld's own */
	bool local;                 /* the address is one that the page on zyperos.com takes */
	/* A guest that may play, from that address: its socket, and the n bytes
	 * it sent already. False when every seat is taken: it is told so. */
	bool (*seat)(int fd, struct in_addr from, const uint8_t *sent, size_t n);
	/* The same on the direct link, which stays web.c's to run. NULL for a
	 * game that needs none: then none is opened, as on an address that the
	 * page would refuse. */
	bool (*seat_direct)(zn_direct *link);
	/* Whether a guest has the seat; with seat_direct */
	bool (*taken)(void);
} web_page;

/* Listens, as door.h now says. False with errno for no such address or port. */
bool web_open(const web_page *page);
void web_close(void);

/* The requests and the newcomers, moved along. `listener`: whether poll() had
 * something on the first of web_wait's sockets, or true when nobody asked. With
 * nothing to do it makes no system call. True when something moved. */
bool web_poll(bool listener, long now_ms);

/* The sockets to wait for, the listener first, WEB_FDS at most: how many.
 * While web_busy, a page is on its way out and wants a look every 2 ms. */
int  web_wait(struct pollfd *p);
bool web_busy(void);
/* The direct link's own clock: how many ms poll() may wait, INT_MAX for no link */
int  web_tick(void);
/* When a newcomer's time is up, LONG_MAX for never */
long web_due(void);

/* Text to a guest and a close with `code` (RFC 6455, 7.4). The socket is
 * taken from the caller and goes once the browser answered, or soon after. */
void web_tell(int fd, const char *text, unsigned code);

/* The guest on the direct link is done, with these last words, or NULL for
 * none. The link waits for the next one. */
void web_direct_done(const char *words);

#endif
