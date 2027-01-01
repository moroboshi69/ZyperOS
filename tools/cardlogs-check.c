/* SPDX-License-Identifier: GPL-3.0-only */
/* The saved logs moved off a card's top before an app gets the card
 * (src/cardlogs.h), on cards made of folders here. After every case the whole
 * card is read again: what was there is there, byte for byte, somewhere.
 *
 *   cardlogs-check SCRATCH
 */
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int stood_fsync(int fd);
#define SAFEMOVE_FSYNC(fd) stood_fsync(fd)
static int stood_no_replace(int from_dir, const char *from, int to_dir, const char *to);
#define SAFEMOVE_NO_REPLACE stood_no_replace
#include "cardlogs.h"

static int g_sync_fail;      /* the nth write out fails, 0 for none */
static bool g_no_flag;       /* a file system that does not know the flag */

static int stood_fsync(int fd)
{
	if (g_sync_fail && --g_sync_fail == 0) {
		errno = EIO;
		return -1;
	}
	return fsync(fd);
}

static int stood_no_replace(int from_dir, const char *from, int to_dir, const char *to)
{
	if (g_no_flag) {
		errno = EINVAL;
		return -1;
	}
	return safemove_no_replace(from_dir, from, to_dir, to);
}

static int fails;
#define CK(ok, ...) do { if (ok) printf("  ok   "); else { printf("  FAIL "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)

#define PACK "zyperos-logs.tar.gz"
#define LOGS "ZyperOS/logs/"

static const char *g_scratch;
static char g_card[600], g_why[CARDLOGS_WHY];
static int g_nth;

static const char *at(const char *rel)
{
	static char p[4][900];
	static int n;

	n = (n + 1) % 4;
	snprintf(p[n], sizeof p[n], "%s/%s", g_card, rel);
	return p[n];
}

static void put(const char *rel, const char *text)
{
	FILE *f = fopen(at(rel), "w");

	if (!f || fputs(text, f) < 0 || fclose(f) != 0) {
		perror(rel);
		exit(2);
	}
}

static void dir(const char *rel)
{
	if (mkdir(at(rel), 0755) != 0) {
		perror(rel);
		exit(2);
	}
}

/* Whether the plain file there says that, and nothing else */
static bool says(const char *rel, const char *text)
{
	char got[64] = "";
	struct stat st;
	FILE *f;

	if (lstat(at(rel), &st) != 0 || !S_ISREG(st.st_mode) || !(f = fopen(at(rel), "r"))) return false;
	got[fread(got, 1, sizeof got - 1, f)] = '\0';
	fclose(f);
	return strcmp(got, text) == 0;
}

static bool gone(const char *rel)
{
	struct stat st;

	return lstat(at(rel), &st) != 0 && errno == ENOENT;
}

/* A new card, with ZyperOS and a handheld's folder, and two files of the
 * player's at its top that nothing may touch */
static void card(void)
{
	snprintf(g_card, sizeof g_card, "%s/card%d", g_scratch, ++g_nth);
	if (mkdir(g_card, 0755) != 0) {
		perror(g_card);
		exit(2);
	}
	dir("ZyperOS");
	dir(".userdata");
	dir(".userdata/pixel2");
	dir(".userdata/pixel2/update");
	put("my-zyperos-logs.tar.gz", "mine");
	put("zyperos-no-start.txt", "no start");
	g_sync_fail = 0;
	g_no_flag = false;
}

static int aside(void)
{
	int r = cardlogs_aside(g_card, g_why);

	if (!says("my-zyperos-logs.tar.gz", "mine") || !says("zyperos-no-start.txt", "no start")) {
		printf("  FAIL another file at the top was touched\n");
		fails++;
	}
	return r;
}

/* The pack is at the top as it was, and the app gets no card */
static bool stays(void)
{
	return aside() == CARDLOGS_STAYS && g_why[0] && says(PACK, "old");
}

