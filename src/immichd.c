/* SPDX-License-Identifier: GPL-3.0-only */
/* The player's Immich server. See src/immichd.h. */
#include "immichd.h"

#include "db.h"
#include "immichcache.h"
#include "immichfind.h"
#include "immichpics.h"
#include "immichup.h"
#include "library.h"
#include "platform.h"
#include "posename.h"
#include "shotname.h"
#include "textadd.h"

#include <arpa/inet.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SYSTEMS 128
/* The files asked about together, put into the album together and written
 * into the list together */
#define GROUP 16
/* The files refused one after another that end a run: a full server refuses
 * every one, and each is sent whole before it says so */
#define REFUSED_ROW 3
/* A small reply, and a list of albums */
#define SMALL_MAX  (64L * 1024)
#define ALBUMS_MAX (4L * 1024 * 1024)
#define ALBUMS_N   1024
#ifndef ASK_S                  /* a check waits less */
#define ASK_S 30
#endif
/* What ends a sign-in is never cut short, so it is not waited for long */
#define END_S 8

/* Where a file's words wait for curl: /tmp, RAM on the device. A check has a
 * folder of its own, to see every one go. */
#ifndef IMMICHD_TMP
#define IMMICHD_TMP "/tmp"
#endif

#define K(name) IMMICHD_KEY_PREFIX name
#define BACK_N 8

static struct {
	/* The account, as the settings keep it */
	bool on;
	immichd_account acc;
	char keyid[IMM_ID_MAX], name[IMM_NAME_MAX], album[IMM_ID_MAX];
	bool backup, refused;
	immichd_show show;
	char (*chosen)[IMM_ID_MAX];
	int nchosen;
	/* The launcher's facts */
	char self[64];
	char folder[SYSTEMS][64], sysname[SYSTEMS][64];
	int nsys;
	bool way;                  /* the last tick had one to the server */
	char last_wifi[IMMICHD_WIFI_MAX];  /* the last Wi-Fi with a name */
	char net_asked[IMMICHD_NET_MAX];   /* the private network the player is asked about */
	immichd_facts f;
	bool in_game, ending;
	/* The backup */
	pthread_t th;
	bool th_on, due, again, take;
	bool first;                 /* the player said yes to the card that is in, and it has no list yet */
	bool running, closing;      /* a run is under way; the account is going, and none may begin */
	immup_list *list;
	immup_seen *seen;           /* what the server said of its files, and in which visit to a network */
	unsigned seen_way;
	bool hold, regone;          /* hold the list against it; send what is gone from it */
	unsigned held_way;          /* when a page last asked for that */
	long held_ms;
	bool one, one_here;         /* one picture to ask about, and that it is there */
	char one_path[256], one_file[1536], one_said[256];
	unsigned one_way;
	long one_ms;
	immichd_state st;
	int done, total;
	uint64_t *no;               /* files a server would not have, by a hash of their path, till Back Up Now */
	int nno;
	bool changed;               /* something the frame shows is new */
	/* A job of the player's */
	pthread_t job_th;
	bool job_on;
	immichd_job job;
	/* What a sign-in made, before it is kept */
	immichd_account got;
	char got_keyid[IMM_ID_MAX], got_name[IMM_NAME_MAX], got_version[24];
	int got_back;               /* its place in `back` */
	/* Keys on a server that no account here keeps, till that server says each
	 * is gone. In the settings too (back_save): the launcher's end, a network
	 * that goes and a cut of the power all come before that. */
	struct {
		immichd_account a;      /* no address: a free place. No key: one was asked for, and its answer never came */
		char id[IMM_ID_MAX];
		bool live;              /* a sign-in's of now, which sees to it itself */
		bool due;               /* asked about at the next chance */
	} back[BACK_N];
	bool backing;
	long photos;
	int to_send;                /* the card's files it does not have */
	imm_album *albums;
	int nalbums;                /* -1: not read */
	/* The search */
	pthread_t find_th;
	bool find_on, finding;
	unsigned found[IMMF_MAX];
	int nfound, find_port;
	bool shot;
} g = { .nalbums = -1, .show = IMMICHD_NONE };

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
#define LOCK() pthread_mutex_lock(&mu)
#define UNLOCK() pthread_mutex_unlock(&mu)

static void got_delete(void);
static bool key_delete(immichd_account *a, const char *id);
static void facts_locked(const immichd_facts *f);

/* Asked by a request ten times a second, from any thread */
static atomic_bool g_halt, g_cut, g_find_stop;
/* The screen is recorded or watched (immichd_stand_back), and whether this
 * thread is on the backup: only that waits for it */
static atomic_bool g_rec;
static _Thread_local bool my_backup;
/* The network the handheld is on is not the account's (immichd_away), and
 * whether that is the player's private one, which can go at any moment */
static atomic_bool g_away, g_by_mesh;
/* immichd_way_no */
static atomic_uint g_way_no = 1;
/* The way a backup's run began on: another is another network, where the
 * server is asked for again before the key goes */
static _Thread_local unsigned my_way;
static immichd_private g_net;

void immichd_private_network(const immichd_private *p) { g_net = *p; }

bool immichd_addr(const char *url, char *out, size_t n)
{
	char host[IMM_URL_MAX];
	struct in_addr in;

	if (n) *out = '\0';
	if (!imm_url_mesh(url, host, sizeof host)) return false;
	/* A name's is asked for again each time: it can change */
	if (inet_pton(AF_INET, host, &in) != 1) return g_net.named && g_net.named(host, out, n);
	return snprintf(out, n, "%s", host) < (int)n;
}

/* True but for a server that is reached inside the player's private network
 * alone, while that does not carry what is sent to it */
static bool carried(const char *url)
{
	char host[IMM_URL_MAX], addr[INET_ADDRSTRLEN];

	return !imm_url_mesh(url, host, sizeof host) ||
	       (immichd_addr(url, addr, sizeof addr) && g_net.carries && g_net.carries(addr));
}

/* The word of the private network it is on; "" for none */
static void net_word(char *out)
{
	if (!g_net.network || !g_net.network(out, IMMICHD_NET_MAX)) *out = '\0';
}

/* And what is sent to an account's own server: on another private network
 * than the account's, that address is not known to be it */
static bool reached(const immichd_account *a)
{
	char w[IMMICHD_NET_MAX];

	if (!imm_iface(a->url)) return true;
	net_word(w);
	return w[0] && !strcmp(w, a->net) && carried(a->url);
}

bool immichd_carried(const char *url) { return carried(url); }

static bool mesh_lost(void);
/* Each job has a number, and one is told to stop by its own: the next begins
 * at once, on a thread that waits for the one before it, so the frame never
 * waits for a server */
static atomic_uint g_job_no, g_job_stop_no;
static _Thread_local unsigned my_job;
/* When the launcher began to end, in ms; 0 for not */
static atomic_long g_end_at;

/* `g_cut`: this run ends (Back Up Screenshots off, the account gone) */
static bool halted(void *ctx)
{
	(void)ctx;
	return atomic_load(&g_halt) || atomic_load(&g_cut) || atomic_load(&g_away) || mesh_lost() ||
	       (my_backup && atomic_load(&g_rec)) ||
	       (my_way && my_way != atomic_load(&g_way_no));
}

static bool job_stopped(void *ctx)
{
	(void)ctx;
	return atomic_load(&g_halt) || atomic_load(&g_job_stop_no) >= my_job;
}

/* For what a job must not leave half done (a key it had made): nothing stops
 * it but the launcher's end, and that waits this long for it */
#define END_GRACE_MS 2500
static long mono_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static bool end_stopped(void *ctx)
{
	const long at = atomic_load(&g_end_at);

	(void)ctx;
	return at && mono_ms() - at > END_GRACE_MS;
}

static bool find_stopped(void *ctx)
{
	(void)ctx;
	return atomic_load(&g_halt) || atomic_load(&g_find_stop);
}

bool immichd_halted(void) { return atomic_load(&g_halt); }

static void halt_set(void)
{
	atomic_store(&g_halt, g.in_game || g.ending);
}

static void wipe(void *p, size_t n)
{
	volatile char *v = p;

	while (n--) *v++ = 0;
}

void immichd_wipe(void *p, size_t n) { wipe(p, n); }

/* ---- the settings ------------------------------------------------------- */

static void account_load(void)
{
	char v[32], show[16], *list;
	size_t cap = (size_t)IMMICHD_CHOSEN * IMM_ID_MAX + 1;

	db_get_str(db_dev(), K("url"), g.acc.url, sizeof g.acc.url, "");
	db_get_str(db_dev(), K("key"), g.acc.key, sizeof g.acc.key, "");
	if (!g.acc.url[0] || !g.acc.key[0]) return;
	db_get_str(db_dev(), K("user"), g.acc.user, sizeof g.acc.user, "");
	db_get_str(db_dev(), K("version"), v, sizeof v, "2.0.0");
	if (!imm_uuid(g.acc.user) || !imm_version_parse(v, &g.acc.v)) return;
	db_get_str(db_dev(), K("keyid"), g.keyid, sizeof g.keyid, "");
	db_get_str(db_dev(), K("name"), g.name, sizeof g.name, "");
	db_get_str(db_dev(), K("album"), g.album, sizeof g.album, "");
	db_get_str(db_dev(), K("wifi"), g.acc.wifi, sizeof g.acc.wifi, "");
	db_get_str(db_dev(), K("net"), g.acc.net, sizeof g.acc.net, "");
	g.backup = db_get_int(db_dev(), K("backup"), 1) != 0;
	g.refused = db_get_int(db_dev(), K("again"), 0) != 0;
	g.first = db_get_int(db_dev(), K("first"), 0) != 0;
	/* Nothing shows unless the player said so: a value of no kind is None */
	db_get_str(db_dev(), K("show"), show, sizeof show, "none");
	g.show = !strcmp(show, "all") ? IMMICHD_ALL : !strcmp(show, "some") ? IMMICHD_SOME : IMMICHD_NONE;
	free(g.chosen);
	g.nchosen = 0;
	if ((g.chosen = malloc((size_t)IMMICHD_CHOSEN * sizeof *g.chosen)) && (list = malloc(cap))) {
		db_get_str(db_dev(), K("albums"), list, cap, "");
		for (char *s = strtok(list, ","); s && g.nchosen < IMMICHD_CHOSEN; s = strtok(NULL, ","))
			if (imm_uuid(s)) snprintf(g.chosen[g.nchosen++], sizeof *g.chosen, "%s", s);
		free(list);
	}
	g.on = true;
}

/* The player's yes to what is on the card, kept until the card has its list:
 * the power can go between the two. Under `mu`. */
static void first_put(bool on)
{
	g.first = on;
	if (on) db_set_int(db_dev(), K("first"), 1);
	else db_del(db_dev(), K("first"));
}

/* A place of `back` as it is now, on the card before this is back. One row, so
 * a power-off leaves the whole of it or nothing; its name ends as the
 * account's key's does, which no dump and no log says (db.c's secret_key).
 * Under `mu`. */
static void back_save(int i)
{
	const immichd_account *a = &g.back[i].a;
	char key[32], v[sizeof *a + IMM_ID_MAX];
	bool ok, once;

	snprintf(key, sizeof key, "%s.%d.key", K("back"), i);
	once = db_begin_kept(db_dev());
	if (a->url[0]) {
		/* The Wi-Fi's name last: it may have any mark in it */
		snprintf(v, sizeof v, "%s\n%s\n%s\n%s\n%s\n%s", a->url, a->user, g.back[i].id, a->key, a->net, a->wifi);
		ok = db_set_str(db_dev(), key, v);
		wipe(v, sizeof v);
	} else {
		db_del(db_dev(), key);
		ok = true;
	}
	if (once) ok = db_commit_kept(db_dev(), ok);
	if (!a->url[0]) db_wipe_old(db_dev());
	if (!ok) fprintf(stderr, "immich: a key to be taken back could not be written down\n");
}

