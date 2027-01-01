/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MULTIPLAYER_H
#define ZYPEROS_MULTIPLAYER_H

#include "zypernet/profiles.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The guest's page on the site, and the version of the code for it
 * (multiplayer.c). A test of a page that is not online yet has its own: the
 * Makefile's PLAY_URL (mk/cross.mk). */
#ifndef MP_PAGE
#define MP_PAGE "https://zyperos.com/play/#"
#endif
#define MP_PAGE_VERSION 1
/* How a phone or a computer reaches us. The numbers are in that code. */
typedef enum { MP_NETWORK_WAY, MP_HOTSPOT_WAY, MP_CABLE_WAY } mp_reach;

/* One ZyperNet session. The broker owns the sockets and game bytes.
 * The launcher answers each confirmation separately. */
typedef enum {
	MP_WAIT, MP_SCAN, MP_ROOMS, MP_PAIR, MP_CHECK, MP_SEND, MP_TAKE, MP_TRANSFER, MP_LOBBY, MP_START, MP_READY, MP_ERROR
} mp_stage;
typedef enum { MP_FAILED, MP_NETWORK, MP_CONTENT, MP_DECLINED, MP_INCOMPATIBLE } mp_error;
typedef struct {
	const char *relay, *invite; /* invite goes through the launcher socket only */
	bool nearby;
	const char *label; /* host's display title for discovery or a paired browser */
	const char *web, *lang; /* DS guest, shared player page root and language */
	bool hotspot;           /* ...over the handheld's own */
} mp_route;
typedef struct {
	long pid;
	int fd;
	bool host, nearby, internet, picked, phone;
	char ip[16], url[112], pin[9]; /* never put these in logs or a discovery packet */
	/* The same guest's way in through zyperos.com/play, empty without one,
	 * and when it is the code on the screen (mp_code). `there`: the network
	 * that the handheld joined leads to that page (multiplayer_page.h).
	 * `asked`: a phone on the handheld's own page cannot do without it. */
	char secure[160];
	mp_reach way;
	bool there, asked;
	char again[16];   /* the phone that is to join our hotspot again, for the page to take and empty */
	unsigned port, direct;
	uint8_t print[32];
	bool skip, counting;
	uint32_t since;
	unsigned count, selected;
	/* Nearby labels are unverified display hints. Never use them for a path. */
	struct { const mp_profile *profile; char number[5], title[64]; uint8_t id; } rooms[4];
	mp_stage stage;
	mp_error error;
	const mp_profile *profile;
	char dir[96], code[10], title[256], input[512];
	unsigned bytes;
	size_t used;
} mp_session;

const mp_profile *mp_system(const char *tag);
bool mp_supported(const char *tag, const char *file);
typedef bool (*mp_library)(void *ctx, int fd);
bool mp_begin_indexed(mp_session *s, const char *root, bool host, const char *tag, const char *rom,
                      const char *self, const char *peer, mp_library write_index, void *ctx, const mp_route *route);
bool mp_begin(mp_session *s, const char *root, bool host, const char *tag, const char *rom,
              const char *self, const char *peer);
void mp_poll(mp_session *s);
bool mp_accept(mp_session *s);
bool mp_pick(mp_session *s);
/* Starts only once the verified lobby is visible. Same 2 s clock as the
 * screensaver preview. Call after handling cancel and before drawing. */
bool mp_countdown(mp_session *s, uint32_t now, bool visible, bool press);
uint32_t mp_elapsed(const mp_session *s, uint32_t now);
/* The code for a phone: `secure` on a network that leads to that page, and
 * everywhere once a phone asked for it. Else the handheld's own page, which
 * needs nothing but the handheld and stays good beside the other one. */
const char *mp_code(const mp_session *s);
void mp_address(const mp_session *s, const char *name, char *out, size_t n);
void mp_end(mp_session *s);

/* No resume path, library save or persistent options in a match. */
typedef struct {
	char executable[1024], core[1024], game[128], socket[128];
	char *argv[11];
} mp_launch;
bool mp_command(const mp_session *s, const char *root, mp_launch *run);

#endif
