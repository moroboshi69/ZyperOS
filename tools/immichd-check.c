/* SPDX-License-Identifier: GPL-3.0-only */
/* The launcher's side of Immich (src/immichd.c, src/immichpics.c) as a
 * program, for tools/immich-server-check.py: it does what its arguments say,
 * one after another, against the server they name, and says what came of
 * each. The real code, the real curl and the handheld's own database; only
 * the screens are missing.
 *
 *     immichd-check CARD USERDATA WORD...
 *
 * A word at a time:
 *   signin URL EMAIL PASSWORD    the sign-in, and what it said
 *   to-send                      what a backup would send at once, before it is kept
 *   answer 0|1                   Back Up or Not Now, for the next connect (1 till then)
 *   leave-at K, quit-at K        before a sign-in: the player leaves its page,
 *                                or the launcher ends, at the sign-in's Kth
 *                                step, a request begun or one just answered
 *   connect all|none|some[:ID,ID]
 *   drop                         the sign-in taken back
 *   job                          until what connecting left to do is done
 *   net 0|1, battery N, charging 0|1    the launcher's facts, and a tick
 *   look, now, take              a run, Back Up Now, this card is ours now
 *   wait                         until no run is under way: the status
 *   game N                       a game begins once N files are up, and ends
 *                                after half a second with nothing asked
 *   recorded N                   the same for a recording of the screen, what the
 *                                page says of the files meanwhile, and a page
 *                                that asks
 *   screen 0|1                   the screen is recorded or shared from here on, or not
 *   says                         the status as it is now, with nothing waited for
 *   backup 0|1, disconnect, dump
 *   card BYTES                   how much the card has free from here on
 *   tab-cut                      Album's tab, the network gone as its albums come
 *   off-at N                     Back Up Screenshots off once N files are up, and
 *                                whether the top bar's ring still turns
 *   signin-only URL EMAIL PASSWORD, disconnect-only    begun, not waited for
 *   pause MS, quit               the launcher ends, and how long that took
 *   wifi NAME, moved NAME        another network: now, or under a run
 *   during NAME                  the same, under the job of the next word
 *   mesh HOST|0                  the private network carries what is sent to
 *                                HOST from here on, or nothing
 *   mesh-cut                     it goes under a run, some files in, and no
 *                                pass of a screen says so
 *   mesh-during                  it goes under the job of the next word
 *   hold                         Album opened: the card's list held against
 *                                the server too, and waited for
 *   seen PATH                    what is said of it, and of all of them
 *   seek PATH FILE               the server asked about it, waited for, and
 *                                whether a question may say that it stays
 *   send-gone                    what is gone from it sent again
 *   mesh-net WORD                it is another network from here on, with the
 *                                same addresses, and nothing says so
 *   mesh-net-cut WORD            the same under a run, some files in
 *   net-ask, net-yes             the question about it, and the player's yes
 *   look-private                 the search where the handheld has its own
 *                                address in it and one device, not carried
 *   game-moved NAME FROM TO      the same, while a game was played, whose shot
 *                                is the file FROM, put at TO
 *   albums                       the account's albums asked for
 *   where PATH                   what is known of a picture of the card
 *   threads                      what runs
 *   photos all|favorites|ID N    a list opened and scrolled to N photos
 *   pictures N                   the first N of it on the screen until each
 *                                is here or will not come
 *   large I                      the viewer's of photo I
 *   leave                        the tab closed
 *
 * With IMMICH_CUT=K the power goes at the Kth step: before a request, after
 * one, in the middle of the list's write, or before it is on the card. */
#include <errno.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* ---- the power ------------------------------------------------------------ */

static atomic_int g_step;
static int g_cut_at;

static void step(void)
{
	if (g_cut_at && atomic_fetch_add(&g_step, 1) + 1 == g_cut_at) _exit(9);
}

