/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_SESSION_H
#define ZYPERNET_SESSION_H

/* A session of ZyperNet as the launcher has it, whoever the other player is:
 * another handheld, a browser that runs a DS of its own, or a browser in the
 * game that runs here. Each is one run of the program beside the launcher
 * (src/zypernet/zypernet.h), which owns the sockets and the game's bytes, and
 * says what happens in lines. They are read in one place, session.c, and a
 * session ends in one place, mp_end.
 *
 * Every session has an ID of its own, 64 random bits. The program says it in
 * its first line, Diatom in each answer about its guests and in the game it
 * shares (gameshare.h). What another session's ID came with is not taken. */

#include "../door.h"
#include "../profiles.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The guest's page on the site, and the version of the code for it
 * (session.c). A test of a page that is not online yet has its own: the
 * Makefile's PLAY_URL (mk/cross.mk). */
#ifndef MP_PAGE
#define MP_PAGE "https://zyperos.com/play/#"
#endif
#define MP_PAGE_VERSION 1

/* How the other player reaches us: the Wi-Fi network that the handheld has
 * joined, its own hotspot, or the USB cable. The numbers are in that code.
 * ZN_WAY_OWN is between two handhelds alone: a network that the host makes
 * for the guest (near.h). */
typedef enum { ZN_WAY_NETWORK, ZN_WAY_HOTSPOT, ZN_WAY_CABLE, ZN_WAY_NONE, ZN_WAY_OWN } zn_way;

/* Two handhelds: MP_WAIT, MP_ROOMS on a guest that has hosts to pick from,
 * MP_CHECK once the other one is in, MP_TRANSFER while the game is copied and
 * MP_READY. Nothing is asked on the way, but MP_PAIR through a relay. Two Game
 * Boys go on from MP_READY: mp_up once this one's game is held where it takes
 * the cable, and MP_CABLED when its end of it is here, on both at once. A
 * browser's DS: MP_SCAN until the phone comes, MP_SEND and MP_LOBBY, which the
 * host answers. A browser in the game that runs is in MP_WAIT until the page is
 * served, in MP_SCAN until it comes and in MP_LOBBY while it plays. MP_IDLE: no
 * session. */
typedef enum {
	MP_WAIT, MP_SCAN, MP_ROOMS, MP_PAIR, MP_CHECK, MP_SEND, MP_TRANSFER, MP_LOBBY, MP_START, MP_READY, MP_CABLED, MP_ERROR, MP_IDLE
} mp_stage;
typedef enum { MP_FAILED, MP_NETWORK, MP_CONTENT, MP_DECLINED, MP_INCOMPATIBLE, MP_VERSION } mp_error;
typedef struct {
	const char *relay, *invite; /* invite goes through the launcher socket only */
	bool nearby;
	bool direct;       /* a host on a USB cable: two Game Boys have a connection of their own */
	const char *label; /* the display title of `rom`, for discovery, a paired browser or the one it links with */
	const char *name;  /* what the other handheld calls this one */
	const char *web, *lang; /* a browser as the DS guest: its page's folder and language */
	zn_way way;             /* a door on the network alone (door.h) */
} mp_route;
/* The Game Boy's Link Cable with another handheld (../cable.h): two games and
 * two saves, and none of them sent */