int main(int argc, char **argv)
{
	char name[64];
	bool all;
	int i;

	if (argc != 2) return 2;
	g_scratch = argv[1];
	if (mkdir(g_scratch, 0755) != 0) {
		perror(g_scratch);
		return 2;
	}

	card();
	CK(aside() == CARDLOGS_NONE && gone("ZyperOS/logs"), "no pack at the top: nothing done, and no folder made");
	put(PACK, "old");
	CK(aside() == CARDLOGS_MOVED && gone(PACK) && says(LOGS PACK, "old"), "a pack goes into ZyperOS/logs, its folder made");
	put(PACK, "second");
	CK(aside() == CARDLOGS_MOVED && gone(PACK) && says(LOGS PACK, "old") && says(LOGS "zyperos-logs-2.tar.gz", "second"),
	   "its name taken there: both are kept, the one there as it was");
	put(PACK, "third");
	CK(aside() == CARDLOGS_MOVED && says(LOGS PACK, "old") && says(LOGS "zyperos-logs-2.tar.gz", "second") &&
	   says(LOGS "zyperos-logs-3.tar.gz", "third"), "and the next one again");

	card();
	g_no_flag = true;
	dir("ZyperOS/logs");
	put(LOGS PACK, "there");
	put(PACK, "old");
	CK(aside() == CARDLOGS_MOVED && gone(PACK) && says(LOGS PACK, "there") && says(LOGS "zyperos-logs-2.tar.gz", "old"),
	   "a card whose driver has no rename that refuses a taken name: nothing written over there either");

	card();
	dir("ZyperOS/logs");
	dir(LOGS PACK);
	put(PACK, "old");
	CK(aside() == CARDLOGS_MOVED && says(LOGS "zyperos-logs-2.tar.gz", "old"), "a folder that has its name there is a taken name");

	card();
	put(PACK ".new", "half");
	CK(aside() == CARDLOGS_MOVED && gone(PACK ".new") && says(LOGS PACK ".new", "half"), "half a pack alone goes too");
	put(PACK, "old");
	put(PACK ".new", "half two");
	CK(aside() == CARDLOGS_MOVED && gone(PACK) && gone(PACK ".new") && says(LOGS PACK, "old") &&
	   says(LOGS PACK ".new", "half") && says(LOGS "zyperos-logs-2.tar.gz.new", "half two"), "and beside a whole one");

	card();
	put(PACK, "old");
	put(".userdata/pixel2/update/rollback", "1.1.2 1.1.2\n");
	CK(stays() && gone("ZyperOS/logs"), "a Roll Back waits: it stays for the version before (%s)", g_why);
	unlink(at(".userdata/pixel2/update/rollback"));
	dir(".userdata/brick");
	dir(".userdata/brick/update");
	put(".userdata/brick/update/rollback", "1.1.2 1.1.2\n");
	CK(stays(), "or on another handheld the card was in");
	unlink(at(".userdata/brick/update/rollback"));
	CK(aside() == CARDLOGS_MOVED && says(LOGS PACK, "old"), "no Roll Back any more: it goes");

	card();
	put(PACK, "old");
	put("ZyperOS/.trial", "1\n");
	CK(stays() && gone("ZyperOS/logs"), "the version is on trial: it stays (%s)", g_why);
	unlink(at("ZyperOS/.trial"));
	CK(aside() == CARDLOGS_MOVED, "off trial: it goes");

	card();
	put(PACK, "old");
	rmdir(at("ZyperOS"));
	CK(stays() && gone("ZyperOS"), "a card with no ZyperOS: it stays, and no ZyperOS is made (%s)", g_why);
	dir("Roms");
	if (symlink("Roms", at("ZyperOS")) != 0) return 2;
	CK(stays() && gone("Roms/logs"), "ZyperOS a link: not followed (%s)", g_why);

	card();
	put(PACK, "old");
	dir("Roms");
	if (symlink("../Roms", at("ZyperOS/logs")) != 0) return 2;
	CK(stays() && gone("Roms/" PACK), "its folder a link: not followed (%s)", g_why);
	unlink(at("ZyperOS/logs"));
	put("ZyperOS/logs", "a file");
	CK(stays() && says("ZyperOS/logs", "a file"), "a file where its folder goes: left as it is (%s)", g_why);

	card();
	put(PACK, "old");
	dir("ZyperOS/logs");
	for (i = 1; i <= CARDLOGS_MOST; i++) {
		snprintf(name, sizeof name, i == 1 ? LOGS PACK : LOGS "zyperos-logs-%d.tar.gz", i);
		put(name, "there");
	}
	all = stays();
	for (i = 1; i <= CARDLOGS_MOST; i++) {
		snprintf(name, sizeof name, i == 1 ? LOGS PACK : LOGS "zyperos-logs-%d.tar.gz", i);
		all = all && says(name, "there");
	}
	CK(all, "every name taken: it stays, and all %d there are as they were (%s)", CARDLOGS_MOST, g_why);

	card();
	dir(PACK);
	if (symlink("ZyperOS", at(PACK ".new")) != 0) return 2;
	CK(aside() == CARDLOGS_NONE && gone("ZyperOS/logs"), "a folder and a link by its two names are no pack");

	if (geteuid() == 0) {
		printf("  skipped: a card that is read only, its mode does not stop root\n");
	} else {
		card();
		dir("ZyperOS/logs");
		put(PACK, "old");
		chmod(g_card, 0555);
		CK(stays(), "a card that cannot be written: it stays (%s)", g_why);
		chmod(g_card, 0755);
		chmod(at(".userdata"), 0);
		CK(stays(), "a card that does not say whether a Roll Back waits: it stays (%s)", g_why);
		chmod(at(".userdata"), 0755);
	}

	card();
	dir("ZyperOS/logs");
	put(PACK, "old");
	g_sync_fail = 1;
	CK(stays(), "it cannot be written out before the move: not moved (%s)", g_why);
	g_sync_fail = 2;
	CK(aside() == CARDLOGS_MOVED && gone(PACK) && says(LOGS PACK, "old"), "the write after the move fails: it is out of sight all the same");

	cardlogs_name(name, sizeof name, 1, false);
	CK(!strcmp(name, REPORT_CARD_PACK) && !strcmp(LOGS PACK, REPORT_CARD_DIR "/" REPORT_CARD_PACK),
	   "the pack and its folder are the ones Report a Bug writes (src/reportcard.h)");

	snprintf(g_card, sizeof g_card, "%s/none", g_scratch);
	CK(cardlogs_aside(g_card, g_why) == CARDLOGS_STAYS, "no card there: none for the app (%s)", g_why);

	printf(fails ? "cardlogs-check: %d FAILED\n" : "cardlogs-check: all ok\n", fails);
	return fails != 0;
}