/* The player leaves in the middle of a sign-in: at its Kth step the job
 * waits here until the launcher's side has said so */
static atomic_int g_in_job, g_reached;
static int g_leave_at;
static bool (*g_told)(void);

static void step_left(void)
{
	if (!g_leave_at || atomic_fetch_add(&g_in_job, 1) + 1 != g_leave_at) return;
	atomic_store(&g_reached, 1);
	for (int i = 0; i < 3000 && !g_told(); i++) usleep(1000);
}

static ssize_t cut_pwrite(int fd, const void *b, size_t n, off_t at)
{
	if (g_cut_at && atomic_load(&g_step) + 1 == g_cut_at) {
		(void)!pwrite(fd, b, n * 2 / 3, at);
		fsync(fd);
	}
	step();
	return pwrite(fd, b, n, at);
}

static int cut_fsync(int fd)
{
	step();
	return fsync(fd);
}

/* ---- curl, watched: IMMICH_CURL is a script of the check's own that notes
 * its command line and runs the real one ----------------------------------- */
static char g_curl[1024] = "/usr/bin/curl";
#define NET_CURL_BINARIES g_curl
#include "../src/net.c"

#include "../src/db.h"
#include "../src/syncgroups.h"

const char *P_CARD, *P_USERDATA;

static bool cut_request(const net_req *q, net_reply *r)
{
	bool ok;

	step();
	step_left();
	ok = net_request(q, r);
	step();
	step_left();
	return ok;
}

#define pwrite cut_pwrite
#define fsync cut_fsync
#include "../src/immichup.c"
#undef pwrite
#undef fsync
#define hash imd_hash
#define IMMICHD_TMP P_USERDATA
#define net_request cut_request
#include "../src/immichd.c"
#undef net_request
#include "../src/immichfind.h"
#include "../src/immichpics.h"

/* ---- what the launcher gives ---------------------------------------------- */

void lib_title(const char *name, char *out, size_t n)
{
	const char *b = strstr(name, " (");

	snprintf(out, n, "%.*s", b ? (int)(b - name) : (int)strlen(name), name);
}

static immichd_facts g_facts = { .network = true, .battery = 80, .wifi = "Home" };

static const char *const JOB[] = { "none", "working", "done", "no-answer", "bad-lock", "not-immich", "old", "wrong", "refused", "stopped" };
static const char *const STATE[] = { "off", "done", "done", "done", "gone", "busy", "no-network", "away", "other-net", "battery", "screen", "no-server", "sign-in", "other-card", "new-card", "not-taken", "card" };

/* The player's private network: the one address it carries */
static char g_mesh[64], g_mesh_net[IMMICHD_NET_MAX] = "first";
static pthread_mutex_t g_mesh_mu = PTHREAD_MUTEX_INITIALIZER;

static void mesh_set(const char *host)
{
	pthread_mutex_lock(&g_mesh_mu);
	snprintf(g_mesh, sizeof g_mesh, "%s", strcmp(host, "0") ? host : "");
	pthread_mutex_unlock(&g_mesh_mu);
}

/* The one device there, by its name: its address is the one of now */
static bool mesh_named(const char *name, char *addr, size_t n)
{
	bool yes;

	pthread_mutex_lock(&g_mesh_mu);
	yes = g_mesh[0] && !strcmp(name, "nas.nord");
	snprintf(addr, n, "%s", yes ? g_mesh : "");
	pthread_mutex_unlock(&g_mesh_mu);
	return yes;
}

static bool mesh_has(const char *host)
{
	bool yes;

	pthread_mutex_lock(&g_mesh_mu);
	yes = g_mesh[0] && !strcmp(host, g_mesh);
	pthread_mutex_unlock(&g_mesh_mu);
	return yes;
}

static void mesh_net_set(const char *word)
{
	pthread_mutex_lock(&g_mesh_mu);
	snprintf(g_mesh_net, sizeof g_mesh_net, "%s", word);
	pthread_mutex_unlock(&g_mesh_mu);
}

