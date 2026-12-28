/* SPDX-License-Identifier: GPL-3.0-only */
/* Share Games' sending end on the host (src/share.h), over a scratch card,
 * for tools/share-check.py.
 *
 *     build-native/share-send CARD NAME TO_ADDR GAME... [bios=REL:FOLDER...]
 *     build-native/share-send CARD NAME TO_ADDR [card2=DIR] path=PATH...
 *
 * A GAME is FOLDER:TAG:FILE:TITLE (its name, the stem its art goes by, is
 * its file's stem). It looks for the other one first (WHO to TO_ADDR too,
 * on ZYPEROS_SHARE_PORT) and prints "near NAME ADDR" when it answers, then
 * sends the games' files and their art (src/sendplan.h) and prints a line
 * at each change: "stage NAME", "row STATE DONE/BYTES TITLE KIND PLACE";
 * "end STAGE" when it is over, after "why refused" or "why no-answer" for one
 * that failed. With "path=" it sends plain files and
 * folders (share_send_paths), each PATH under CARD or, with a slash first,
 * as it is; "card2=DIR" is the second card's mount. Paths that are refused
 * print "refused WHY" and "end not-sent". With "judge" the paths are judged
 * first, as Send To does when it opens ("judged WHY"), and sent after a line
 * on stdin. A line on stdin: "stop" (after
 * this game), "cancel" (now), "addr ADDR" (the other one is there now). No SDL.
 *
 *     build-native/share-send broadcasts
 *
 * prints "bcast ADDR" for each address Send To asks who is there on, then
 * "if NAME UP LOOPBACK BROADCAST ADDR ITS_BROADCAST" for each IPv4 address
 * of this machine.
 *
 *     build-native/share-send open UID GID MODE file|folder
 *
 * prints "open" or "closed": whether one of that owner, that group and that
 * mode (octal) may go (src/shareopen.h).
 *
 *     build-native/share-send listed NAME ENTRY...
 *
 * prints "listed" or "not listed": whether a folder that lists the ENTRYs has
 * NAME, for a step of a path to send (share_list_has). */
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/card2io.h"
#include "../src/i18n.h"
#include "../src/share.h"
#include "../src/shareopen.h"

static const char *const STAGE[] = { "idle", "looking", "offering", "asking", "moving", "held", "done",
                                     "stopped", "refused", "failed" };
static const char *const STATE[] = { "wait", "moving", "in", "skipped", "left" };
static const char *const KIND[] = { "new", "checking", "same", "other", "no-room", "bios", "refused" };
static const char *const WHY[] = { "none", "busy", "place", "name", "twice", "many", "empty", "failed" };