/* Under `mu` */
static void back_free(int i)
{
	wipe(&g.back[i], sizeof g.back[i]);
	back_save(i);
}

static void back_load(void)
{
	for (int i = 0; i < BACK_N; i++) {
		immichd_account *a = &g.back[i].a;
		char key[32], v[sizeof *a + IMM_ID_MAX], *at = v;
		struct { char *to; size_t n; } part[] = { { a->url, sizeof a->url }, { a->user, sizeof a->user }, { g.back[i].id, sizeof g.back[i].id },
		                                          { a->key, sizeof a->key }, { a->net, sizeof a->net } };

		snprintf(key, sizeof key, "%s.%d.key", K("back"), i);
		if (!db_get_str(db_dev(), key, v, sizeof v, "") || !v[0]) continue;
		for (size_t k = 0; k < sizeof part / sizeof *part; k++) {
			const char *w = strsep(&at, "\n");

			snprintf(part[k].to, part[k].n, "%s", w ? w : "");
		}
		snprintf(a->wifi, sizeof a->wifi, "%s", at ? at : "");
		wipe(v, sizeof v);
		g.back[i].live = false;
		g.back[i].due = true;
		/* The power went as it was kept (immichd_connect): it is the account's */
		if (g.on && !strcmp(a->key, g.acc.key)) back_free(i);
	}
}

/* A place for the key that `a` is about to be asked for */
static int back_new(const immichd_account *a)
{
	int i = 0;

	LOCK();
	while (i < BACK_N && g.back[i].a.url[0]) i++;
	/* Eight servers that never answered again: the first is let go of */
	if (i == BACK_N) {
		fprintf(stderr, "immich: too many keys wait to be taken back: the first is left on its server\n");
		i = 0;
	}
	wipe(&g.back[i], sizeof g.back[i]);
	g.back[i].a = *a;
	g.back[i].live = true;
	back_save(i);
	UNLOCK();
	return i;
}

/* The sign-in is over with it: gone from its server, or to be asked about at
 * the next network */
static void back_end(int i, bool gone)
{
	LOCK();
	g.back[i].live = false;
	if (gone) back_free(i);
	UNLOCK();
}

static void show_save(void)
{
	static const char *const WORD[] = { "all", "some", "none" };
	size_t cap = (size_t)g.nchosen * IMM_ID_MAX + 1, at = 0;
	char *list = malloc(cap);

	db_set_str(db_dev(), K("show"), WORD[g.show]);
	if (!list) return;
	*list = '\0';
	for (int i = 0; i < g.nchosen; i++) text_addf(list, cap, &at, "%s%s", i ? "," : "", g.chosen[i]);
	db_set_str(db_dev(), K("albums"), list);
	free(list);
}

static void show_put(immichd_show s, const char (*album)[IMM_ID_MAX], int n)
{
	g.show = s;
	if (s == IMMICHD_SOME) {
		if (!g.chosen) g.chosen = malloc((size_t)IMMICHD_CHOSEN * sizeof *g.chosen);
		g.nchosen = 0;
		for (int i = 0; g.chosen && i < n && i < IMMICHD_CHOSEN; i++) snprintf(g.chosen[g.nchosen++], sizeof *g.chosen, "%s", album[i]);
	}
	show_save();
}

/* What was asked and said of another account's files. Under `mu`. */
static void seen_drop(void)
{
	immup_seen_free(g.seen);
	g.seen = NULL;
	g.hold = g.regone = g.one = g.one_here = false;
}

static void account_drop(void)
{
	/* The key before all, and all at once: a power-off in between leaves
	 * the account, or nothing of it, and never a key with no address */
	static const char *const KEYS[] = { K("key"), K("url"), K("keyid"), K("user"), K("name"), K("version"), K("album"),
	                                    K("backup"), K("again"), K("show"), K("albums"), K("wifi"), K("net"), K("first") };
	const bool once = db_begin_kept(db_dev());

	for (size_t i = 0; i < sizeof KEYS / sizeof *KEYS; i++) db_del(db_dev(), KEYS[i]);
	if (once) db_commit_kept(db_dev(), true);
	db_wipe_old(db_dev());
	g.on = g.refused = g.first = false;
	wipe(&g.acc, sizeof g.acc);
	g.keyid[0] = g.name[0] = g.album[0] = '\0';
	g.nchosen = 0;
	g.show = IMMICHD_NONE;
	immup_free(g.list);
	g.list = NULL;
	seen_drop();
	g.st = IMMICHD_OFF;
	g.changed = true;
	atomic_store(&g_away, false);
	atomic_store(&g_by_mesh, false);
}

/* ---- a request ----------------------------------------------------------- */

/* What ends a request, and the private network that carries it going */
typedef struct {
	const immichd_account *to;
	bool (*stop)(void *ctx);
	void *ctx;
} way_on;

static bool way_cut(void *ctx)
{
	const way_on *w = ctx;

	return (w->stop && w->stop(w->ctx)) || !reached(w->to);
}

/* With a key or a session in `head`, or with none; `to` is where: its address,
 * and the private network that is on */
static bool ask(const immichd_account *to, const char *head, net_method m, const char *path, const char *json, long max, int secs,
                bool (*stop)(void *), void *ctx, net_reply *out)
{
	char full[IMM_URL_MAX + 256], addr[INET_ADDRSTRLEN];
	way_on w = { to, stop, ctx };
	net_req q = { .method = m, .url = full, .iface = imm_iface(to->url),
	              .addr = immichd_addr(to->url, addr, sizeof addr) ? addr : NULL, .header = { head, "Accept: application/json" }, .json = json,
	              .timeout_s = secs, .max = max, .stop = way_cut, .ctx = &w };

	/* Not begun at all, where it would be stopped */
	if (way_cut(&w)) {
		memset(out, 0, sizeof *out);
		out->exit = -1;
		out->stopped = true;
		return false;
	}
	snprintf(full, sizeof full, "%s/api%s", to->url, path);
	return net_request(&q, out);
}

bool immichd_ask(const immichd_account *a, net_method m, const char *path, const char *json, long max,
                 bool (*stop)(void *), void *ctx, net_reply *out)
{
	char head[IMM_KEY_MAX + 16];
	bool ok;

	snprintf(head, sizeof head, "x-api-key: %s", a->key);
	ok = ask(a, head, m, path, json, max, ASK_S, stop, ctx, out);
	wipe(head, sizeof head);
	return ok;
}

bool immichd_there(immichd_account *a, bool (*stop)(void *), void *ctx)
{
	imm_version v;
	net_reply r;
	bool ok;

	ok = ask(a, NULL, NET_GET, "/server/version", NULL, SMALL_MAX, 15, stop, ctx, &r) && r.body &&
	     imm_version_read(r.body, r.len, &v) && imm_version_ok(&v);
	free(r.body);
	if (!ok) return false;
	if (memcmp(&v, &a->v, sizeof v)) {
		char t[24];

		a->v = v;
		imm_version_text(&v, t, sizeof t);
		LOCK();
		if (g.on && !strcmp(g.acc.url, a->url)) {
			g.acc.v = v;
			db_set_str(db_dev(), K("version"), t);
		}
		UNLOCK();
	}
	return true;
}

/* Not where the account's server may be asked by itself. A network with no
 * name is never known to be the one it was signed in on. Under `mu`. */
static bool elsewhere_locked(const immichd_account *a)
{
	/* Inside the player's private network it is locked, whatever Wi-Fi that
	 * goes over */
	if (imm_iface(a->url)) return !reached(a);
	return imm_url_plain(a->url) && (!a->wifi[0] || strcmp(a->wifi, g.f.wifi));
}

static bool away_locked(void) { return elsewhere_locked(&g.acc); }

/* What a job outside the backup asks with, `ctx` the immichd_account it is
 * for, kept yet or not: a server with no lock hears no more of it once the
 * handheld is on another network than the one it was begun or signed in on.
 * A sign-in may be on one with no name; a kept account's home is never that
 * (away_locked), which is asked before this. One inside the private network
 * is cut with it instead (way_cut). */
static bool moved(void *ctx)
{
	const immichd_account *a = ctx;
	bool m;

	if (!reached(a)) return true;
	if (!imm_url_plain(a->url) || imm_iface(a->url)) return false;
	LOCK();
	m = strcmp(a->wifi, g.f.wifi) != 0;
	UNLOCK();
	return m;
}

static bool job_cut(void *ctx) { return job_stopped(NULL) || moved(ctx); }
static bool end_cut(void *ctx) { return end_stopped(NULL) || moved(ctx); }

/* After either of the two changed */
static void away_set(void)
{
	atomic_store(&g_by_mesh, g.on && imm_iface(g.acc.url));
	atomic_store(&g_away, g.on && away_locked());
}

/* The private network went since the last tick: asked by a run, never under
 * `mu` */
static bool mesh_lost(void)
{
	bool lost;

	if (!atomic_load(&g_by_mesh)) return false;
	LOCK();
	lost = g.on && away_locked();
	UNLOCK();
	return lost;
}

/* A way to the server now, that its key may go */
static bool way_locked(void)
{
	return g.f.network && !(g.on && away_locked());
}

bool immichd_account_now(immichd_account *a)
{
	bool on;

	LOCK();
	on = g.on && !g.refused && !away_locked();
	if (on) *a = g.acc;
	UNLOCK();
	return on;
}

/* A key to be taken back whose server may be asked where the handheld is: as
 * its account's would be. Under `mu`. */
static bool back_ready_locked(int i)
{
	const immichd_account *a = &g.back[i].a;

	return g.back[i].due && !g.back[i].live && a->key[0] && g.f.network && !elsewhere_locked(a);
}

static bool back_any_locked(void)
{
	if (g.in_game || g.ending) return false;
	for (int i = 0; i < BACK_N; i++)
		if (back_ready_locked(i)) return true;
	return false;
}

static void key_refused(void)
{
	LOCK();
	if (g.on && !g.refused) {
		g.refused = true;
		db_set_int(db_dev(), K("again"), 1);
		fprintf(stderr, "immich: the server does not know this handheld's key any more\n");
		g.changed = true;
	}
	UNLOCK();
}

immichd_key immichd_key_look(immichd_account *a, bool (*stop)(void *), void *ctx)
{
	net_reply r;
	int http, has;

	immichd_ask(a, NET_GET, "/api-keys/me", NULL, SMALL_MAX, stop, ctx, &r);
	http = r.http;
	has = r.body ? imm_key_rights(r.body, r.len) : -1;
	free(r.body);
	if (has > 0) return IMMICHD_KEY_GOOD;
	/* No to the key, and no to a question that needs none: that is not the
	 * server speaking, which answers anybody its version */
	if ((http == 401 && immichd_there(a, stop, ctx)) || has == 0) {
		key_refused();
		return IMMICHD_KEY_GONE;
	}
	return IMMICHD_KEY_UNKNOWN;
}

unsigned immichd_way_no(void) { return atomic_load(&g_way_no); }

bool immichd_network(void)
{
	bool n;

	LOCK();
	n = way_locked();
	UNLOCK();
	return n;
}

bool immichd_away(void)
{
	bool w;

	LOCK();
	w = g.on && g.f.network && away_locked();
	UNLOCK();
	return w;
}

bool immichd_by_mesh(void)
{
	bool m;

	LOCK();
	m = g.on && imm_iface(g.acc.url);
	UNLOCK();
	return m;
}