static bool mesh_word(char *out, size_t n)
{
	bool yes;

	pthread_mutex_lock(&g_mesh_mu);
	yes = g_mesh[0];
	snprintf(out, n, "%s", yes ? g_mesh_net : "");
	pthread_mutex_unlock(&g_mesh_mu);
	return yes;
}

static bool g_quits;

static bool told(void)
{
	return atomic_load(&g_halt) || atomic_load(&g_job_stop_no) >= atomic_load(&g_job_no);
}

/* The Wi-Fi another one under the next job (the word `during`), once the
 * server has the request it answers slowly: it makes the file IMMICH_REACHED */
static const char *g_during;
static bool g_mesh_during;

static void during(void)
{
	const char *reached = getenv("IMMICH_REACHED");
	int k = 0;

	if (!g_during && !g_mesh_during) return;
	while (reached && access(reached, F_OK) && k++ < 20000) usleep(1000);
	if (!reached || k > 20000) printf("during: the request never came\n");
	if (g_mesh_during) {
		g_mesh_during = false;
		mesh_set("0");
		return;
	}
	snprintf(g_facts.wifi, sizeof g_facts.wifi, "%s", g_during);
	g_during = NULL;
	immichd_tick(&g_facts, false);
}

static void wait_job(const char *what)
{
	during();
	while (immichd_job_now() == IMMICHD_J_WORKING) {
		usleep(1000);
		if (!g_leave_at || !atomic_load(&g_reached)) continue;
		g_leave_at = 0;
		if (g_quits) immichd_quit();
		else immichd_forget();
	}
	if (g_leave_at) {
		printf("%s: no such step\n", what);
		immichd_forget();
	}
	while (immichd_job_now() == IMMICHD_J_WORKING) usleep(1000);
	printf("%s: %s\n", what, JOB[immichd_job_now()]);
}

static void wait_run(void)
{
	int done, total;
	immichd_state s;

	for (;;) {
		bool busy;

		LOCK();
		busy = g.running || g.backing || back_any_locked() || (g.on && !g.in_game && (g.one || (g.due && g.backup && !atomic_load(&g_rec))));
		UNLOCK();
		if (!busy) break;
		usleep(5000);
	}
	s = immichd_status(&done, &total);
	printf("status: %s %d\n", STATE[s], total);
}

/* What a page says of the files, and whether the top bar's ring turns */
static void says(void)
{
	int done, total, pct;
	const immichd_state s = immichd_status(&done, &total);

	printf("says: %s %d, ring %s\n", STATE[s], total, immichd_moving(&pct) ? "on" : "off");
}

static imm_photo *g_photo;
static int g_nphoto;

static void photos(const char *what, int upto)
{
	imm_list kind = !strcmp(what, "all") ? IMM_L_ALL : !strcmp(what, "favorites") ? IMM_L_FAV : IMM_L_ALBUM;
	bool more = false;
	imp_state st;

	free(g_photo);
	g_photo = calloc((size_t)upto + IMP_PAGE * 2, sizeof *g_photo);
	g_nphoto = 0;
	imp_open();
	imp_list(kind, kind == IMM_L_ALBUM ? what : NULL, false);
	for (;;) {
		int n = imp_take(g_photo + g_nphoto, IMP_PAGE);

		g_nphoto += n;
		st = imp_list_state(&more);
		if (n) continue;
		if (st != IMP_LOADING && (g_nphoto >= upto || !more || imp_offline())) break;
		if (more && g_nphoto < upto) imp_more();
		usleep(2000);
	}
	printf("photos: %s %d%s\n", (const char *const[]){ "loading", "here", "saved", "nothing" }[st], g_nphoto, more ? " more" : "");
	imp_keep(kind, what, g_photo, g_nphoto);
}