int main(int argc, char **argv)
{
	static sp_list lists[SHARE_GAMES];
	static char keys[SHARE_GAMES][4][512], babs[16][1024], brel[16][256], bfolder[16][64];
	share_game games[SHARE_GAMES];
	share_bios bios[16];
	share_near near[SHARE_NEAR], *to = NULL;
	struct pollfd in = { .fd = 0, .events = POLLIN };
	static char said[32768], now_said[32768], pabs[SHARE_GAMES + 2][1024];
	const char *paths[SHARE_GAMES + 2];
	char roms[1024], saves[1024], states[1024], shared[1024];
	int ng = 0, nb = 0, nn = 0, np = 0;
	bool judge = false;
	share_recv_cfg cfg;
	gd_card card;

	/* "broadcasts": where Send To asks who is there (share_broadcasts), and
	 * this machine's IPv4 addresses as getifaddrs gives them, for the check
	 * to hold the one to the other */
	if (argc == 2 && !strcmp(argv[1], "broadcasts")) {
		char to[16][16];
		struct ifaddrs *all = NULL;
		int n = share_broadcasts(to, 16);

		for (int i = 0; i < n; i++) printf("bcast\t%s\n", to[i]);
		if (getifaddrs(&all) != 0) return 1;
		for (struct ifaddrs *a = all; a; a = a->ifa_next) {
			char addr[16] = "-", brd[16] = "-";

			if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
			inet_ntop(AF_INET, &((struct sockaddr_in *)a->ifa_addr)->sin_addr, addr, sizeof addr);
			if ((a->ifa_flags & IFF_BROADCAST) && a->ifa_broadaddr)
				inet_ntop(AF_INET, &((struct sockaddr_in *)a->ifa_broadaddr)->sin_addr, brd, sizeof brd);
			printf("if\t%s\t%d\t%d\t%d\t%s\t%s\n", a->ifa_name, !!(a->ifa_flags & IFF_UP),
			       !!(a->ifa_flags & IFF_LOOPBACK), !!(a->ifa_flags & IFF_BROADCAST), addr, brd);
		}
		freeifaddrs(all);
		return 0;
	}
	if (argc > 2 && !strcmp(argv[1], "listed")) {
		static char names[4096];
		size_t len = 0;

		for (int i = 3; i < argc && len + strlen(argv[i]) + 1 <= sizeof names; i++) {
			memcpy(names + len, argv[i], strlen(argv[i]) + 1);
			len += strlen(argv[i]) + 1;
		}
		puts(share_list_has(names, len, argv[2]) ? "listed" : "not listed");
		return 0;
	}
	if (argc == 6 && !strcmp(argv[1], "open")) {
		struct stat st = { 0 };

		st.st_uid = (uid_t)atoi(argv[2]);
		st.st_gid = (gid_t)atoi(argv[3]);
		st.st_mode = (mode_t)strtoul(argv[4], NULL, 8) | (!strcmp(argv[5], "folder") ? S_IFDIR : S_IFREG);
		puts(share_open_to(&st) ? "open" : "closed");
		return 0;
	}
	if (argc < 5) {
		fprintf(stderr, "usage: %s CARD NAME TO_ADDR FOLDER:TAG:FILE:TITLE... [bios=REL:FOLDER]\n", argv[0]);
		return 2;
	}
	snprintf(roms, sizeof roms, "%s/Roms", argv[1]);
	snprintf(saves, sizeof saves, "%s/Saves", argv[1]);
	snprintf(states, sizeof states, "%s/.userdata/shared/.zyperos", argv[1]);
	memset(&card, 0, sizeof card);
	card.roms = roms;
	card.saves = saves;
	card.states = states;
	/* This card's folders, for the place of each path */
	i18n_set(LANG_EN);
	snprintf(shared, sizeof shared, "%s/.userdata/shared", argv[1]);
	memset(&cfg, 0, sizeof cfg);
	cfg.roms = roms;
	cfg.card = argv[1];
	cfg.shared = shared;
	share_recv_init(&cfg);
	for (int i = 4; i < argc; i++) {
		if (!strncmp(argv[i], "card2=", 6)) {
			card2io_mount(argv[i] + 6);
			continue;
		}
		if (!strcmp(argv[i], "judge")) { judge = true; continue; }
		if (!strncmp(argv[i], "path=", 5)) {
			if (np >= SHARE_GAMES + 2) continue;
			if (argv[i][5] == '/') snprintf(pabs[np], sizeof pabs[np], "%s", argv[i] + 5);
			else snprintf(pabs[np], sizeof pabs[np], "%s/%s", argv[1], argv[i] + 5);
			paths[np] = pabs[np];
			np++;
			continue;
		}
		if (!strncmp(argv[i], "bios=", 5) && nb < 16) {
			char *c = strchr(argv[i] + 5, ':');

			if (!c) continue;
			snprintf(brel[nb], sizeof brel[nb], "%.*s", (int)(c - argv[i] - 5), argv[i] + 5);
			snprintf(bfolder[nb], sizeof bfolder[nb], "%s", c + 1);
			snprintf(babs[nb], sizeof babs[nb], "%s/Bios/%s", argv[1], brel[nb]);
			bios[nb] = (share_bios){ brel[nb], babs[nb], bfolder[nb] };
			nb++;
			continue;
		}
		if (ng >= SHARE_GAMES) break;
		{
			char *p = argv[i];
			gd_game g;
			char stem[512];

			for (int k = 0; k < 4; k++) {
				char *c = k < 3 ? strchr(p, ':') : NULL;

				snprintf(keys[ng][k], sizeof keys[ng][k], "%.*s", c ? (int)(c - p) : (int)strlen(p), p);
				if (c) p = c + 1;
			}
			snprintf(stem, sizeof stem, "%s", strrchr(keys[ng][2], '/') ? strrchr(keys[ng][2], '/') + 1 : keys[ng][2]);
			if (strrchr(stem, '.')) *strrchr(stem, '.') = '\0';
			memset(&g, 0, sizeof g);
			g.folder = keys[ng][0];
			g.tag = keys[ng][1];
			g.file = keys[ng][2];
			g.name = stem;
			g.core = strcmp(keys[ng][0], "Ports") ? "" : "port";   /* its plan is a port's */
			g.exts = "";
			if (!sp_list_make(&card, &g, SP_GAME_AND_ART, &lists[ng])) {
				printf("refused\t%s\t%s\n", keys[ng][2], lists[ng].bad);
				return 3;
			}
			games[ng] = (share_game){ keys[ng][3], keys[ng][0], keys[ng][1], keys[ng][2], &lists[ng] };
			ng++;
		}
	}
	share_look(true, argv[2], argv[3]);
	/* The one at TO_ADDR. On this machine the receiver may answer the
	 * broadcast at its network's address too, and first: that one only
	 * where TO_ADDR says nothing for a second more */
	for (int t = 0, more = 20; t < 100 && !to && more; t++) {
		nn = share_near_list(near, SHARE_NEAR);
		for (int i = 0; i < nn && !to; i++) if (!strcmp(near[i].addr, argv[3])) to = &near[i];
		if (nn && !to) more--;
		if (!to) usleep(50 * 1000);
	}
	share_look(false, NULL, NULL);
	if (!nn) { printf("end\tnobody\n"); return 1; }
	if (!to) to = &near[0];
	printf("near\t%s\t%s\n", to->name, to->addr);
	fflush(stdout);
	if (np) {
		share_refusal why = SHN_NONE;
		share_card2 card = { 0 };

		/* The launcher judges as Send To opens, and sends once a handheld
		 * is chosen */
		if (judge) {
			char go[64];

			printf("judged\t%s\n", WHY[share_paths_judge(paths, np, &card)]);
			fflush(stdout);
			if (read(0, go, sizeof go) <= 0) return 1;
		}
		if (!share_send_paths(argv[2], to->name, to->addr, paths, np, judge ? &card : NULL, &why)) {
			printf("refused\t%s\nend\tnot-sent\n", WHY[why]);
			return 1;
		}
	} else if (!share_send(argv[2], to->name, to->addr, games, ng, bios, nb)) {
		printf("end\tnot-sent\n");
		return 1;
	}
	for (;;) {
		share_send_view v;
		int k = 0;

		share_send_now(&v);
		k += snprintf(now_said + k, sizeof now_said - (size_t)k, "stage\t%s\n", STAGE[v.stage]);
		for (int r = 0; r < v.nrows && k < (int)sizeof now_said - 400; r++)
			k += snprintf(now_said + k, sizeof now_said - (size_t)k, "row\t%s\t%llu/%llu\t%s\t%s\t%s\n",
			              STATE[v.rows[r].state], v.stage >= SS_DONE ? v.rows[r].done : 0, v.rows[r].bytes,
			              v.rows[r].title, KIND[v.rows[r].kind], v.rows[r].place);
		if (strcmp(now_said, said)) {
			snprintf(said, sizeof said, "%s", now_said);
			fputs(said, stdout);
			printf("--\n");
			fflush(stdout);
		}
		if (v.stage >= SS_DONE) {
			if (v.stage == SS_FAILED) printf("why\t%s\n", v.why == SFL_REFUSED ? "refused" : "no-answer");
			printf("end\t%s\n", STAGE[v.stage]);
			share_send_forget();
			return v.stage == SS_DONE ? 0 : 4;
		}
		if (poll(&in, 1, 20) > 0) {
			char b[64];
			ssize_t r = read(0, b, sizeof b - 1);

			if (r > 0) {
				b[r] = '\0';
				if (!strncmp(b, "addr ", 5)) {
					b[strcspn(b, "\n")] = '\0';
					share_send_addr(b + 5);
				} else
				if (strstr(b, "cancel")) share_send_stop(true);
				else if (strstr(b, "stop")) share_send_stop(false);
			}
		}
	}
}