typedef struct {
	const char *exe;
	const char *own, *other;   /* other: the host's address, NULL for the host itself */
	const char *name, *game;   /* what the other handheld reads of this one */
	const char *port;          /* NULL for ZyperNet's own */
} mp_cable;
/* A browser in the game that runs: no copy of the game goes to it */
typedef struct {
	const char *exe, *web, *lang, *theme, *share, *self;
	const char *id;     /* the share's, mp_new_id's */
	const char *door;   /* the door of this game's session before, "" for a new one */
	zn_way way;
} mp_stream;
enum { MP_ID = 16, MP_COPY = -1, MP_OWN = 0 };
typedef struct {
	char id[MP_ID + 1];
	bool known;         /* the program said it */
	long pid;
	int fd;
	unsigned left_at;   /* when it was told to go, 0 for not */
	bool host, nearby, internet, picked, phone;
	bool streamed;      /* mp_stream's: the game's share says when it is over */
	bool cable;         /* mp_cable's. MP_READY has the connection in `link`, the
	                     * caller's from there (-1 once taken), the other
	                     * handheld's name in `other` and its game in `title` */
	int link;
	/* Two Game Boys: each plays a game of its own. `own`: which one this is,
	 * the one that mp_begin had (MP_OWN), a line of this session's list
	 * (mp_found), or MP_COPY, a copy of the host's for this match. From
	 * MP_CABLED the cable's end is in `link`; Diatom gets a copy, and this one
	 * stays for mp_end, which ends the cable for both. */
	bool up;
	int own;
	char other[32];     /* the other handheld's name, once it is in */
	bool version;       /* one with another version of ZyperNet is near */
	char door[DOOR_LINE];  /* streamed, on the network: the door, for the next start */
	char ip[16], url[112], pin[5]; /* never put these in logs or a discovery packet */
	/* The same guest's way in through zyperos.com/play, empty without one,
	 * and when it is the code on the screen (mp_code). `there`: the network
	 * that the handheld joined leads to that page (page.h). `asked`: a phone
	 * on the handheld's own page cannot do without it. */
	char secure[160];
	zn_way way;
	bool there, asked;
	char again[16];   /* the phone that is to join our hotspot again, for the page to take and empty */
	unsigned port;
	bool counting;
	uint32_t since;
	unsigned count, selected;
	/* The hosts' own words, for the screen alone. Never use them for a path. */
	struct { const mp_profile *profile; char name[24], title[64]; uint8_t id; } rooms[4];
	mp_stage stage;
	mp_error error;
	const mp_profile *profile;
	char dir[96], code[10], title[256], input[512];
	unsigned bytes, copied;   /* of the game that is copied */
	size_t used;
} mp_session;

const mp_profile *mp_system(const char *tag);
bool mp_supported(const char *tag, const char *file);
typedef bool (*mp_library)(void *ctx, int fd);
bool mp_begin_indexed(mp_session *s, const char *root, bool host, const char *tag, const char *rom,
                      const char *self, const char *peer, mp_library write_index, void *ctx, const mp_route *route);
bool mp_begin(mp_session *s, const char *root, bool host, const char *tag, const char *rom,
              const char *self, const char *peer);
bool mp_begin_stream(mp_session *s, const mp_stream *to);
bool mp_begin_cable(mp_session *s, const mp_cable *to);
/* False when the system has no random bytes */
bool mp_new_id(char id[MP_ID + 1]);
void mp_poll(mp_session *s);
bool mp_accept(mp_session *s);
bool mp_pick(mp_session *s);
/* Two Game Boys at MP_READY: this one's game is here, held, for the cable */
bool mp_up(mp_session *s);
/* The player's own game for the match, from this handheld's own list. False
 * for one that is not from there. */
bool mp_found(const mp_session *s, char *out, size_t n);
/* Starts only once the verified lobby is visible. Same 2 s clock as the
 * screensaver preview. Call after handling cancel and before drawing. */
bool mp_countdown(mp_session *s, uint32_t now, bool visible, bool press);
/* The clock alone, for a lobby with no broker (a streamed game's). */
bool mp_counted(mp_session *s, uint32_t now, bool visible, bool press);
uint32_t mp_elapsed(const mp_session *s, uint32_t now);
/* The code for a phone: `secure` on a network that leads to that page, and
 * everywhere once a phone asked for it. Else the handheld's own page, which
 * needs nothing but the handheld and stays good beside the other one. */
const char *mp_code(const mp_session *s);
void mp_address(const mp_session *s, const char *name, char *out, size_t n);
/* The program told to go, and not waited for; and whether it has gone, with
 * its exit status. mp_end after both. */
void mp_leave(mp_session *s);
bool mp_gone(mp_session *s, int *status);
/* Over: the program gone (SIGKILL when a second was not enough), what it said
 * last read, and every secret and file of the session removed */
void mp_end(mp_session *s);

/* What a session is done with. tools/zypernet/seats-check.c has its own. */
typedef struct {
	long (*spawn)(char *const argv[], int *fd);
	void (*signal)(long pid, int sig);
	bool (*ended)(long pid, int *status);
	unsigned (*now)(void);
	void (*sleep)(unsigned ms);
	bool (*random)(void *out, size_t n);
	/* A browser's page is about to want port 80 */
	void (*free_port)(void);
} mp_system_calls;
extern mp_system_calls mp_sys;

/* The copy made for a match: no resume path, library save or persistent
 * options. `socket` is empty for a linked Game Boy, whose cable is `link`;
 * false for one that plays a game of its own. */
typedef struct {
	char core[1024], game[128], socket[128];
} mp_launch;
bool mp_command(const mp_session *s, const char *root, mp_launch *run);

#endif