/* A card with this much free, whatever it holds */
static long long g_card_free;
static long long card_of(const char *dir) { (void)dir; return g_card_free; }

static void pictures(int n)
{
	static uint8_t want[IMP_WANT][16];
	int here = 0, none = 0;

	if (n > g_nphoto) n = g_nphoto;
	for (int turns = 0; turns < 6000; turns++) {
		int k = 0;

		here = none = 0;
		for (int i = 0; i < n; i++) {
			if (imc_has(g_photo[i].id, false)) { here++; imc_seen(g_photo[i].id); }
			else if (imp_none(g_photo[i].id)) none++;
			else if (k < IMP_WANT) memcpy(want[k++], g_photo[i].id, 16);
		}
		if (!k || imp_offline() || imp_full()) break;
		imp_want((const uint8_t (*)[16])want, k);
		usleep(5000);
	}
	printf("pictures: %d here, %d none, %lld bytes%s\n", here, none, imc_bytes(NULL), imp_full() ? ", no room" : "");
}

/* Two devices the private network does not carry anything to */
static bool two_devices(unsigned *ip, int max, int *n, int *known, bool *settled)
{
	(void)max;
	ip[0] = 0x64656602u;
	ip[1] = 0xc0a80105u;
	*n = *known = 2;
	return *settled = true;
}
/* A device that is tried refuses. It counts as asked that way; with no dial
 * of the check's own, one that cannot be bound to the private network's
 * interface, which a computer does not have, would not */
static int dial_none(int fd, unsigned ip)
{
	(void)fd;
	(void)ip;
	errno = ECONNREFUSED;
	return -1;
}
static void found_none(void *ctx, unsigned ip) { (void)ctx; (void)ip; }
static bool stop_soon(void *ctx)
{
	const struct timespec *a = ctx;
	struct timespec b;

	clock_gettime(CLOCK_MONOTONIC, &b);
	return (b.tv_sec - a->tv_sec) * 1000 + (b.tv_nsec - a->tv_nsec) / 1000000 >= 700;
}

