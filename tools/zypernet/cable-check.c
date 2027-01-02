/* SPDX-License-Identifier: GPL-3.0-only */
/* The launcher's part of a Link Cable, for cable-check.py: the connection met,
 * looked at and cut by src/zypernet/launcher/linkway.c, with ZyperNet's real
 * program, and two bytes at a time over it as the core sends them. It says on
 * its output what changes, and takes a line at a time: "send ab", "cut".
 *
 *   zn-cable-check PROGRAM PORT OWN HOST|- NAME GAME */
#include "../../src/zypernet/launcher/linkway.h"

#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	char name[LINK_NAME_MAX], game[LINK_GAME_MAX], line[64];
	const char *said = "";
	link_met met;

	if (argc != 7) return 2;
	setvbuf(stdout, NULL, _IOLBF, 0);
	setvbuf(stdin, NULL, _IONBF, 0);
	linkway_use(argv[1], argv[2]);
	if (!linkway_meet(argv[3], strcmp(argv[4], "-") ? argv[4] : NULL, argv[5], argv[6])) return 1;
	while ((met = linkway_poll(name, sizeof name, game, sizeof game)) == LINK_MEETING) usleep(5000);
	if (met != LINK_MET) {
		puts(met == LINK_OTHER_VERSION ? "version" : "unmet");
		linkway_cut();
		return 0;
	}
	printf("linked %s|%s\n", name, game);
	for (;;) {
		struct pollfd p = { STDIN_FILENO, POLLIN, 0 };
		const int ms = linkway_fd() < 0 ? 0 : linkway_heard();
		const char *now = linkway_fd() < 0 ? "cut" : ms == LINK_CLOSED ? "closed" : ms == LINK_BROKEN ? "broken" :
		                  ms >= LINK_LOST_MS ? "lost" : ms >= 2500 ? "quiet" : "there";
		char got[2];

		if (strcmp(now, said)) puts(said = now);
		if (linkway_fd() >= 0 && recv(linkway_fd(), got, sizeof got, MSG_DONTWAIT) == sizeof got)
			printf("got %c%c\n", got[0], got[1]);
		if (poll(&p, 1, 10) != 1) continue;
		if (!fgets(line, sizeof line, stdin)) return 0;
		if (!strcmp(line, "cut\n")) linkway_cut();
		else if (!strncmp(line, "send ", 5) && send(linkway_fd(), line + 5, 2, 0) != 2) puts("not sent");
	}
}
