/* SPDX-License-Identifier: GPL-3.0-only */
/* Two real launcher sessions and brokers, using loopback and a scratch
 * library. Verify the handoff to Diatom without opening a display. */
#include "multiplayer.h"

#include <arpa/inet.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "launcher:%d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define LOOP "127.0.0.1"

static char root[] = "/tmp/zn-launch.XXXXXX";
static char helper[128], cores[128], core[256], first[256], second[256];
static mp_session host = { .fd = -1 }, guest = { .fd = -1 };
static const struct {
	const char *tag, *name, *ext, *core;
} systems[] = {
	{ "NES", "nes", "nes", "fceumm" }, { "SFC", "snes", "sfc", "snes9x2010" },
	{ "GBA", "gba", "gba", "mgba_zypernet" }, { "GB", "gb", "gb", "mgba_zypernet" },
	{ "GBC", "gbc", "gbc", "mgba_zypernet" }
};
static const char *titles[] = { "First choice 星", "Second choice" };
enum pick { SAME, DIFFERENT, MISSING, WRONG_SYSTEM };
enum abort_at { PLAY, DISCOVERY, PAIR, SEND, TAKE };

/* Stand in only for the installed executable location and port. The real
 * launcher chooses every other argument, including both selected paths. */
static int broker(int argc, char **argv)
{
	char *args[24];
	CHECK(argc + 3 <= (int)(sizeof args / sizeof args[0]));
	args[0] = getenv("ZN_TEST_EXECUTABLE");
	CHECK(args[0]);
	for (int i = 1; i < argc; i++) args[i] = argv[i];
	args[argc] = "--port";
	args[argc + 1] = getenv("ZN_TEST_PORT");
	args[argc + 2] = NULL;
	CHECK(args[argc + 1]);
	execv(args[0], args);
	return 127;
}

static void choose_port(void)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
	socklen_t n = sizeof a;
	int tcp = socket(AF_INET, SOCK_STREAM, 0), udp = socket(AF_INET, SOCK_DGRAM, 0);
	char port[8];

	CHECK(tcp >= 0 && udp >= 0 && !bind(tcp, (struct sockaddr *)&a, n));
	CHECK(!getsockname(tcp, (struct sockaddr *)&a, &n));
	CHECK(!bind(udp, (struct sockaddr *)&a, n));
	snprintf(port, sizeof port, "%u", (unsigned)ntohs(a.sin_port));
	CHECK(!setenv("ZN_TEST_PORT", port, 1));
	close(udp);
	close(tcp);
}

static void cleanup(void)
{
	mp_end(&host);
	mp_end(&guest);
	if (*first) unlink(first);
	if (*second) unlink(second);
	if (*core) unlink(core);
	if (*helper) unlink(helper);
	if (*cores) rmdir(cores);
	rmdir(root);
}

static void stop(mp_session *s)
{
	char dir[sizeof s->dir];

	strcpy(dir, s->dir);
	CHECK(*dir);
	mp_end(s);
	CHECK(!s->pid && s->fd < 0 && !*s->dir);
	CHECK(access(dir, F_OK) == -1 && errno == ENOENT);
}

static void expect(mp_session *s, mp_stage target)
{
	/* Poll the launcher's socket, including EOF. There are at most two
	 * lines per transition (e.g. TITLE then READY). */
	for (int i = 0; s->stage != target && i < 512; i++) {
		struct pollfd p = { s->fd, POLLIN, 0 };
		if (s->stage == MP_ERROR || s->stage == MP_READY ||
		    (target != MP_ERROR && (s->stage == MP_SEND || s->stage == MP_TAKE))) break;
		CHECK(poll(&p, 1, 5000) == 1);
		mp_poll(s);
	}
	if (s->stage != target)
		fprintf(stderr, "launcher: %s at stage %d, expected %d (error %d)\n",
		        s->host ? "host" : "guest", s->stage, target, s->error);
	CHECK(s->stage == target);
}

/* Same length, different final byte: the name and size cannot decide. */
static void fixture(const char *path, unsigned char last, bool create)
{
	static unsigned char bytes[32768] = { 'N', 'E', 'S', 0x1a }, got[sizeof bytes];
	FILE *f = fopen(path, create ? "wb" : "rb");
	CHECK(f);
	bytes[sizeof bytes - 1] = last;
	if (create) CHECK(fwrite(bytes, 1, sizeof bytes, f) == sizeof bytes);
	else {
		CHECK(fread(got, 1, sizeof got, f) == sizeof got && fgetc(f) == EOF && !ferror(f));
		CHECK(!memcmp(got, bytes, sizeof bytes));
	}
	CHECK(!fclose(f));
}