int main(int argc, char **argv)
{
	bool answer = true;
	static const immichd_system SYS[] = { { "SNES", "Super Nintendo" }, { "PlayStation", "PlayStation" } };
	static char dbp[1024], lib[1024];
	char name[IMM_NAME_MAX];
	long n;

	if (argc < 3) return 2;
	setvbuf(stdout, NULL, _IOLBF, 0);
	P_CARD = argv[1];
	P_USERDATA = argv[2];
	if (getenv("IMMICH_CURL")) snprintf(g_curl, sizeof g_curl, "%s", getenv("IMMICH_CURL"));
	if (getenv("IMMICH_CUT")) g_cut_at = atoi(getenv("IMMICH_CUT"));
	snprintf(dbp, sizeof dbp, "%s/zyperos.db", P_USERDATA);
	/* not on the card, which a test makes one that takes nothing */
	snprintf(lib, sizeof lib, "%s/library.db", P_USERDATA);
	if (!db_init(dbp, lib, NULL)) return 2;
	immichd_load();
	immichd_private_network(&(immichd_private){ mesh_has, mesh_named, mesh_word, NULL });
	immichd_init("Pixel 2 7F2A", SYS, 2);
	for (int i = 3; i < argc; i++) {
		const char *w = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";

		if (!strcmp(w, "signin") && i + 3 < argc) {
			static char pass[128];
			bool wiped = true;

			snprintf(pass, sizeof pass, "%s", argv[i + 3]);
			immichd_sign_in(argv[i + 1], argv[i + 2], pass, g_facts.wifi);
			for (size_t k = 0; k < sizeof pass; k++) wiped &= !pass[k];
			i += 3;
			wait_job("signin");
			immichd_signed(name, sizeof name, &n);
			if (immichd_job_now() == IMMICHD_J_DONE) printf("account: %s, %ld photos, %d albums\n", name, n, g.nalbums);
			printf("password: %s\n", wiped ? "wiped" : "LEFT");
		} else if (!strcmp(w, "connect")) {
			static char ids[8][IMM_ID_MAX];
			int k = 0;

			i++;
			if (!strncmp(v, "some:", 5)) {
				char *list = strdup(v + 5);

				for (char *s = strtok(list, ","); s && k < 8; s = strtok(NULL, ",")) snprintf(ids[k++], IMM_ID_MAX, "%s", s);
				free(list);
			}
			printf("connect: %s\n", immichd_connect(!strcmp(v, "all") ? IMMICHD_ALL : !strncmp(v, "some", 4) ? IMMICHD_SOME : IMMICHD_NONE,
			                                        (const char (*)[IMM_ID_MAX])ids, k, answer) ? "kept" : "NOT KEPT");
			if (immichd_away()) printf("connect: away\n");
			immichd_tick(&g_facts, true);
		} else if (!strcmp(w, "leave-at") || !strcmp(w, "quit-at")) {
			i++;
			g_told = told;
			g_leave_at = atoi(v);
			g_quits = *w == 'q';
		} else if (!strcmp(w, "job")) {
			wait_job("job");
		} else if (!strcmp(w, "drop")) {
			immichd_forget();
			wait_job("drop");
		} else if (!strcmp(w, "net") || !strcmp(w, "battery") || !strcmp(w, "charging")) {
			i++;
			if (*w == 'n') g_facts.network = atoi(v);
			else if (*w == 'b') g_facts.battery = atoi(v);
			else g_facts.charging = atoi(v);
			immichd_tick(&g_facts, true);
		} else if (!strcmp(w, "look")) {
			immichd_look();
		} else if (!strcmp(w, "now")) {
			immichd_now();
		} else if (!strcmp(w, "take")) {
			immichd_take_card();
		} else if (!strcmp(w, "wait")) {
			wait_run();
		} else if (!strcmp(w, "game") || !strcmp(w, "recorded")) {
			const bool rec = *w == 'r';
			int done = 0, total = 0, was;

			i++;
			/* The run is up a moment after it was asked for */
			for (int ms = 0; ms < 10000 && (immichd_status(&done, &total) != IMMICHD_BUSY || done < atoi(v)); ms++) usleep(1000);
			if (rec) immichd_stand_back(true);
			else immichd_game_begin();
			for (;;) {
				LOCK();
				was = g.running;
				UNLOCK();
				if (!was) break;
				usleep(1000);
			}
			printf("%s: begun\n", w);
			fflush(stdout);
			usleep(500000);
			/* A menu over the paused game ticks, and that starts nothing */
			immichd_tick(&g_facts, rec);
			usleep(100000);
			printf("%s: %s\n", w, g.running ? "SOMETHING RAN" : "nothing ran");
			if (rec) says();
			/* What a page asks for is not the backup's */
			if (rec) immichd_albums_ask(), wait_job("recorded: albums");
			if (rec) immichd_stand_back(false);
			else immichd_game_end();
			immichd_tick(&g_facts, true);
		} else if (!strcmp(w, "screen")) {
			i++;
			immichd_stand_back(atoi(v));
		} else if (!strcmp(w, "says")) {
			says();
		} else if (!strcmp(w, "to-send")) {
			printf("to-send: %d\n", immichd_to_send());
		} else if (!strcmp(w, "answer")) {
			i++;
			answer = atoi(v);
		} else if (!strcmp(w, "off-at")) {
			int done = 0, total = 0, pct = 0;

			i++;
			for (int ms = 0; ms < 10000 && (immichd_status(&done, &total) != IMMICHD_BUSY || done < atoi(v)); ms++) usleep(1000);
			printf("ring: %s\n", immichd_moving(&pct) ? "on" : "off");
			immichd_set_backup(false);
			printf("ring: %s\n", immichd_moving(&pct) ? "on" : "off");
			wait_run();
			printf("ring: %s\n", immichd_moving(&pct) ? "on" : "off");
		} else if (!strcmp(w, "card")) {
			i++;
			g_card_free = atoll(v);
			imc_card(card_of, IMC_LEAST);
		} else if (!strcmp(w, "tab-cut")) {
			/* Album's tab opened, and the network gone with the albums on
			 * their way */
			static imm_album one[1];
			imp_state st = IMP_LOADING;
			unsigned gen;
			int k;

			imp_open();
			usleep(300000);
			g_facts.network = false;
			immichd_tick(&g_facts, true);
			for (int ms = 0; ms < 5000 && (st = imp_albums(one, 1, &k, &gen)) == IMP_LOADING; ms++) usleep(1000);
			printf("tab: %s\n", (const char *const[]){ "loading", "here", "saved", "nothing" }[st]);
		} else if (!strcmp(w, "backup")) {
			i++;
			immichd_set_backup(atoi(v));
		} else if (!strcmp(w, "disconnect")) {
			immichd_disconnect();
			wait_job("disconnect");
			printf("on: %d\n", immichd_on());
		} else if (!strcmp(w, "during")) {
			i++;
			g_during = v;
		} else if (!strcmp(w, "mesh")) {
			i++;
			mesh_set(v);
			immichd_tick(&g_facts, true);
		} else if (!strcmp(w, "mesh-during")) {
			g_mesh_during = true;
		} else if (!strcmp(w, "mesh-cut")) {
			int done = 0, total = 0;

			for (int k = 0; k < 10000 && (immichd_status(&done, &total) != IMMICHD_BUSY || done < 3); k++) usleep(1000);
			mesh_set("0");
		} else if (!strcmp(w, "mesh-net")) {
			i++;
			mesh_net_set(v);
			immichd_tick(&g_facts, true);
		} else if (!strcmp(w, "mesh-net-cut")) {
			int done = 0, total = 0;

			i++;
			for (int k = 0; k < 10000 && (immichd_status(&done, &total) != IMMICHD_BUSY || done < 3); k++) usleep(1000);
			mesh_net_set(v);
		} else if (!strcmp(w, "hold")) {
			immichd_hold(true);
			wait_run();
		} else if (!strcmp(w, "seen")) {
			static const char *const AT[] = { "unknown", "waits", "there", "seen", "gone" };
			static const char *const OF[] = { [IMMICHD_DONE] = "now", [IMMICHD_SEEN] = "then", [IMMICHD_UNSEEN] = "never", [IMMICHD_GONE] = "gone" };
			int done, total, trash, gone = immichd_gone(&trash);
			long when;
			immichd_state s = immichd_status(&done, &total);
			immichd_at at = immichd_where(v, &when);

			i++;
			printf("seen: %s, %s, %s, %d gone, %d in the trash\n", AT[at], when ? "a time" : "no time", s <= IMMICHD_GONE && OF[s] ? OF[s] : "-", gone, trash);
		} else if (!strcmp(w, "seek")) {
			i += 2;
			immichd_seek(v, argv[i]);
			usleep(300000);
			wait_run();
			printf("seek: %s\n", immichd_stays(v) ? "stays" : "nothing said");
		} else if (!strcmp(w, "send-gone")) {
			immichd_send_gone();
		} else if (!strcmp(w, "net-ask")) {
			printf("net-ask: %d\n", immichd_net_ask());
		} else if (!strcmp(w, "net-yes")) {
			printf("net-yes: %d\n", immichd_net_yes());
		} else if (!strcmp(w, "look-private")) {
			const unsigned own[] = { 0x64656601u };
			immf_count is;
			struct timespec a;

			clock_gettime(CLOCK_MONOTONIC, &a);
			immf_look(&(immf_where){ own, 1, two_devices, mesh_has, dial_none }, IMM_PORT, found_none, stop_soon, &a, &is);
			printf("look-private: %d, %d known, %s\n", is.inside.greeted, is.known, !is.inside.asked ? "nobody asked" : "ASKED");
		} else if (!strcmp(w, "albums")) {
			immichd_albums_ask();
			wait_job("albums");
		} else if (!strcmp(w, "game-moved")) {
			/* A game played on the way: until the next look at the
			 * Wi-Fi, where the handheld is is not known */
			i++;
			immichd_game_begin();
			if (rename(argv[i + 1], argv[i + 2])) printf("game-moved: no shot\n");
			i += 2;
			immichd_game_end();
			wait_run();
			snprintf(g_facts.wifi, sizeof g_facts.wifi, "%s", v);
			immichd_tick(&g_facts, true);
		} else if (!strcmp(w, "wifi")) {
			i++;
			snprintf(g_facts.wifi, sizeof g_facts.wifi, "%s", v);
			immichd_tick(&g_facts, true);
		} else if (!strcmp(w, "moved")) {
			/* The network changes under a run, some files in */
			int done = 0, total = 0;

			i++;
			for (int k = 0; k < 10000 && (immichd_status(&done, &total) != IMMICHD_BUSY || done < 3); k++) usleep(1000);
			snprintf(g_facts.wifi, sizeof g_facts.wifi, "%s", v);
			immichd_tick(&g_facts, true);
		} else if (!strcmp(w, "where")) {
			long when;

			i++;
			printf("where: %s\n", (const char *const[]){ "unknown", "waits", "there", "seen", "gone" }[immichd_where(v, &when)]);
		} else if (!strcmp(w, "disconnect-only")) {
			immichd_disconnect();
		} else if (!strcmp(w, "signin-only") && i + 3 < argc) {
			static char word[128];

			snprintf(word, sizeof word, "%s", argv[i + 3]);
			immichd_sign_in(argv[i + 1], argv[i + 2], word, g_facts.wifi);
			i += 3;
		} else if (!strcmp(w, "pause")) {
			i++;
			usleep((useconds_t)atoi(v) * 1000);
		} else if (!strcmp(w, "quit")) {
			struct timespec a, b;

			clock_gettime(CLOCK_MONOTONIC, &a);
			immichd_quit();
			clock_gettime(CLOCK_MONOTONIC, &b);
			printf("quit: %ld ms\n", (long)(b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000);
		} else if (!strcmp(w, "dump")) {
			db_dump(db_dev(), stdout);
			db_dump(db_lib(), stdout);
			/* Which of Sync's groups carries it: none may */
			for (const char *const *k = (const char *const[]){ "immich.key", "immich.back.0.key", "immich.url", "immich.user", "immich.show", "immich.wifi", NULL }; *k; k++)
				printf("sync %s: %s\n", *k, syncgroups_of(false, *k) == SG_COUNT ? "never" : "IN A GROUP");
		} else if (!strcmp(w, "threads")) {
			printf("threads: %d %d %d\n", g.th_on, g.job_on, g.find_on);
		} else if (!strcmp(w, "photos")) {
			photos(v, i + 2 < argc ? atoi(argv[i + 2]) : 1);
			i += 2;
		} else if (!strcmp(w, "pictures")) {
			i++;
			pictures(atoi(v));
		} else if (!strcmp(w, "large")) {
			const uint8_t *id = g_photo[atoi(v)].id;

			i++;
			for (int t = 0; t < 2000 && !imc_has(id, true) && !imp_none(id) && !imp_offline(); t++) {
				imp_want_large(id);
				usleep(5000);
			}
			printf("large: %s\n", imc_has(id, true) ? "here" : "none");
		} else if (!strcmp(w, "leave")) {
			imp_close();
			usleep(200000);
		} else {
			printf("immichd-check: %s?\n", w);
			return 2;
		}
	}
	imp_quit();
	immichd_quit();
	db_shutdown();
	return 0;
}
