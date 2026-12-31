/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_IMMICHD_H
#define ZYPEROS_IMMICHD_H

/* The player's Immich server (DESIGN.md 11.68, "Immich"): the account this
 * handheld is signed in to, and the backup of its screenshots and
 * recordings. src/immich.h builds the requests, src/net.h sends them,
 * src/immichup.h knows what of the card is there already, and
 * src/immichpics.h has the photos Album shows.
 *
 * Off until the player connects: with no account nothing here starts a
 * thread, opens a file or asks a network anything, and the tick is one
 * comparison.
 *
 * The key. The password is used for one sign-in and wiped; what stays is an
 * API key this handheld made for itself, with the rights src/immich.h names
 * and no others. It is in the handheld's own settings, a file only the
 * launcher reads, under a name that ends in ".key" and so is in no dump
 * (src/db.c); it goes to curl in the request's own file; no log says it; and
 * it is in none of Sync's groups (src/syncgroups.c), so each handheld signs
 * in for itself and can be cut off by itself.
 *
 * The backup runs as a game ends, as Album opens, as a network comes back,
 * and on Back Up Now; never while a game runs, and not on a battery under
 * IMMICHD_LOW with no charger. One run goes through what waits, the oldest
 * first, and ends: a server that does not answer is asked again at the next
 * of those, never by a timer. The work is a thread's; the calls below read
 * what it last knew, or leave it something to do, and return at once. */
#include "immich.h"
#include "net.h"

#include <stdbool.h>
#include <stddef.h>

#define IMMICHD_LOW   10
#define IMMICHD_ALBUM "ZyperOS"        /* the album in Immich */
#define IMMICHD_CHOSEN 200             /* the albums a player can choose */

/* The settings' names, in the handheld's own (db_dev) */
#define IMMICHD_KEY_PREFIX "immich."

typedef struct { const char *folder, *name; } immichd_system;
/* `wifi`: the name of the Wi-Fi it is on, "" for none or another way out */
#define IMMICHD_WIFI_MAX 33
typedef struct { bool network, charging; int battery; char wifi[IMMICHD_WIFI_MAX]; } immichd_facts;
/* The word that says which private network it is (mesh_network) */
#define IMMICHD_NET_MAX 40

/* The account, as the settings keep it: once they are open */
void immichd_load(void);
/* At the start: the handheld's name (its key's in Immich) and the card's
 * systems, whose names go beside a game's */
void immichd_init(const char *self, const immichd_system *sys, int n);
/* Every pass of a screen, `home` for the shelf's own, where no game runs.
 * True when what the row, the marks or the words say changed (a redraw). */
bool immichd_tick(const immichd_facts *f, bool home);
/* The Wi-Fi's name alone, from a page that waits for a job and draws no
 * shelf to tick from */
void immichd_wifi(const char *name);
/* The player's private network (src/meshd.h), each asked from any thread:
 * whether it carries what is sent to an address now (mesh_carries), the
 * address of the device that has a name there (mesh_device_named), which
 * network that is (mesh_network), and the devices on it (immf_where's). With
 * none given it carries nothing. */
typedef struct {
	bool (*carries)(const char *host);
	bool (*named)(const char *name, char *addr, size_t n);
	bool (*network)(char *word, size_t n);
	bool (*devices)(unsigned *ip, int max, int *n, int *known, bool *settled);
} immichd_private;
void immichd_private_network(const immichd_private *p);
void immichd_game_begin(void);
void immichd_game_end(void);
/* The screen is recorded or somebody watches it, or neither any more
 * (src/latework.h, latework_backup_waits): the backup waits, as it does for a
 * game, and what a page asks for goes on. Then it goes on by itself. Said as
 * often as wanted. */
void immichd_stand_back(bool on);
/* The launcher ends: whatever is on its way is let go, and the threads */
void immichd_quit(void);

/* ---- the account -------------------------------------------------------- */

bool immichd_on(void);
void immichd_name(char *out, size_t n);
void immichd_url(char *out, size_t n);
/* The key's name in Immich, for the player to find it there */
void immichd_key_name(char *out, size_t n);

/* What Album shows of the account */
typedef enum { IMMICHD_ALL, IMMICHD_SOME, IMMICHD_NONE } immichd_show;
immichd_show immichd_shows(void);
bool immichd_chosen(const char *album);
int  immichd_nchosen(void);
void immichd_set_shows(immichd_show s, const char (*album)[IMM_ID_MAX], int n);

/* ---- connecting --------------------------------------------------------- */

/* Immich looked for on this network (src/immichfind.h), once. The servers so
 * far; *looking until every address was asked, and the devices of a private
 * network had their time. */
void immichd_find(void);
int  immichd_found(char (*url)[IMM_URL_MAX], int max, bool *looking);