static void launch(mp_session *s, unsigned i, unsigned char last)
{
	mp_launch run;
	char exe[128], game[160], sock[160];
	snprintf(exe, sizeof exe, "%s/diatom", root);
	snprintf(game, sizeof game, "%s/game.%s", s->dir, systems[i].ext);
	snprintf(sock, sizeof sock, "%s/play.sock", s->dir);
	const char *expected[] = { exe, "--core", core, "--rom", game, "--zypernet",
	                           s->host ? "host" : "join", systems[i].name, "delay", sock };
	CHECK(mp_command(s, root, &run));
	CHECK(!strcmp(s->profile->tag, systems[i].tag));
	for (size_t k = 0; k < sizeof expected / sizeof *expected; k++)
		CHECK(run.argv[k] && !strcmp(run.argv[k], expected[k]));
	CHECK(!run.argv[10] && !mp_accept(s));
	struct stat st;
	CHECK(!stat(sock, &st) && S_ISSOCK(st.st_mode));
	CHECK(!stat(game, &st) && S_ISREG(st.st_mode) && !(st.st_mode & 077));
	fixture(game, last, false);
}

static void session(unsigned i, enum pick pick, enum abort_at cancel)
{
	/* Alternate the ROM under the host cursor. Two different filenames
	 * with the same bytes must skip both transfer questions. */
	const bool reverse = pick == DIFFERENT;
	const char *local = reverse ? second : first, *other = reverse ? first : second;
	const char *tag = systems[i].tag;
	const char *address = reverse ? LOOP : NULL;
	mp_launch run;

	fixture(second, pick == SAME ? 1 : 2, true);
	choose_port();
	CHECK(mp_begin(&host, root, true, tag, local, LOOP, address));
	if (cancel == DISCOVERY) { stop(&host); return; }
	if (pick == MISSING) CHECK(mp_begin(&guest, root, false, NULL, NULL, LOOP, address));
	else if (pick == WRONG_SYSTEM) CHECK(mp_begin(&guest, root, false, "SFC", second, LOOP, address));
	else CHECK(mp_begin(&guest, root, false, tag, other, LOOP, address));
	CHECK(!mp_command(&guest, root, &run) && !mp_command(&host, root, &run));
	expect(&host, MP_PAIR);
	expect(&guest, MP_PAIR);
	CHECK(strlen(host.code) == 9 && host.code[4] == ' ' && !strcmp(host.code, guest.code));
	if (cancel == PAIR) {
		stop(&host);
		expect(&guest, MP_ERROR);
		stop(&guest);
		return;
	}
	CHECK(mp_accept(&guest) && !mp_accept(&guest));
	CHECK(mp_accept(&host) && !mp_accept(&host));
	if (pick != SAME) {
		expect(&host, MP_SEND);
		CHECK(host.bytes == 32768 && !mp_command(&host, root, &run));
		if (cancel == SEND) {
			stop(&guest);
			expect(&host, MP_ERROR);
			stop(&host);
			return;
		}
		CHECK(mp_accept(&host) && !mp_accept(&host));
		expect(&guest, MP_TAKE);
		CHECK(!strcmp(guest.title, titles[reverse]));
		CHECK(guest.bytes == host.bytes && !mp_command(&guest, root, &run));
		if (cancel == TAKE) {
			stop(&host);
			expect(&guest, MP_ERROR);
			stop(&guest);
			return;
		}
		CHECK(mp_accept(&guest) && !mp_accept(&guest));
	}
	expect(&guest, MP_READY);
	expect(&host, MP_READY);
	CHECK(!strcmp(guest.title, titles[reverse]));
	CHECK(strcmp(guest.dir, host.dir));
	launch(&host, i, reverse ? 2 : 1);
	launch(&guest, i, reverse ? 2 : 1);
	stop(&guest);
	stop(&host);
	fixture(first, 1, false);
	fixture(second, pick == SAME ? 1 : 2, false);
}

int main(int argc, char **argv)
{
	if (argc > 1 && (!strcmp(argv[1], "--host") || !strcmp(argv[1], "--join"))) return broker(argc, argv);
	char self[PATH_MAX], path[PATH_MAX];
	CHECK(argc == 2 && realpath(argv[0], self) && realpath(argv[1], path));
	CHECK(!setenv("ZN_TEST_EXECUTABLE", path, 1) && mkdtemp(root));
	CHECK(!atexit(cleanup));
	snprintf(cores, sizeof cores, "%s/cores", root);
	snprintf(helper, sizeof helper, "%s/zypernet", root);
	CHECK(!mkdir(cores, 0700) && !symlink(self, helper));
	for (unsigned i = 0; i < sizeof systems / sizeof *systems; i++) {
		snprintf(core, sizeof core, "%s/%s_libretro.so", cores, systems[i].core);
		snprintf(first, sizeof first, "%s/%s.%s", root, titles[0], systems[i].ext);
		snprintf(second, sizeof second, "%s/%s.%s", root, titles[1],
		         !strcmp(systems[i].tag, "GB") ? "sfc" : systems[i].ext);
		fixture(core, 3, true);
		fixture(first, 1, true);
		if (!strcmp(systems[i].tag, "GB")) {
			session(i, WRONG_SYSTEM, PLAY);
			CHECK(!unlink(second));
			snprintf(second, sizeof second, "%s/%s.gb", root, titles[1]);
		}
		session(i, SAME, PLAY);
		session(i, DIFFERENT, PLAY);
		session(i, MISSING, PLAY);
		if (!i) for (int step = DISCOVERY; step <= TAKE; step++) session(i, DIFFERENT, (enum abort_at)step);
		CHECK(!unlink(first) && !unlink(second) && !unlink(core));
	}
	puts("zypernet launcher: ok");
	return 0;
}