/* On a private network that carries the server's address, and is not the
 * account's */
static bool other_net_locked(void)
{
	char w[IMMICHD_NET_MAX];

	if (!g.on || !imm_iface(g.acc.url) || !carried(g.acc.url)) return false;
	net_word(w);
	return w[0] && strcmp(w, g.acc.net);
}

bool immichd_other_net(void)
{
	bool o;

	LOCK();
	o = g.f.network && other_net_locked();
	UNLOCK();
	return o;
}

bool immichd_net_ask(void)
{
	bool o;

	LOCK();
	o = g.f.network && other_net_locked();
	if (o) net_word(g.net_asked);
	else g.net_asked[0] = '\0';
	UNLOCK();
	return o;
}

bool immichd_net_yes(void)
{
	char w[IMMICHD_NET_MAX];
	immichd_facts f;
	bool ok;

	LOCK();
	net_word(w);
	ok = w[0] && !strcmp(w, g.net_asked) && other_net_locked();
	if (ok) {
		snprintf(g.acc.net, sizeof g.acc.net, "%s", w);
		db_set_str(db_dev(), K("net"), w);
		atomic_fetch_add(&g_way_no, 1);
		f = g.f;
		facts_locked(&f);
	}
	g.net_asked[0] = '\0';
	UNLOCK();
	return ok;
}

void immichd_home(char *out, size_t n)
{
	LOCK();
	snprintf(out, n, "%s", g.acc.wifi);
	UNLOCK();
}

void immichd_cache_dir(char *out, size_t n)
{
	snprintf(out, n, "%s/album/immich", P_USERDATA);
}

/* ---- the backup ----------------------------------------------------------- */