/* One job at a time, the player waiting for it */
typedef enum {
	IMMICHD_J_NONE, IMMICHD_J_WORKING, IMMICHD_J_DONE,
	IMMICHD_J_NO_ANSWER,      /* nothing answered there */
	IMMICHD_J_BAD_LOCK,       /* its certificate is nobody's we know */
	IMMICHD_J_NOT_IMMICH,     /* something answered, and it is not Immich */
	IMMICHD_J_OLD,            /* a server older than 2.0.0 */
	IMMICHD_J_WRONG,          /* the email or the password */
	IMMICHD_J_REFUSED,        /* it would not make a key, or answered nonsense */
	IMMICHD_J_STOPPED
} immichd_job;
immichd_job immichd_job_now(void);
/* B: the job ends as soon as it can, and what it had made is taken back */
void immichd_job_stop(void);

/* Signs in: the server's version, the sign-in, the key, how many photos the
 * account has, its albums, and out again. `password` is copied for the job
 * and wiped here; the job wipes its copy as it is sent. Nothing is kept yet:
 * immichd_connect keeps it, and whatever way the player leaves otherwise,
 * immichd_forget takes it back.
 *
 * `wifi` is the network it is done on. An http:// server has no lock, so
 * whoever shares the network can read the key as it goes: such an account is
 * its home network's alone, and on any other nothing is asked of it, by
 * itself or not. Signed in again elsewhere, that is its home. An https://
 * one is asked from anywhere, and so is an http:// one that is a device of
 * the player's private network (imm_url_mesh), which locks what it carries:
 * only while it does, and only by its interface. When it goes, so does what
 * is on its way, and nothing more is asked.
 *
 * Every private network gives out the same addresses, so the account keeps
 * which one it was signed in on, by its word. On another one, a sign-in to
 * the same service again too, that address can be somebody else's device:
 * nothing is asked of it before the player says that the server is there
 * (immichd_net_ask). */
void immichd_sign_in(const char *url, const char *email, char *password, const char *wifi);
void immichd_signed(char *name, size_t n, long *photos);
/* The server's version, for a page that says it is too old */
void immichd_server_version(char *out, size_t n);
/* The account's albums, as the sign-in or the last immichd_albums_ask read
 * them; -1 for not read yet */
int  immichd_albums(imm_album *out, int max);
void immichd_albums_ask(void);         /* a job */
/* How many of the card's screenshots and recordings the account signed in to
 * does not have, counted as the sign-in ended: what a backup would send at
 * once. -1 when it is the account that is connected already, whose backup
 * is on or off as the player left it. */
int  immichd_to_send(void);
/* Keeps it. `backup` is the player's own answer for an account that is new
 * here: with it the first files go at once, and without it nothing goes
 * till Back Up Screenshots is turned on. For the account that is connected
 * already it says nothing, and the setting stays. */
bool immichd_connect(immichd_show s, const char (*album)[IMM_ID_MAX], int n, bool backup);
/* The sign-in left, at any moment of it: under way, it ends, and takes what
 * it made back; done and not kept, its key is deleted. With neither, nothing:
 * the account's own key is never touched. A server that does not answer
 * then has the key still, and the log says so, by its name. */
void immichd_forget(void);
/* Disconnect: the key taken off the server, if it answers, then everything
 * of it off the handheld. A job: DONE, or NO_ANSWER when the server still
 * has the key. */
void immichd_disconnect(void);

/* ---- the backup --------------------------------------------------------- */

bool immichd_backup(void);
void immichd_set_backup(bool on);
typedef enum {
	IMMICHD_OFF,              /* no account, or Back Up Screenshots off */
	IMMICHD_DONE,             /* nothing waits, and the server said just now that it has them all */
	IMMICHD_SEEN,             /* nothing waits, and it said so then: immichd_seen_when */
	IMMICHD_UNSEEN,           /* nothing waits, and it was never asked */
	IMMICHD_GONE,             /* nothing waits, and `total` it had are not there any more (immichd_send_gone) */
	IMMICHD_BUSY,             /* `done` of `total` */
	IMMICHD_NO_NETWORK,       /* `total` wait for one */
	IMMICHD_AWAY,             /* `total` wait for the home network, or the private one (immichd_sign_in) */
	IMMICHD_OTHER_NET,        /* `total` wait for the player's word on another private network (immichd_net_ask) */
	IMMICHD_BATTERY,          /* `total` wait for more of it */
	IMMICHD_SCREEN,           /* `total` wait while the screen is recorded or shared (immichd_stand_back) */
	IMMICHD_NO_SERVER,        /* `total` wait: it did not answer */
	IMMICHD_SIGN_IN,          /* the server does not know the key any more */
	IMMICHD_OTHER_CARD,       /* this card's list is another account's */
	IMMICHD_NEW_CARD,         /* a card with no list and `total` pictures, which nobody was asked about yet */
	IMMICHD_NOT_TAKEN,        /* `total` the server would not have */
	IMMICHD_CARD              /* the card would not have the list, or not give it */
} immichd_state;
immichd_state immichd_status(int *done, int *total);
long immichd_seen_when(void);  /* as src/shotname.h keeps a time */
/* A run asked for: a file went, or came back */
void immichd_look(void);
/* The same, and the card's list held against the server after it, in parts:
 * a page that says what is in Immich `opened`, or a pass of one that is open,
 * which asks every ten minutes and on another network. */
void immichd_hold(bool opened);
/* What was there and is not any more: how many, and how many of those are in
 * its trash. They are not sent again by themselves, since the player may have
 * deleted them there; immichd_send_gone sends those that are not in the
 * trash, on the player's yes. */
int  immichd_gone(int *trash);
void immichd_send_gone(void);
/* Back Up Now: the files a server would not have asked again too */
void immichd_now(void);
/* This card backed up to this account from now on: a new list */
void immichd_take_card(void);
/* A picture of the card, by its path, waits to be sent */
bool immichd_waits(const char *path);
/* Where it is known to be: in Immich too only when the server said so, now or
 * at `*when`. With no list looked at yet, or a card that is another account's,
 * nothing is known, and nothing is claimed. */
typedef enum { IMMICHD_AT_UNKNOWN, IMMICHD_AT_WAITS, IMMICHD_AT_THERE, IMMICHD_AT_SEEN, IMMICHD_AT_GONE } immichd_at;
immichd_at immichd_where(const char *path, long *when);
/* The server asked about one picture, whose file is `file` (it may be in
 * Recently Deleted), before a question about deleting it; and whether it said,
 * within the last minute, that it has it. */
void immichd_seek(const char *path, const char *file);
bool immichd_stays(const char *path);
/* Files move, and no game has them wait: how far, 0 to 100 */
bool immichd_moving(int *pct);

/* ---- for src/immichpics.c ----------------------------------------------- */

typedef struct {
	char url[IMM_URL_MAX], key[IMM_KEY_MAX];
	imm_version v;
	char user[IMM_ID_MAX];
	char wifi[IMMICHD_WIFI_MAX];  /* where it was signed in */
	char net[IMMICHD_NET_MAX];    /* and on which private network, for a server inside one */
} immichd_account;
bool immichd_account_now(immichd_account *a);
/* A request with the account's key, its path after "/api" */
bool immichd_ask(const immichd_account *a, net_method method, const char *path, const char *json, long max,
                 bool (*stop)(void *), void *ctx, net_reply *out);
/* The server's version asked with no key, before the key is sent anywhere:
 * whether an Immich is there. Kept when it changed. */
bool immichd_there(immichd_account *a, bool (*stop)(void *), void *ctx);
/* A request that carried the key came back 401 or 403. A server that does not
 * know the key any more says so, and so can whatever stands before it (a
 * proxy's own sign-in, a rule on a path), which knows nothing of the key. So
 * the server is asked about the key itself: IMMICHD_KEY_GONE only where an
 * Immich that answers for itself does not know it, or knows it without a
 * right it was made with, and that is noted (IMMICHD_SIGN_IN). */
typedef enum { IMMICHD_KEY_UNKNOWN, IMMICHD_KEY_GOOD, IMMICHD_KEY_GONE } immichd_key;
immichd_key immichd_key_look(immichd_account *a, bool (*stop)(void *), void *ctx);
/* A copy of the key, done with */
void immichd_wipe(void *p, size_t n);
/* Another number each time the handheld comes to a network: what was known of
 * a server's address is known of that one alone. Never 0. */
unsigned immichd_way_no(void);
/* Not now: a game runs, or the launcher ends */
bool immichd_halted(void);
bool immichd_network(void);
/* A network, and not the one an account with no lock is kept to */
bool immichd_away(void);
/* That one's name */
void immichd_home(char *out, size_t n);
/* The account's server is inside the player's private network, which is what
 * immichd_away waits for then; and whether an address typed can be asked
 * now: false for one of those that it does not carry */
bool immichd_by_mesh(void);
bool immichd_carried(const char *url);
/* The address its server is asked at there, for a net_req's `addr`; false for
 * a server that is not inside one, or that has none now */
bool immichd_addr(const char *url, char *out, size_t n);
/* It is on another private network than the one the account was signed in on.
 * The question, begun: true while it is so, and which network it is about is
 * kept. Yes: the account is that network's from now on. False when it is on
 * another again by then, or on none. */
bool immichd_other_net(void);
bool immichd_net_ask(void);
bool immichd_net_yes(void);
/* The folder of its pictures (src/immichcache.h) */
void immichd_cache_dir(char *out, size_t n);

/* A shot's made-up state (--immich KIND, src/immich_screen.h) */
void immichd_shot(const char *kind);

#endif