/* Now, as src/shotname.h keeps a time */
static long wall_now(void)
{
	const time_t t = time(NULL);
	struct tm tm;

	localtime_r(&t, &tm);
	return shot_secs(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
}

/* What the server said at `when` is said as now: on this visit to the
 * network, and not long ago. Under `mu`. */
#define FRESH_S 600
static bool fresh_locked(long when)
{
	const long now = wall_now();

	return when > IMMUP_S_TRASH && when <= now && now - when < FRESH_S && g.seen_way == atomic_load(&g_way_no) && way_locked();
}

/* What it said of one file: `word` as immup_seen_put's. Under `mu`. */
static void seen_put_locked(const char *sha, long word)
{
	if (!g.seen && !(g.seen = immup_seen_new(0))) return;
	immup_seen_put(g.seen, sha, word);
	if (word > IMMUP_S_TRASH) g.seen_way = my_way;
	g.changed = true;
}

static void seen_keep(const char *user)
{
	/* Only the worker changes it, and this is the worker */
	const immup_seen *s = g.seen;

	if (s && !immup_seen_write(P_CARD, user, s)) fprintf(stderr, "immich: the card would not have what the server said\n");
}

static uint64_t path_hash(const char *s)
{
	uint64_t h = 14695981039346656037ull;

	for (; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ull;
	return h;
}

static bool not_taken(const char *path)
{
	uint64_t h = path_hash(path);

	for (int i = 0; i < g.nno; i++)
		if (g.no[i] == h) return true;
	return false;
}

static void not_taken_add(const char *path)
{
	uint64_t *n = realloc(g.no, (size_t)(g.nno + 1) * sizeof *n);

	if (!n) return;
	g.no = n;
	g.no[g.nno++] = path_hash(path);
}

static void say(immichd_state st, int done, int total)
{
	LOCK();
	if (g.st != st || g.done != done || g.total != total) g.changed = true;
	g.st = st;
	g.done = done;
	g.total = total;
	UNLOCK();
}

/* "Super Metroid · Super Nintendo", what is said beside a file in Immich */
static void about(const char *path, char *out, size_t n)
{
	char folder[64], part[256], title[256];
	const char *sys = NULL;

	immup_takes(path, part, sizeof part, NULL);
	immup_folder(path, folder, sizeof folder);
	LOCK();
	for (int i = 0; i < g.nsys && !sys; i++)
		if (!strcmp(g.folder[i], folder[0] ? folder : "OpenBOR")) sys = g.sysname[i];
	UNLOCK();
	if (!strcmp(folder, SHOT_LAUNCHER_DIR)) {
		snprintf(out, n, "%s", SHOT_LAUNCHER_DIR);
		return;
	}
	lib_title(part, title, sizeof title);
	snprintf(out, n, "%s \xc2\xb7 %s", title, sys ? sys : folder[0] ? folder : "OpenBOR");
}

/* A wall clock's seconds since 1970, and its zone's minutes then */
static long long unix_of(long when, int *off_min)
{
	int y, mo, d, h, mi, s;
	struct tm tm;
	time_t t;

	memset(&tm, 0, sizeof tm);
	shot_parts(when, &y, &mo, &d, &h, &mi, &s);
	tm.tm_year = y - 1900;
	tm.tm_mon = mo - 1;
	tm.tm_mday = d;
	tm.tm_hour = h;
	tm.tm_min = mi;
	tm.tm_sec = s;
	tm.tm_isdst = -1;
	t = mktime(&tm);
	localtime_r(&t, &tm);
	*off_min = (int)(tm.tm_gmtoff / 60);
	return (long long)t;
}

/* The words beside a file, in a file of their own for curl to send */
static bool sidecar(const char *path, long when, int off_min, char *out, size_t n)
{
	static atomic_uint seq;
	char words[600], xmp[2048];
	bool ok;
	FILE *f;

	about(path, words, sizeof words);
	if (!imm_sidecar(words, when, off_min, xmp, sizeof xmp)) return false;
	snprintf(out, n, "%s/zyperos-immich-%ld-%u.xmp", IMMICHD_TMP, (long)getpid(), (unsigned)atomic_fetch_add(&seq, 1));
	unlink(out);
	if (!(f = fopen(out, "wx"))) return false;
	ok = fputs(xmp, f) >= 0;
	return fclose(f) == 0 && ok;
}

/* One file sent. 1 and its id; 0, the server would not have it; -1, no
 * answer, or told to stop; -2, the key is no key any more. */
static int send_one(const immichd_account *a, const immup_file *f, char *id)
{
	char path[1536], xmp[128], made[40], url[IMM_URL_MAX + 32], head[IMM_KEY_MAX + 16], sum[64], addr[INET_ADDRSTRLEN];
	const char *name = strrchr(f->path, '/') + 1, *dot = strrchr(name, '.');
	bool video = !strcasecmp(dot, ".mp4"), words;
	int n = 0, out = 0, off;
	net_part part[8];
	net_reply r;
	net_req q;
	way_on w = { a, halted, NULL };

	if (way_cut(&w)) return -1;
	snprintf(path, sizeof path, "%s/%s", P_CARD, f->path);
	imm_utc(unix_of(f->when, &off), made, sizeof made);
	/* The words first: a server names a form's files by its `filename`
	 * where it has read one, so there is none, and each file says its own */
	if ((words = sidecar(f->path, f->when, off, xmp, sizeof xmp)))
		part[n++] = (net_part){ .name = "sidecarData", .file = xmp, .as = "about.xmp", .type = "application/xml" };
	if (a->v.major < 3) {
		part[n++] = (net_part){ .name = "deviceAssetId", .value = f->path };
		part[n++] = (net_part){ .name = "deviceId", .value = "ZyperOS" };
	}
	part[n++] = (net_part){ .name = "fileCreatedAt", .value = made };
	part[n++] = (net_part){ .name = "fileModifiedAt", .value = made };
	part[n++] = (net_part){ .name = "assetData", .file = path, .as = name, .type = video ? "video/mp4" : "image/png" };
	snprintf(url, sizeof url, "%s/api/assets", a->url);
	snprintf(head, sizeof head, "x-api-key: %s", a->key);
	snprintf(sum, sizeof sum, "x-immich-checksum: %s", f->sha);
	q = (net_req){ .method = NET_POST, .url = url, .iface = imm_iface(a->url),
	               .addr = immichd_addr(a->url, addr, sizeof addr) ? addr : NULL, .header = { head, "Accept: application/json", sum }, .part = part,
	               .nparts = n, .max = SMALL_MAX, .stop = way_cut, .ctx = &w };
	net_request(&q, &r);
	wipe(head, sizeof head);
	if (words) unlink(xmp);
	if (r.body && imm_upload_read(r.body, r.len, id, IMM_ID_MAX)) out = 1;
	else if (r.http == 401 || r.http == 403) out = -2;
	/* Nothing answered, or something before the server that says it is not
	 * there or has too much to do: nothing about this file */
	else if (!r.http || r.http == 429 || (r.http >= 502 && r.http <= 504) || (r.http >= 300 && r.http < 400)) out = -1;
	free(r.body);
	return out;
}

/* The account's own album, found by its name or made. "" when the server would
 * not. One of the name that another person shares is theirs: a screenshot put
 * into it would be in front of them. */
static int album_id(const immichd_account *a, char *id)
{
	imm_album *all = malloc((size_t)ALBUMS_N * sizeof *all);
	char body[128];
	net_reply r = { 0 };
	int n = -1;

	*id = '\0';
	if (all && immichd_ask(a, NET_GET, "/albums", NULL, ALBUMS_MAX, halted, NULL, &r) && r.body) n = imm_albums_read(r.body, r.len, all, ALBUMS_N);
	free(r.body);
	for (int i = 0; i < n && !*id; i++)
		if (!strcmp(all[i].name, IMMICHD_ALBUM) && !strcasecmp(all[i].owner, a->user)) snprintf(id, IMM_ID_MAX, "%s", all[i].id);
	free(all);
	if (n < 0) return -1;
	if (!*id) {
		imm_album_body(IMMICHD_ALBUM, body, sizeof body);
		if (immichd_ask(a, NET_POST, "/albums", body, SMALL_MAX, halted, NULL, &r) && r.body) imm_album_read(r.body, r.len, id, IMM_ID_MAX);
		free(r.body);
	}
	if (!*id) return -1;
	LOCK();
	snprintf(g.album, sizeof g.album, "%s", id);
	db_set_str(db_dev(), K("album"), id);
	UNLOCK();
	return 0;
}

/* These pictures into the album. One that is there already is there. */
static bool into_album(const immichd_account *a, const char (*id)[IMM_ID_MAX], int n)
{
	char album[IMM_ID_MAX], body[GROUP * 40 + 32], path[96];
	bool known;

	if (!n) return true;
	LOCK();
	snprintf(album, sizeof album, "%s", g.album);
	UNLOCK();
	known = album[0] != '\0';
	if (!imm_ids_body(id, n, body, sizeof body)) return false;
	/* The one it was last put in, or, where that is gone, the one there is */
	for (int k = 0; k < 2; k++) {
		net_reply r;
		int http;

		if (!known && album_id(a, album) != 0) return false;
		snprintf(path, sizeof path, "/albums/%.36s/assets", album);
		immichd_ask(a, NET_PUT, path, body, SMALL_MAX * 4, halted, NULL, &r);
		http = r.http;
		free(r.body);
		if (http >= 200 && http <= 299) return true;
		if (!known || (http != 400 && http != 404)) return false;
		known = false;
	}
	return false;
}

/* A run's end, said */
typedef enum { RUN_ALL, RUN_STOPPED, RUN_NO_SERVER, RUN_SIGN_IN, RUN_CARD } run_end;

/* Which of these the server has, and which of those in its trash */
static run_end ask_has(immichd_account *a, const char (*sha)[41], int n, char *body, size_t cap, char (*has)[IMM_ID_MAX], bool *trash)
{
	net_reply r;
	bool ok;
	int http;

	imm_check_body(sha, n, body, cap);
	immichd_ask(a, NET_POST, "/assets/bulk-upload-check", body, SMALL_MAX, halted, NULL, &r);
	ok = r.body && imm_check_read(r.body, r.len, n, has, trash);
	http = r.http;
	free(r.body);
	if (ok) return RUN_ALL;
	if (halted(NULL)) return RUN_STOPPED;
	if ((http == 401 || http == 403) && immichd_key_look(a, halted, NULL) == IMMICHD_KEY_GONE) return RUN_SIGN_IN;
	return halted(NULL) ? RUN_STOPPED : RUN_NO_SERVER;
}

/* The one picture a question is about to be asked about. Between two files of
 * a run, or by itself. */
static void one_look(void)
{
	char path[256], file[1536], body[128], sha[1][41], has[1][IMM_ID_MAX];
	immichd_account a;
	char at_home[1536];
	bool trash[1], can;

	LOCK();
	can = g.one && g.on && !g.closing && !g.refused && g.f.network && !away_locked();
	g.one = false;
	snprintf(path, sizeof path, "%s", g.one_path);
	snprintf(file, sizeof file, "%s", g.one_file);
	a = g.acc;
	UNLOCK();
	if (can && immup_sha_of(P_CARD, a.user, path, file, sha[0]) && immichd_there(&a, halted, NULL) &&
	    ask_has(&a, (const char (*)[41])sha, 1, body, sizeof body, has, trash) == RUN_ALL) {
		snprintf(at_home, sizeof at_home, "%s/%s", P_CARD, path);
		LOCK();
		/* One in Recently Deleted is not of those the page counts */
		if (!strcmp(at_home, file)) seen_put_locked(sha[0], !has[0][0] ? IMMUP_S_GONE : trash[0] ? IMMUP_S_TRASH : wall_now());
		snprintf(g.one_said, sizeof g.one_said, "%s", path);
		g.one_here = has[0][0] && !trash[0];
		g.one_way = my_way;
		g.one_ms = mono_ms();
		UNLOCK();
	}
	wipe(&a, sizeof a);
}

static void one_turn(void)
{
	bool one;

	LOCK();
	one = g.one;
	UNLOCK();
	if (one) one_look();
}

/* The card's list held against the server, HELD files at a time */
#define HELD 64
static run_end hold_list(immichd_account *a)
{
	immup_seen *s = immup_seen_new(wall_now());
	immup_file *f = NULL;
	const int n = immup_held(P_CARD, a->user, &f);
	char (*sha)[41] = malloc(HELD * sizeof *sha), (*has)[IMM_ID_MAX] = malloc(HELD * sizeof *has);
	char *body = malloc(HELD * 80 + 32);
	run_end end = s && n >= 0 && sha && has && body ? RUN_ALL : RUN_CARD;
	int gone = 0, trashed;

	for (int at = 0; at < n && end == RUN_ALL; at += HELD) {
		const int m = n - at < HELD ? n - at : HELD;
		bool trash[HELD];

		one_turn();
		for (int i = 0; i < m; i++) memcpy(sha[i], f[at + i].sha, 41);
		end = ask_has(a, (const char (*)[41])sha, m, body, HELD * 80 + 32, has, trash);
		for (int i = 0; i < m && end == RUN_ALL; i++)
			if (!has[i][0] || trash[i]) immup_seen_put(s, sha[i], has[i][0] ? IMMUP_S_TRASH : IMMUP_S_GONE);
	}
	free(sha);
	free(has);
	free(body);
	free(f);
	if (end != RUN_ALL) { immup_seen_free(s); return end; }
	gone = immup_seen_missing(s, &trashed);
	LOCK();
	immup_seen_free(g.seen);
	g.seen = s;
	g.seen_way = my_way;
	g.changed = true;
	UNLOCK();
	if (gone) fprintf(stderr, "immich: %d of %d files are not there any more, %d of them in its trash\n", gone, n, trashed);
	seen_keep(a->user);
	return RUN_ALL;
}

/* The files that wait, sent: how many went, and how many still wait */
static run_end send_all(immichd_account *a, immup_file *f, int n, int *left, int *sent)
{
	int row = 0, done = 0;

	*left = n;
	*sent = 0;
	for (int at = 0; at < n; at += GROUP) {
		int m = n - at < GROUP ? n - at : GROUP, nid = 0, nline = 0, nask = 0;
		char has[GROUP][IMM_ID_MAX], ids[GROUP][IMM_ID_MAX], sha[GROUP][41], body[GROUP * 80 + 32];
		bool trash[GROUP];
		immup_file line[GROUP];
		int who[GROUP];
		run_end end = RUN_ALL;

		for (int i = 0; i < m; i++) {
			immup_file *x = &f[at + i];
			char path[1536];
			bool same;

			snprintf(path, sizeof path, "%s/%s", P_CARD, x->path);
			x->sha[0] = '\0';
			if (!immup_sha(path, x->sha, halted, NULL)) {
				/* Deleted since it was listed, or not to be read */
				if (halted(NULL)) return RUN_STOPPED;
				x->sha[0] = '\0';
				(*left)--;
				if (access(path, F_OK) == 0) {
					LOCK();
					not_taken_add(x->path);
					UNLOCK();
				}
				continue;
			}
			LOCK();
			same = immup_has_sha(g.list, x->sha);
			UNLOCK();
			/* The same picture under another name (a renamed game's):
			 * there already */
			if (same) {
				line[nline++] = *x;
				LOCK();
				immup_note(g.list, x);
				UNLOCK();
				(*left)--;
			} else {
				who[nask] = i;
				memcpy(sha[nask++], x->sha, 41);
			}
		}
		if (nask && (end = ask_has(a, (const char (*)[41])sha, nask, body, sizeof body, has, trash)) != RUN_ALL) return end;
		for (int i = 0; i < nask && end == RUN_ALL; i++) {
			immup_file *x = &f[at + who[i]];
			int k = has[i][0] ? 1 : send_one(a, x, has[i]);

			one_turn();
			/* Refused with a key the server knows: something before it
			 * would not have this file */
			if (k == -2) {
				const immichd_key key = immichd_key_look(a, halted, NULL);

				k = key == IMMICHD_KEY_GONE ? -2 : key == IMMICHD_KEY_GOOD ? 0 : -1;
			}
			if (k == 1) {
				/* One in its trash was deleted there: that is no copy, and
				 * the server takes no second one. Its line keeps it from
				 * being sent when the trash is emptied. */
				if (!trash[i]) memcpy(ids[nid++], has[i], IMM_ID_MAX);
				line[nline++] = *x;
				LOCK();
				immup_note(g.list, x);
				seen_put_locked(x->sha, trash[i] ? IMMUP_S_TRASH : wall_now());
				UNLOCK();
				row = 0;
				(*left)--;
				(*sent)++;
			} else if (k == 0) {
				LOCK();
				not_taken_add(x->path);
				UNLOCK();
				(*left)--;
				/* It refuses one after another: it is full, or takes
				 * nothing, and the rest would fare the same */
				if (++row == REFUSED_ROW) end = RUN_STOPPED;
			} else {
				end = halted(NULL) ? RUN_STOPPED : k == -2 ? RUN_SIGN_IN : RUN_NO_SERVER;
			}
			done++;
			if (end == RUN_ALL) say(IMMICHD_BUSY, done, n);
		}
		/* Their lines only once they are in the album: a run that ends
		 * before it finds them again by their SHA-1 */
		if (nid && !into_album(a, ids, nid)) return halted(NULL) ? RUN_STOPPED : RUN_NO_SERVER;
		if (!immup_add(P_CARD, line, nline)) return RUN_CARD;
		if (row == REFUSED_ROW) {
			LOCK();
			for (int i = at; i < n; i++)
				if (!immup_has(g.list, f[i].path) && !not_taken(f[i].path)) not_taken_add(f[i].path);
			UNLOCK();
			fprintf(stderr, "immich: the server refused %d files in a row, the rest are left\n", REFUSED_ROW);
			return RUN_ALL;
		}
		if (end != RUN_ALL) return end;
	}
	return RUN_ALL;
}

/* One look at the card, and a run where it can be */
static void run(void)
{
	immichd_account a;
	immup_file *f = NULL;
	immup_list *l;
	immup_whose whose;
	immichd_facts facts;
	int n, all, keep = 0, left, refused = 0, sent = 0;
	bool asks;
	bool take, first, again, known, away, hold, regone;
	run_end end = RUN_ALL;
	immup_seen *seen;

	LOCK();
	a = g.acc;
	take = g.take;
	first = g.first;
	again = g.again;
	hold = g.hold;
	regone = g.regone;
	g.take = g.again = g.hold = false;
	if (again || regone) g.nno = 0;
	UNLOCK();
	whose = immup_read(P_CARD, a.user, &l);
	if (!l) return;
	if (whose == IMMUP_OTHER && take) whose = IMMUP_NEW;
	/* What the server said, as the card kept it: another card has its own */
	seen = whose == IMMUP_OURS ? immup_seen_read(P_CARD, a.user) : NULL;
	if (regone) immup_forget_gone(l, seen);
	all = whose == IMMUP_UNREAD ? -1 : immup_waiting(P_CARD, l, &f);
	/* A card with no list and pictures on it, which nobody was asked about: a
	 * friend's, or a second one of the player's. One with none on it has
	 * nothing to ask about, and what is made on it from now on goes. */
	asks = whose == IMMUP_NEW && all > 0 && !take && !first;
	if (all < 0 || (whose == IMMUP_NEW && !asks && !immup_begin(P_CARD, a.user, a.url))) {
		immup_free(l);
		immup_seen_free(seen);
		free(f);
		say(IMMICHD_CARD, 0, 0);
		return;
	}
	LOCK();
	immup_free(g.list);
	/* Another account's card has no list here, nor one that asks first:
	 * nothing on it is ours to mark as waiting */
	g.list = whose == IMMUP_OTHER || asks ? NULL : l;
	immup_seen_free(g.seen);
	g.seen = seen;
	/* The yes was for this card, whoever's list it has, and not for the next */
	if (first) first_put(false);
	facts = g.f;
	away = away_locked();
	known = !g.refused;
	for (int i = 0; i < all; i++) {
		if (not_taken(f[i].path)) refused++;
		else f[keep++] = f[i];
	}
	g.changed = true;
	UNLOCK();
	n = keep;
	if (whose == IMMUP_OTHER || asks) {
		immup_free(l);
		free(f);
		say(asks ? IMMICHD_NEW_CARD : IMMICHD_OTHER_CARD, 0, all);
		return;
	}
	my_way = atomic_load(&g_way_no);
	if (!known) say(IMMICHD_SIGN_IN, 0, n);
	else if (n <= 0) {
		say(refused ? IMMICHD_NOT_TAKEN : IMMICHD_DONE, 0, refused);
		LOCK();
		g.regone = false;
		UNLOCK();
		if (hold && facts.network && !away && !(facts.battery >= 0 && facts.battery < IMMICHD_LOW && !facts.charging)) {
			end = immichd_there(&a, halted, NULL) ? hold_list(&a) : halted(NULL) ? RUN_STOPPED : RUN_NO_SERVER;
			if (end == RUN_SIGN_IN) say(IMMICHD_SIGN_IN, 0, 0);
		}
	} else if (!facts.network) say(IMMICHD_NO_NETWORK, 0, n);
	else if (away) say(IMMICHD_AWAY, 0, n);
	else if (facts.battery >= 0 && facts.battery < IMMICHD_LOW && !facts.charging) say(IMMICHD_BATTERY, 0, n);
	else {
		say(IMMICHD_BUSY, 0, n);
		left = n;
		if (!immichd_there(&a, halted, NULL)) end = halted(NULL) ? RUN_STOPPED : RUN_NO_SERVER;
		else end = send_all(&a, f, n, &left, &sent);
		if (sent) seen_keep(a.user);
		LOCK();
		if (end == RUN_ALL) g.regone = false;
		/* Stopped for a game, or as it ends: what waits goes on after */
		if (end == RUN_STOPPED && !atomic_load(&g_cut)) g.due = true;
		refused = g.nno;
		UNLOCK();
		fprintf(stderr, "immich: %d of %d files backed up%s\n", sent, n,
		        end == RUN_STOPPED ? ", stopped" : end == RUN_NO_SERVER ? ", the server did not answer"
		        : end == RUN_SIGN_IN ? ", the key was refused" : end == RUN_CARD ? ", the card would not have the list" : "");
		say(end == RUN_SIGN_IN ? IMMICHD_SIGN_IN : end == RUN_CARD ? IMMICHD_CARD : end == RUN_NO_SERVER ? IMMICHD_NO_SERVER
		    : end == RUN_STOPPED ? IMMICHD_BUSY : refused ? IMMICHD_NOT_TAKEN : IMMICHD_DONE,
		    0, end == RUN_ALL ? refused : left);
		if (end == RUN_ALL && hold && (end = hold_list(&a)) == RUN_SIGN_IN) say(IMMICHD_SIGN_IN, 0, 0);
	}
	/* Held against it once the game is over, or the next time a page asks */
	if (hold && end == RUN_STOPPED && !atomic_load(&g_cut)) {
		LOCK();
		g.hold = g.due = true;
		UNLOCK();
	}
	free(f);
	wipe(&a, sizeof a);
}

static bool back_cut(void *ctx) { return atomic_load(&g_halt) || moved(ctx); }

/* The keys to be taken back, each asked about once on a visit to a network.
 * Under `mu`, which it lets go of while a server is asked. */
static void back_take(void)
{
	for (int i = 0; i < BACK_N && !g.ending; i++) {
		immichd_account a;
		char id[IMM_ID_MAX];
		bool gone;

		if (g.in_game || !back_ready_locked(i)) continue;
		a = g.back[i].a;
		snprintf(id, sizeof id, "%s", g.back[i].id);
		g.back[i].due = false;
		UNLOCK();
		gone = immichd_there(&a, back_cut, &a) && key_delete(&a, id);
		fprintf(stderr, gone ? "immich: a key left on its server is gone from it\n" : "immich: a key left on its server could not be taken back yet\n");
		wipe(&a, sizeof a);
		LOCK();
		if (gone && !strcmp(g.back[i].id, id)) back_free(i);
		else if (!gone && atomic_load(&g_halt)) g.back[i].due = true;
	}
}

static void *worker(void *arg)
{
	(void)arg;
	LOCK();
	while (!g.ending) {
		if (back_any_locked()) {
			g.backing = true;
			back_take();
			g.backing = false;
			continue;
		}
		if (g.due && g.on && g.backup && !g.in_game && !atomic_load(&g_rec)) {
			g.due = false;
			g.running = true;
			UNLOCK();
			my_backup = true;
			run();
			my_backup = false;
			LOCK();
			g.running = false;
			pthread_cond_broadcast(&cv);
			continue;
		}
		if (g.one && g.on && !g.in_game && !g.closing) {
			g.running = true;
			UNLOCK();
			my_way = atomic_load(&g_way_no);
			one_look();
			LOCK();
			g.running = false;
			pthread_cond_broadcast(&cv);
			continue;
		}
		pthread_cond_wait(&cv, &mu);
	}
	UNLOCK();
	return NULL;
}

/* The run there is, ended and waited for, and none begun until `closing` is
 * false again: the account is about to be another, or none. Under `mu`. */
static void run_close_locked(void)
{
	g.closing = true;
	g.due = false;
	atomic_store(&g_cut, true);
	while (g.running) pthread_cond_wait(&cv, &mu);
}

/* The thread, at its first need, told. Under `mu`. */
static void worker_locked(void)
{
	if (!g.th_on) {
		if (pthread_create(&g.th, NULL, worker, NULL) == 0) g.th_on = true;
		else fprintf(stderr, "immich: no thread for the backup\n");
	}
	pthread_cond_broadcast(&cv);
}

/* A look asked for. Under `mu`. */
static void look_locked(void)
{
	if (g.shot || !g.on || !g.backup || g.ending || g.closing) return;
	g.due = true;
	atomic_store(&g_cut, false);
	worker_locked();
}

void immichd_stand_back(bool on)
{
	if (atomic_load(&g_rec) == on) return;
	LOCK();
	atomic_store(&g_rec, on);
	g.changed = true;
	if (!on) look_locked();
	UNLOCK();
}

void immichd_look(void)
{
	LOCK();
	look_locked();
	UNLOCK();
}

void immichd_hold(bool opened)
{
	const long now = mono_ms();

	LOCK();
	if (g.on && g.backup && (opened || g.held_way != atomic_load(&g_way_no) || now - g.held_ms >= FRESH_S * 1000L)) {
		g.held_ms = now;
		g.held_way = atomic_load(&g_way_no);
		g.hold = true;
		look_locked();
	}
	UNLOCK();
}

int immichd_gone(int *trash)
{
	int n;

	LOCK();
	n = immup_seen_missing(g.seen, trash);
	UNLOCK();
	return n;
}

void immichd_send_gone(void)
{
	LOCK();
	g.regone = true;
	look_locked();
	UNLOCK();
}

long immichd_seen_when(void)
{
	long t;

	LOCK();
	t = immup_seen_when(g.seen);
	UNLOCK();
	return t;
}

void immichd_seek(const char *path, const char *file)
{
	LOCK();
	if (g.on && !g.shot && !g.ending && !g.closing && immup_takes(path, NULL, 0, NULL)) {
		snprintf(g.one_path, sizeof g.one_path, "%s", path);
		snprintf(g.one_file, sizeof g.one_file, "%s", file);
		g.one = true;
		/* A run that ended has left its cut standing, with the backup off */
		if (!g.running) atomic_store(&g_cut, false);
		worker_locked();
	}
	UNLOCK();
}

bool immichd_stays(const char *path)
{
	bool yes;

	LOCK();
	yes = g.on && g.one_here && !strcmp(g.one_said, path) && g.one_way == atomic_load(&g_way_no) && mono_ms() - g.one_ms < 60000 && way_locked();
	UNLOCK();
	return yes;
}

void immichd_now(void)
{
	LOCK();
	g.again = true;
	look_locked();
	UNLOCK();
}

void immichd_take_card(void)
{
	LOCK();
	g.take = true;
	look_locked();
	UNLOCK();
}

bool immichd_backup(void)
{
	return g.on && g.backup;
}

void immichd_set_backup(bool on)
{
	LOCK();
	g.backup = on;
	db_set_int(db_dev(), K("backup"), on);
	if (on) {
		first_put(true);
		look_locked();
	} else {
		atomic_store(&g_cut, true);
		g.due = false;
		g.st = IMMICHD_OFF;
	}
	g.changed = true;
	UNLOCK();
}

/* The screen is recorded or shared, and only that keeps the files: a run it
 * cut, or files that waited for something else which is here now. Under `mu`. */
static bool screen_holds_locked(immichd_state s)
{
	if (!atomic_load(&g_rec)) return false;
	if (s == IMMICHD_BUSY) return true;
	if (s != IMMICHD_NO_NETWORK && s != IMMICHD_AWAY && s != IMMICHD_NO_SERVER && s != IMMICHD_BATTERY) return false;
	/* A look that is owed is one that found nothing else in its way (look_locked) */
	return g.due && g.f.network && !away_locked() && (g.f.battery < 0 || g.f.battery >= IMMICHD_LOW || g.f.charging);
}

immichd_state immichd_status(int *done, int *total)
{
	immichd_state s;

	LOCK();
	/* The key gone is said with the backup off too: the photos need it */
	s = !g.on ? IMMICHD_OFF : g.refused ? IMMICHD_SIGN_IN : !g.backup ? IMMICHD_OFF : g.st;
	/* Why it waits is as the network is now */
	if (s == IMMICHD_NO_SERVER || s == IMMICHD_NO_NETWORK || s == IMMICHD_AWAY) {
		if (!g.f.network) s = IMMICHD_NO_NETWORK;
		else if (!g.shot && away_locked()) s = other_net_locked() ? IMMICHD_OTHER_NET : IMMICHD_AWAY;
	}
	*done = g.done;
	*total = g.total;
	if (screen_holds_locked(s)) {
		/* The last few can be sent and not in the album yet, so they wait too */
		if (s == IMMICHD_BUSY) *total = g.total > g.done ? g.total - g.done : 1;
		*done = 0;
		s = IMMICHD_SCREEN;
	}
	/* Nothing waits: what the server said of what went is another matter */
	if (s == IMMICHD_DONE && !g.shot) {
		int trash;

		if ((*total = immup_seen_missing(g.seen, &trash)) > 0) s = IMMICHD_GONE;
		else if (!g.list || !immup_empty(g.list)) s = fresh_locked(immup_seen_when(g.seen)) ? IMMICHD_DONE : immup_seen_when(g.seen) ? IMMICHD_SEEN : IMMICHD_UNSEEN;
	}
	UNLOCK();
	return s;
}

immichd_at immichd_where(const char *path, long *when)
{
	immichd_at at = IMMICHD_AT_UNKNOWN;
	long made = 0, seen;

	*when = 0;
	if (!g.on || !g.backup) return at;
	LOCK();
	/* A shot's card has no list: each picture is as the state has it */
	if (g.shot && !g.list) {
		if (!immup_takes(path, NULL, 0, NULL)) at = IMMICHD_AT_UNKNOWN;
		else if (g.st == IMMICHD_DONE) at = IMMICHD_AT_THERE;
		else if (g.st == IMMICHD_GONE) at = IMMICHD_AT_GONE;
		else if (g.st == IMMICHD_SEEN) at = IMMICHD_AT_SEEN, *when = immup_seen_when(g.seen);
	} else if (g.list && immup_takes(path, NULL, 0, &made)) {
		if (!immup_has(g.list, path)) at = IMMICHD_AT_WAITS;
		else if ((seen = immup_seen_path(g.seen, g.list, path)) < 0) at = IMMICHD_AT_GONE;
		/* Seen there before it was made: it went there in a run that was
		 * cut, and nobody has looked since */
		else if (seen && seen >= made) {
			*when = seen;
			at = fresh_locked(seen) ? IMMICHD_AT_THERE : IMMICHD_AT_SEEN;
		}
	}
	UNLOCK();
	return at;
}

bool immichd_waits(const char *path)
{
	long when;

	return immichd_where(path, &when) == IMMICHD_AT_WAITS;
}

bool immichd_moving(int *pct)
{
	bool b;

	if (!g.on) return false;
	LOCK();
	b = g.backup && g.st == IMMICHD_BUSY && !g.in_game && !atomic_load(&g_rec);      /* it waits for these */
	*pct = b && g.total > 0 ? g.done * 100 / g.total : 0;
	UNLOCK();
	return b;
}

/* ---- the launcher's side ---------------------------------------------------- */

void immichd_load(void)
{
	LOCK();
	account_load();
	back_load();
	/* What waits is known once the card is looked at: at the first network,
	 * or as Album opens: nothing is said of it before */
	g.st = IMMICHD_UNSEEN;
	UNLOCK();
}

void immichd_init(const char *self, const immichd_system *sys, int n)
{
	LOCK();
	snprintf(g.self, sizeof g.self, "%s", self && *self ? self : "handheld");
	g.nsys = 0;
	for (int i = 0; i < n && g.nsys < SYSTEMS; i++) {
		snprintf(g.folder[g.nsys], sizeof *g.folder, "%s", sys[i].folder);
		snprintf(g.sysname[g.nsys++], sizeof *g.sysname, "%s", sys[i].name);
	}
	g.f.battery = -1;
	UNLOCK();
}

/* Where the handheld is now. The account's own network again after another's
 * is news of what waits, and so is the private one, which comes and goes
 * between two of these with no fact changed. */
static void facts_locked(const immichd_facts *f)
{
	const bool was = g.way, net = g.f.network;

	g.f = *f;
	/* A game's end forgets the name till the next look, which is no other
	 * network when it is the same */
	if ((g.f.network && !net) || (g.f.wifi[0] && strcmp(g.f.wifi, g.last_wifi))) {
		atomic_fetch_add(&g_way_no, 1);
		for (int i = 0; i < BACK_N; i++) g.back[i].due = true;
	}
	if (g.f.wifi[0]) snprintf(g.last_wifi, sizeof g.last_wifi, "%s", g.f.wifi);
	away_set();
	g.way = way_locked();
	if (was != g.way) g.changed = true;
	if (back_any_locked()) worker_locked();
	if (g.way && (!was || (g.st == IMMICHD_AWAY && !g.running))) look_locked();
}

void immichd_wifi(const char *name)
{
	immichd_facts f;

	LOCK();
	f = g.f;
	snprintf(f.wifi, sizeof f.wifi, "%s", name);
	if (!g.shot && strcmp(f.wifi, g.f.wifi)) facts_locked(&f);
	UNLOCK();
}

bool immichd_tick(const immichd_facts *f, bool home)
{
	bool redraw, came;

	if (g.shot) return false;
	LOCK();
	/* On the shelf's own pass no game runs, however the last one ended; a
	 * menu over a paused game ticks too */
	if (home && g.in_game) {
		g.in_game = false;
		halt_set();
		look_locked();
	}
	/* A network is news of what waits */
	came = f->network && !g.f.network;
	/* A charger put in, or a battery over the line, where one waited for it */
	if (g.st == IMMICHD_BATTERY && (f->charging || f->battery >= IMMICHD_LOW)) came = true;
	facts_locked(f);
	if (came) look_locked();
	redraw = g.changed;
	g.changed = false;
	UNLOCK();
	return redraw;
}

void immichd_game_begin(void)
{
	LOCK();
	g.in_game = true;
	halt_set();
	UNLOCK();
}

void immichd_game_end(void)
{
	LOCK();
	if (g.in_game) {
		g.in_game = false;
		halt_set();
		/* A game can end somewhere else than it began: not known to be
		 * home before the next look at the Wi-Fi (immichd_tick) */
		g.f.wifi[0] = '\0';
		away_set();
		look_locked();
	}
	UNLOCK();
}

void immichd_quit(void)
{
	bool th, job, find;

	LOCK();
	atomic_store(&g_end_at, mono_ms());
	g.ending = true;
	halt_set();
	th = g.th_on;
	job = g.job_on;
	find = g.find_on;
	g.th_on = g.job_on = g.find_on = false;
	pthread_cond_broadcast(&cv);
	UNLOCK();
	if (th) pthread_join(g.th, NULL);
	if (job) pthread_join(g.job_th, NULL);
	if (find) pthread_join(g.find_th, NULL);
	/* A sign-in done and not kept as the launcher ends */
	got_delete();
}

/* ---- the account ------------------------------------------------------------ */

bool immichd_on(void) { return g.on; }

void immichd_name(char *out, size_t n)
{
	LOCK();
	snprintf(out, n, "%s", g.name);
	UNLOCK();
}

void immichd_url(char *out, size_t n)
{
	LOCK();
	snprintf(out, n, "%s", g.acc.url);
	UNLOCK();
}

void immichd_key_name(char *out, size_t n)
{
	snprintf(out, n, "ZyperOS, %s", g.self);
}

immichd_show immichd_shows(void)
{
	return g.on ? g.show : IMMICHD_NONE;
}

bool immichd_chosen(const char *album)
{
	bool in = false;

	LOCK();
	for (int i = 0; i < g.nchosen && !in; i++) in = !strcmp(g.chosen[i], album);
	UNLOCK();
	return in;
}

int immichd_nchosen(void) { return g.nchosen; }

void immichd_set_shows(immichd_show s, const char (*album)[IMM_ID_MAX], int n)
{
	LOCK();
	if (g.on) show_put(s, album, n);
	else g.show = s;
	g.changed = true;
	UNLOCK();
}

/* ---- the search ------------------------------------------------------------- */

static void one_found(void *ctx, unsigned ip)
{
	(void)ctx;
	LOCK();
	if (g.nfound < IMMF_MAX) g.found[g.nfound++] = ip;
	g.changed = true;
	UNLOCK();
}

static void *finder(void *arg)
{
	unsigned own[8];
	immf_where w = { own, net_addresses(own, 8), g_net.devices, g_net.carries, NULL };
	immf_count c;
	int port = IMM_PORT, k;

	(void)arg;
#ifdef ZYPEROS_DESK
	/* tools/immich-walk-check.py: this computer's own loopback, and the
	 * stand-in's port on it */
	if (getenv("ZYPEROS_DESK_IMMICH_PORT")) {
		own[0] = 0x7f000002u;
		w.nown = 1;
		w.devices = NULL;
		port = atoi(getenv("ZYPEROS_DESK_IMMICH_PORT"));
	}
#endif
	LOCK();
	g.find_port = port;
	UNLOCK();
	immf_look(&w, port, one_found, find_stopped, NULL, &c);
	LOCK();
	k = g.nfound;
	g.finding = false;
	g.changed = true;
	UNLOCK();
	fprintf(stderr, "immich: %d servers found; at home %d addresses asked, %d refused, %d connected, %d greeted\n",
	        k, c.home.asked, c.home.refused, c.home.connected, c.home.greeted);
	if (c.on)
		fprintf(stderr, "immich: private network: %d devices known, %d asked, %d refused, %d connected, %d greeted\n",
		        c.known, c.inside.asked, c.inside.refused, c.inside.connected, c.inside.greeted);
	return NULL;
}

static void find_end(void)
{
	pthread_t t;
	bool on;

	LOCK();
	on = g.find_on;
	t = g.find_th;
	g.find_on = false;
	UNLOCK();
	if (!on) return;
	atomic_store(&g_find_stop, true);
	pthread_join(t, NULL);
	atomic_store(&g_find_stop, false);
}

void immichd_find(void)
{
	if (g.shot) return;
	find_end();
	LOCK();
	g.nfound = 0;
	g.finding = g.find_on = pthread_create(&g.find_th, NULL, finder, NULL) == 0;
	UNLOCK();
}

int immichd_found(char (*url)[IMM_URL_MAX], int max, bool *looking)
{
	int n = 0;

	LOCK();
	*looking = g.finding;
	for (int i = 0; i < g.nfound && n < max; i++) {
		struct in_addr in = { .s_addr = htonl(g.found[i]) };
		char ip[INET_ADDRSTRLEN];

		inet_ntop(AF_INET, &in, ip, sizeof ip);
		snprintf(url[n++], IMM_URL_MAX, "http://%s:%d", ip, g.find_port);
	}
	UNLOCK();
	return n;
}

/* ---- the jobs ----------------------------------------------------------------- */

typedef struct {
	unsigned no;
	pthread_t before;          /* the job there was, waited for here */
	bool has_before;
	void (*fn)(void *);
	char url[IMM_URL_MAX], email[256], password[256];
	char wifi[IMMICHD_WIFI_MAX], net[IMMICHD_NET_MAX];
	char id[IMM_ID_MAX];
} job_arg;

/* A job that another took the place of says nothing */
static bool job_old_locked(void)
{
	return my_job && my_job != atomic_load(&g_job_no);
}

static void job_say(immichd_job j)
{
	LOCK();
	if (!job_old_locked()) {
		g.job = j;
		g.changed = true;
	}
	UNLOCK();
}

static void *job_thread(void *arg)
{
	job_arg *a = arg;

	my_job = a->no;
	if (a->has_before) pthread_join(a->before, NULL);
	a->fn(a);
	wipe(a, sizeof *a);
	free(a);
	return NULL;
}

static void job_start(job_arg *a)
{
	pthread_t t;

	if (!a) { job_say(IMMICHD_J_REFUSED); return; }
	LOCK();
	atomic_store(&g_job_stop_no, atomic_load(&g_job_no));
	a->no = atomic_fetch_add(&g_job_no, 1) + 1;
	a->before = g.job_th;
	a->has_before = g.job_on;
	g.job = IMMICHD_J_WORKING;
	if (pthread_create(&t, NULL, job_thread, a) == 0) {
		g.job_th = t;
		g.job_on = true;
	} else {
		g.job = IMMICHD_J_REFUSED;
		wipe(a, sizeof *a);
		free(a);
	}
	UNLOCK();
}

immichd_job immichd_job_now(void)
{
	immichd_job j;

	LOCK();
	j = g.job;
	UNLOCK();
	return j;
}

void immichd_job_stop(void)
{
	LOCK();
	atomic_store(&g_job_stop_no, atomic_load(&g_job_no));
	UNLOCK();
}

/* Why a request with no answer had none */
static immichd_job silence(const net_reply *r)
{
	if (r->stopped) return IMMICHD_J_STOPPED;
	/* curl's words for a certificate it will not take, and for a lock the
	 * two could not agree on */
	return r->exit == 60 || r->exit == 51 || r->exit == 35 || r->exit == 58 || r->exit == 83 ? IMMICHD_J_BAD_LOCK : IMMICHD_J_NO_ANSWER;
}

/* The account's albums, with whichever credential `head` is */
static void albums_read(immichd_account *a, const char *head)
{
	imm_album *all = malloc((size_t)ALBUMS_N * sizeof *all);
	net_reply r = { 0 };
	int n = -1;

	if (all && ask(a, head, NET_GET, "/albums", NULL, ALBUMS_MAX, ASK_S, job_cut, a, &r) && r.body) n = imm_albums_read(r.body, r.len, all, ALBUMS_N);
	free(r.body);
	LOCK();
	free(g.albums);
	g.albums = n >= 0 ? all : NULL;
	g.nalbums = n;
	UNLOCK();
	if (n < 0) free(all);
}

/* A key on its server that this handheld does not have: said by its name,
 * which is what the player can look for there, and never by itself */
static void key_left(void)
{
	char name[96];

	immichd_key_name(name, sizeof name);
	fprintf(stderr, "immich: a key named \"%s\" is still on the server, which did not answer\n", name);
}

/* The server says that it has no such key, or no more */
static bool key_gone(int http)
{
	return (http >= 200 && http <= 299) || http == 400 || http == 404;
}

/* A key was asked for and no answer to it came: the server can have made it
 * all the same. The session can see the account's keys, so those with this
 * handheld's name go, but for the one it has. True when none is left. */
static bool keys_lost(immichd_account *a, const char *head, const char *name)
{
	char id[8][IMM_ID_MAX], own[IMM_ID_MAX], path[80];
	net_reply r;
	int n = -1;

	ask(a, head, NET_GET, "/api-keys", NULL, SMALL_MAX * 4, END_S, end_cut, a, &r);
	if (r.body) n = imm_keys_read(r.body, r.len, name, id, 8);
	free(r.body);
	LOCK();
	snprintf(own, sizeof own, "%s", g.on ? g.keyid : "");
	UNLOCK();
	for (int i = 0; i < n; i++) {
		if (!strcmp(id[i], own)) continue;
		snprintf(path, sizeof path, "/api-keys/%.36s", id[i]);
		ask(a, head, NET_DELETE, path, NULL, SMALL_MAX, END_S, end_cut, a, &r);
		if (!key_gone(r.http)) n = -1;
		free(r.body);
	}
	if (n < 0) key_left();
	/* As many as there is room for: there can be more */
	return n >= 0 && n < 8;
}

/* What the sign-ins before this one, to this account, left on its server, this
 * session takes away: a key that is known by its id, whatever it is called
 * there now, and one whose answer never came by its name. A place is free
 * once the server says so, and not before. */
static void back_left(immichd_account *a, const char *head, const char *name)
{
	int asked[BACK_N], n = 0;

	for (int i = 0; i < BACK_N; i++) {
		char id[IMM_ID_MAX], path[80];
		bool mine;
		net_reply r;

		LOCK();
		mine = !g.back[i].live && g.back[i].a.url[0] && !strcmp(g.back[i].a.url, a->url) && !strcmp(g.back[i].a.user, a->user);
		snprintf(id, sizeof id, "%s", g.back[i].id);
		UNLOCK();
		if (!mine || job_cut(a)) continue;
		if (!id[0]) {
			asked[n++] = i;
			continue;
		}
		snprintf(path, sizeof path, "/api-keys/%.36s", id);
		ask(a, head, NET_DELETE, path, NULL, SMALL_MAX, END_S, end_cut, a, &r);
		free(r.body);
		LOCK();
		if (key_gone(r.http) && !strcmp(g.back[i].id, id)) back_free(i);
		UNLOCK();
	}
	if (!n || job_cut(a) || !keys_lost(a, head, name)) return;
	LOCK();
	while (n) back_free(asked[--n]);
	UNLOCK();
}

/* How many files of the card `user` does not have, by the list the backup
 * goes by; a card with no list, or another account's, has them all to go */
static int card_waits(const char *user)
{
	immup_list *l = NULL;
	immup_file *f = NULL;
	int n;

	immup_read(P_CARD, user, &l);
	n = immup_waiting(P_CARD, l, &f);
	free(f);
	immup_free(l);
	return n > 0 ? n : 0;
}

/* The sign-in itself, from the server's version on. What it made is in `g`
 * when it is DONE, and nowhere when it is not. */
static immichd_job sign_in(job_arg *a)
{
	immichd_job end = IMMICHD_J_REFUSED;
	char body[1400], head[IMM_TOKEN_MAX + 32], name[96], id[IMM_ID_MAX] = "", key[IMM_KEY_MAX] = "", path[80];
	imm_version v;
	imm_login in;
	net_reply r;
	long photos = -1;
	immichd_account at = { 0 };
	int back = -1;

	snprintf(at.url, sizeof at.url, "%s", a->url);
	snprintf(at.wifi, sizeof at.wifi, "%s", a->wifi);
	snprintf(at.net, sizeof at.net, "%s", a->net);

	/* Is it Immich, and new enough: asked with nothing of the player's */
	if (!ask(&at, NULL, NET_GET, "/server/ping", NULL, SMALL_MAX, 15, job_cut, &at, &r)) return silence(&r);
	if (!r.body || !imm_ping_read(r.body, r.len)) { free(r.body); return IMMICHD_J_NOT_IMMICH; }
	free(r.body);
	if (!ask(&at, NULL, NET_GET, "/server/version", NULL, SMALL_MAX, 15, job_cut, &at, &r)) return silence(&r);
	/* The greeting is older than this question: a server that has the one
	 * and not the other is an old one */
	if (!r.body || !imm_version_read(r.body, r.len, &v)) { free(r.body); return IMMICHD_J_OLD; }
	free(r.body);
	LOCK();
	imm_version_text(&v, g.got_version, sizeof g.got_version);
	UNLOCK();
	if (!imm_version_ok(&v)) return IMMICHD_J_OLD;

	if (!imm_login_body(a->email, a->password, body, sizeof body)) { wipe(body, sizeof body); return IMMICHD_J_WRONG; }
	wipe(a->password, sizeof a->password);
	ask(&at, NULL, NET_POST, "/auth/login", body, SMALL_MAX, ASK_S, job_cut, &at, &r);
	wipe(body, sizeof body);
	if (!r.http) return silence(&r);
	/* 400: what was typed as the email is none */
	if (r.http == 401 || r.http == 400) return IMMICHD_J_WRONG;
	if (!r.body || !imm_login_read(r.body, r.len, &in)) { net_reply_wipe(&r); return IMMICHD_J_REFUSED; }
	net_reply_wipe(&r);
	snprintf(head, sizeof head, "Authorization: Bearer %s", in.token);
	wipe(in.token, sizeof in.token);

	snprintf(at.user, sizeof at.user, "%s", in.user);
	immichd_key_name(name, sizeof name);
	back_left(&at, head, name);
	if (!job_cut(&at) && imm_key_body(name, body, sizeof body)) {
		/* Never cut short by B: a server asked for a key makes it, and
		 * its answer is what says which one is to be taken back. Written
		 * down before it is asked for, and by itself once it is known. */
		back = back_new(&at);
		ask(&at, head, NET_POST, "/api-keys", body, SMALL_MAX, END_S, end_cut, &at, &r);
		if (r.body && imm_key_read(r.body, r.len, id, sizeof id, key, sizeof key)) {
			end = IMMICHD_J_DONE;
			LOCK();
			snprintf(g.back[back].a.key, sizeof g.back[back].a.key, "%s", key);
			snprintf(g.back[back].id, sizeof g.back[back].id, "%s", id);
			back_save(back);
			UNLOCK();
		} else {
			if (!r.http) {
				end = silence(&r);
				fprintf(stderr, "immich: no answer to the key asked for, \"%s\"\n", name);
			}
			back_end(back, keys_lost(&at, head, name));
		}
		net_reply_wipe(&r);
	}
	if (end == IMMICHD_J_DONE) {
		if (ask(&at, head, NET_GET, "/assets/statistics", NULL, SMALL_MAX, ASK_S, job_cut, &at, &r) && r.body) photos = imm_stats_read(r.body, r.len);
		free(r.body);
		albums_read(&at, head);
	}
	if (job_cut(&at)) end = IMMICHD_J_STOPPED;
	/* Stopped with a key made: that one goes. These two end the sign-in, so
	 * nothing stops them, and neither is waited for long. */
	if (id[0] && end != IMMICHD_J_DONE) {
		snprintf(path, sizeof path, "/api-keys/%.36s", id);
		ask(&at, head, NET_DELETE, path, NULL, SMALL_MAX, END_S, end_cut, &at, &r);
		if (!r.http) key_left();
		back_end(back, key_gone(r.http));
		free(r.body);
	}
	ask(&at, head, NET_POST, "/auth/logout", NULL, SMALL_MAX, END_S, end_cut, &at, &r);
	free(r.body);
	if (!r.http && end_stopped(NULL)) fprintf(stderr, "immich: the launcher ended before the server said that the session is out\n");
	wipe(head, sizeof head);
	if (end == IMMICHD_J_DONE) {
		int files = card_waits(in.user);

		LOCK();
		g.to_send = files;
		snprintf(g.got.url, sizeof g.got.url, "%s", a->url);
		snprintf(g.got.key, sizeof g.got.key, "%s", key);
		snprintf(g.got.user, sizeof g.got.user, "%s", in.user);
		g.got.v = v;
		snprintf(g.got.wifi, sizeof g.got.wifi, "%s", a->wifi);
		snprintf(g.got.net, sizeof g.got.net, "%s", a->net);
		snprintf(g.got_keyid, sizeof g.got_keyid, "%s", id);
		g.got_back = back;
		snprintf(g.got_name, sizeof g.got_name, "%s", in.name);
		g.photos = photos;
		UNLOCK();
	}
	wipe(key, sizeof key);
	return end;
}

/* A key off its server by its own right to go, the id its own. True when the
 * server says it is gone, or did not know it. */
static bool key_delete(immichd_account *a, const char *id)
{
	char path[80], head[IMM_KEY_MAX + 16];
	net_reply r;

	if (!a->key[0] || !imm_uuid(id)) return true;
	snprintf(path, sizeof path, "/api-keys/%.36s", id);
	snprintf(head, sizeof head, "x-api-key: %s", a->key);
	ask(a, head, NET_DELETE, path, NULL, SMALL_MAX, END_S, end_cut, a, &r);
	wipe(head, sizeof head);
	free(r.body);
	return key_gone(r.http) || r.http == 401;
}

/* The key a sign-in made and nobody kept, off the server by its own right */
static void got_delete(void)
{
	immichd_account a;
	char id[IMM_ID_MAX];
	int back;
	bool gone;

	LOCK();
	a = g.got;
	back = g.got_back;
	snprintf(id, sizeof id, "%s", g.got_keyid);
	wipe(&g.got, sizeof g.got);
	g.got_keyid[0] = '\0';
	UNLOCK();
	if (a.key[0]) {
		if (!(gone = key_delete(&a, id))) key_left();
		back_end(back, gone);
	}
	wipe(&a, sizeof a);
}

static void sign_in_job(void *arg)
{
	immichd_job end = sign_in(arg);
	static const char *const WORD[] = { "", "", "signed in", "no answer", "its certificate is not trusted", "it is not Immich",
	                                    "it is too old", "the email or the password", "it refused", "stopped" };

	bool left;

	/* Left as its last answer came: seen here or by immichd_forget, under
	 * one lock, and never by neither */
	LOCK();
	left = job_stopped(NULL);
	/* Stopped by a network that changed, and not by the player */
	if (!left && end == IMMICHD_J_STOPPED) end = IMMICHD_J_NO_ANSWER;
	if (!left && !job_old_locked()) {
		g.job = end;
		g.changed = true;
	}
	UNLOCK();
	if (left) {
		got_delete();
		job_say(end = IMMICHD_J_STOPPED);
	}
	fprintf(stderr, "immich: sign-in: %s\n", WORD[end]);
}

void immichd_sign_in(const char *url, const char *email, char *password, const char *wifi)
{
	job_arg *a = calloc(1, sizeof *a);

	if (a) {
		a->fn = sign_in_job;
		snprintf(a->url, sizeof a->url, "%s", url);
		snprintf(a->email, sizeof a->email, "%s", email);
		snprintf(a->password, sizeof a->password, "%s", password);
		snprintf(a->wifi, sizeof a->wifi, "%s", wifi ? wifi : "");
		/* The private network it is begun on, for a server inside it */
		if (imm_iface(a->url)) net_word(a->net);
	}
	wipe(password, strlen(password));
	immichd_wifi(wifi ? wifi : "");
	job_start(a);
}

void immichd_signed(char *name, size_t n, long *photos)
{
	LOCK();
	snprintf(name, n, "%s", g.got_name[0] ? g.got_name : g.name);
	*photos = g.photos;
	UNLOCK();
}

void immichd_server_version(char *out, size_t n)
{
	LOCK();
	snprintf(out, n, "%s", g.got_version);
	UNLOCK();
}

int immichd_albums(imm_album *out, int max)
{
	int n;

	LOCK();
	n = g.nalbums < 0 ? -1 : g.nalbums < max ? g.nalbums : max;
	if (n > 0) memcpy(out, g.albums, (size_t)n * sizeof *out);
	UNLOCK();
	return n;
}

static void albums_job(void *arg)
{
	immichd_account a;
	char head[IMM_KEY_MAX + 16];
	bool there;

	(void)arg;
	if (!immichd_account_now(&a)) { job_say(immichd_away() ? IMMICHD_J_NO_ANSWER : IMMICHD_J_REFUSED); return; }
	if ((there = immichd_there(&a, job_cut, &a))) {
		snprintf(head, sizeof head, "x-api-key: %s", a.key);
		albums_read(&a, head);
		wipe(head, sizeof head);
	}
	LOCK();
	there = there && g.nalbums >= 0;
	UNLOCK();
	wipe(&a, sizeof a);
	job_say(job_stopped(NULL) ? IMMICHD_J_STOPPED : there ? IMMICHD_J_DONE : IMMICHD_J_NO_ANSWER);
}

void immichd_albums_ask(void)
{
	job_arg *a = calloc(1, sizeof *a);

	if (g.shot) { free(a); return; }
	if (a) a->fn = albums_job;
	job_start(a);
}

/* Signed in again: the key this handheld had before, taken away by the new
 * one, or it would stay there for nobody */
static void old_key_job(void *arg)
{
	immichd_account a;

	if (immichd_account_now(&a)) key_delete(&a, ((job_arg *)arg)->id);
	wipe(&a, sizeof a);
	job_say(IMMICHD_J_NONE);
}

int immichd_to_send(void)
{
	int n;

	LOCK();
	n = g.on && !strcmp(g.acc.user, g.got.user) ? -1 : g.to_send;
	UNLOCK();
	return n;
}

bool immichd_connect(immichd_show s, const char (*album)[IMM_ID_MAX], int n, bool backup)
{
	char v[24], dir[1024], back[32], was[IMM_ID_MAX] = "";
	bool same, ok, once;

	LOCK();
	if (!g.got.key[0]) { UNLOCK(); return false; }
	same = g.on && !strcmp(g.acc.user, g.got.user);
	UNLOCK();
	if (!same) imp_drop();
	LOCK();
	run_close_locked();
	g.closing = false;
	if (same) {
		snprintf(was, sizeof was, "%s", g.keyid);
	} else {
		/* Another account's pictures are not this one's to show */
		immichd_cache_dir(dir, sizeof dir);
		imc_clear(dir);
		g.album[0] = '\0';
		db_del(db_dev(), K("album"));
		immup_free(g.list);
		g.list = NULL;
		seen_drop();
		g.backup = backup;
		db_set_int(db_dev(), K("backup"), backup);
		first_put(backup);
	}
	g.acc = g.got;
	snprintf(g.keyid, sizeof g.keyid, "%s", g.got_keyid);
	snprintf(g.name, sizeof g.name, "%s", g.got_name);
	imm_version_text(&g.acc.v, v, sizeof v);
	/* The key last: with it there is an account, and never half of one; the
	 * one before it first of all, since that is not this address's */
	once = db_begin_kept(db_dev());
	db_del(db_dev(), K("key"));
	ok = db_set_str(db_dev(), K("url"), g.acc.url) && db_set_str(db_dev(), K("user"), g.acc.user) &&
	     db_set_str(db_dev(), K("name"), g.name) && db_set_str(db_dev(), K("version"), v) &&
	     db_set_str(db_dev(), K("keyid"), g.keyid) && db_set_str(db_dev(), K("wifi"), g.acc.wifi) &&
	     db_set_str(db_dev(), K("net"), g.acc.net);
	show_put(s, album, n);
	ok = ok && db_set_str(db_dev(), K("key"), g.acc.key);
	/* Kept, so it is not taken back: both at once */
	snprintf(back, sizeof back, "%s.%d.key", K("back"), g.got_back);
	if (ok) db_del(db_dev(), back);
	if (once) ok = db_commit_kept(db_dev(), ok);
	db_wipe_old(db_dev());
	g.refused = false;
	db_del(db_dev(), K("again"));
	g.on = true;
	away_set();
	g.st = IMMICHD_DONE;
	g.nno = 0;
	wipe(&g.got, sizeof g.got);
	g.got_keyid[0] = '\0';
	wipe(&g.back[g.got_back], sizeof g.back[g.got_back]);
	look_locked();
	g.changed = true;
	UNLOCK();
	if (was[0]) {
		job_arg *a = calloc(1, sizeof *a);

		if (a) {
			a->fn = old_key_job;
			snprintf(a->id, sizeof a->id, "%s", was);
			job_start(a);
		}
	}
	return ok;
}

static void forget_job(void *arg)
{
	(void)arg;
	got_delete();
	job_say(IMMICHD_J_NONE);
}

void immichd_forget(void)
{
	job_arg *a = NULL;
	bool pending;

	if (g.shot) return;
	LOCK();
	atomic_store(&g_job_stop_no, atomic_load(&g_job_no));
	pending = g.job != IMMICHD_J_WORKING && g.got.key[0];
	UNLOCK();
	if (!pending || !(a = calloc(1, sizeof *a))) return;
	a->fn = forget_job;
	job_start(a);
}

static void disconnect_job(void *arg)
{
	immichd_account a;
	char id[IMM_ID_MAX], dir[1024];
	bool gone, away;

	(void)arg;
	LOCK();
	a = g.acc;
	snprintf(id, sizeof id, "%s", g.keyid);
	away = away_locked();
	run_close_locked();
	UNLOCK();
	gone = !away && immichd_there(&a, end_cut, &a) && key_delete(&a, id);
	/* The tab's own thread lets go of the pictures before they go */
	imp_drop();
	LOCK();
	account_drop();
	g.closing = false;
	UNLOCK();
	immichd_cache_dir(dir, sizeof dir);
	imc_clear(dir);
	fprintf(stderr, "immich: disconnected%s\n", gone ? "" : away || moved(&a) ? ", away from home: the server has the key still" : ", the server did not answer and has the key still");
	wipe(&a, sizeof a);
	job_say(gone ? IMMICHD_J_DONE : IMMICHD_J_NO_ANSWER);
}

void immichd_disconnect(void)
{
	job_arg *a = calloc(1, sizeof *a);

	if (g.shot) { free(a); return; }
	if (a) a->fn = disconnect_job;
	job_start(a);
}

/* ---- shots ---------------------------------------------------------------------- */

void immichd_shot(const char *kind)
{
	const char *const NAMES[] = { pose_name("Lisbon 2026"), pose_name("Family"), pose_name("Mountains"), pose_name("At the Table"),
	                              pose_name("The Garden") };
	static const int COUNTS[] = { 312, 4180, 96, 57, 141 };

	LOCK();
	g.shot = g.on = g.backup = true;
	g.refused = false;
	snprintf(g.name, sizeof g.name, "%s", pose_name("Sam"));
	snprintf(g.got_name, sizeof g.got_name, "%s", pose_name("Sam"));
	snprintf(g.got.user, sizeof g.got.user, "new here");
	snprintf(g.got_version, sizeof g.got_version, "1.144.1");
	snprintf(g.acc.url, sizeof g.acc.url, "http://192.168.1.20:2283");
	snprintf(g.self, sizeof g.self, "%s", pose_name("Pixel 2 7F2A"));
	g.photos = 12480;
	g.to_send = strcmp(kind, "backup-none") ? 124 : 0;
	g.show = IMMICHD_ALL;
	g.f = (immichd_facts){ .network = true, .battery = 80, .wifi = "" };
	snprintf(g.f.wifi, sizeof g.f.wifi, "%s", pose_name("Home"));
	snprintf(g.acc.wifi, sizeof g.acc.wifi, "%s", pose_name("Home"));
	g.st = IMMICHD_DONE;
	g.done = g.total = 0;
	g.found[0] = 0xc0a80114u;
	g.nfound = 1;
	g.find_port = IMM_PORT;
	free(g.albums);
	if ((g.albums = calloc(5, sizeof *g.albums)))
		for (int i = 0; i < 5; i++) {
			imm_album *a = &g.albums[i];

			snprintf(a->id, sizeof a->id, "00000000-0000-4000-8000-00000000000%d", i);
			snprintf(a->cover, sizeof a->cover, "10000000-0000-4000-8000-00000000000%d", i);
			snprintf(a->name, sizeof a->name, "%s", NAMES[i]);
			a->count = COUNTS[i];
		}
	g.nalbums = g.albums ? 5 : -1;
	if (!strcmp(kind, "off")) g.on = false;
	else if (!strcmp(kind, "busy")) g.st = IMMICHD_BUSY, g.done = 2, g.total = 5;
	else if (!strcmp(kind, "no-wifi")) g.st = IMMICHD_NO_NETWORK, g.total = 3, g.f.network = false;
	else if (!strcmp(kind, "away")) g.st = IMMICHD_AWAY, g.total = 3;
	else if (!strcmp(kind, "one-away")) g.st = IMMICHD_AWAY, g.total = 1;
	else if (!strcmp(kind, "mesh-away")) g.st = IMMICHD_AWAY, g.total = 3;
	else if (!strcmp(kind, "mesh-other")) g.st = IMMICHD_OTHER_NET, g.total = 3;
	else if (!strcmp(kind, "one-mesh-away")) g.st = IMMICHD_AWAY, g.total = 1;
	else if (!strcmp(kind, "sign-in")) g.refused = true;
	else if (!strcmp(kind, "other-card")) g.st = IMMICHD_OTHER_CARD;
	else if (!strcmp(kind, "new-card")) g.st = IMMICHD_NEW_CARD, g.total = 38;
	else if (!strcmp(kind, "not-taken")) g.st = IMMICHD_NOT_TAKEN, g.total = 2;
	else if (!strcmp(kind, "no-server")) g.st = IMMICHD_NO_SERVER, g.total = 18;
	else if (!strcmp(kind, "battery")) g.st = IMMICHD_BATTERY, g.total = 4;
	else if (!strcmp(kind, "screen")) g.st = IMMICHD_SCREEN, g.total = 12;
	else if (!strcmp(kind, "one-screen")) g.st = IMMICHD_SCREEN, g.total = 1;
	else if (!strcmp(kind, "card")) g.st = IMMICHD_CARD;
	else if (!strcmp(kind, "gone")) g.st = IMMICHD_GONE, g.total = 3;
	else if (!strcmp(kind, "one-gone")) g.st = IMMICHD_GONE, g.total = 1;
	else if (!strcmp(kind, "unseen")) g.st = IMMICHD_UNSEEN;
	else if (!strcmp(kind, "seen")) {
		g.st = IMMICHD_SEEN;
		immup_seen_free(g.seen);
		g.seen = immup_seen_new(wall_now() - 3 * 86400);
	}
	else if (!strcmp(kind, "one-wifi")) g.st = IMMICHD_NO_NETWORK, g.total = 1;
	else if (!strcmp(kind, "one-server")) g.st = IMMICHD_NO_SERVER, g.total = 1;
	else if (!strcmp(kind, "one-battery")) g.st = IMMICHD_BATTERY, g.total = 1;
	else if (!strcmp(kind, "one-not-taken")) g.st = IMMICHD_NOT_TAKEN, g.total = 1;
	else if (!strcmp(kind, "show-one")) g.photos = 1;
	else if (!strcmp(kind, "backup-off")) g.backup = false;
	else if (!strcmp(kind, "none")) g.show = IMMICHD_NONE;
	else if (strstr(kind, "offline")) g.f.network = false;
	else if (!strcmp(kind, "tab-mesh")) { /* its server's, below */ }
	else if (!strcmp(kind, "tab-away")) snprintf(g.f.wifi, sizeof g.f.wifi, "%s", pose_name("Airport"));
	/* A server inside the private network, which no shot has */
	if (strstr(kind, "mesh")) snprintf(g.acc.url, sizeof g.acc.url, "http://100.101.102.103:2283");
	/* What waits on a shot's card is what no list says is there: all of it */
	if (g.st == IMMICHD_BUSY || g.st == IMMICHD_NO_NETWORK || g.st == IMMICHD_AWAY) immup_read("/nonexistent", g.acc.user, &g.list);
	UNLOCK();
}
