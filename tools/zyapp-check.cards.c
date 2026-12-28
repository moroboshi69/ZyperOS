/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-zyapp, the part for what an app with the card permission asks
 * the system to change on a card (src/cardask.h, src/carddo.h): the request
 * as it comes out of the pipe, the names held to their rules, the list of
 * BIOS names, and the doer itself on a card made here. No mount and no
 * right is needed for any of it, so it runs on any computer, under the
 * sanitizers where the compiler has them; the same doer inside zyapp's
 * keeper, with the app's view on a stage, is the root half's
 * (tools/zyapp-check.sh).
 *
 * The card made here has two folders: `top`, the card as the system has
 * it, and `view`, the card as the app's box has it, which on a handheld
 * are one card seen two ways. Here they are two, so a file found in the
 * wrong one shows: a change is made in `top`, and a file to copy is looked
 * for in `view` alone.
 *
 * Every row of the doer runs twice where the kernel has openat2: with it,
 * and a part at a time as a kernel before Linux 5.6 walks (by_parts). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "cardask.h"
#include "carddo.h"
#include "cardown.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif

static int fails;

static void check(int ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}

/* ---- The request ---- */

static struct cardask asked(int what, int card, bool replace, uint32_t id, const char *a, const char *b)
{
	struct cardask ask;

	memset(&ask, 0, sizeof ask);
	ask.what = what;
	ask.card = card;
	ask.replace = replace;
	ask.id = id;
	snprintf(ask.a, sizeof ask.a, "%s", a);
	snprintf(ask.b, sizeof ask.b, "%s", b);
	return ask;
}

static void requests(void)
{
	unsigned char rec[CARDASK_RECORD], bad[CARDASK_RECORD], said[CARDASK_SAID];
	struct cardask ask, got;
	uint32_t id;
	int result, ok, i;

	printf("a request, as it comes out of the pipe\n");
	ask = asked(CARDASK_RENAME, 1, false, 0x01020304u, "My Comics", "Comics");
	ok = cardask_write(&ask, rec) && rec[0] == CARDASK_MARK && rec[1] == CARDASK_RENAME && rec[2] == 1 && rec[3] == 0 &&
	     rec[4] == 4 && rec[5] == 3 && rec[6] == 2 && rec[7] == 1 && !memcmp(rec + CARDASK_A, "My Comics\0", 10) &&
	     !memcmp(rec + CARDASK_B, "Comics\0", 7) && cardask_read(rec, &got) && got.what == CARDASK_RENAME &&
	     got.card == 1 && !got.replace && got.id == 0x01020304u && !strcmp(got.a, "My Comics") && !strcmp(got.b, "Comics");
	check(ok && CARDASK_RECORD <= 4096,
	      "a rename on the second card: 1024 bytes (under PIPE_BUF, so one write is whole), read back field for field");
	ask = asked(CARDASK_BIOS_PUT, 0, true, 7, "dc/dc_boot.bin", "Downloads/Dreamcast/dc_boot.bin");
	check(cardask_write(&ask, rec) && rec[3] == CARDASK_REPLACE && cardask_read(rec, &got) && got.replace &&
	      !strcmp(got.a, "dc/dc_boot.bin") && !strcmp(got.b, "Downloads/Dreamcast/dc_boot.bin"),
	      "a BIOS file put, one that may take another's place: its name and the path of the file to copy");
	ok = 1;
	for (i = CARDASK_MAKE; i <= CARDASK_BIOS_REMOVE; i++) {
		ask = asked(i, 0, false, 9, "x", i == CARDASK_RENAME || i == CARDASK_BIOS_PUT ? "y" : "");
		if (!cardask_write(&ask, rec) || !cardask_read(rec, &got) || got.what != i) ok = 0;
	}
	check(ok, "each of the five kinds written and read");

	/* What is dropped: one field wrong at a time, on a good record */
	ask = asked(CARDASK_MAKE, 0, false, 9, "Comics", "");
	cardask_write(&ask, rec);
#define DROPPED(change, row) \
	do { \
		memcpy(bad, rec, sizeof bad); \
		change; \
		check(!cardask_read(bad, &got) && got.what == 0 && got.id == 0 && !got.a[0], row); \
	} while (0)
	DROPPED(bad[0] = 0x5a, "another mark (the motor's): dropped, and nothing of it kept");
	DROPPED(bad[1] = 0, "no kind: dropped");
	DROPPED(bad[1] = CARDASK_MOVED + 1, "a kind past the last: dropped");
	DROPPED(bad[2] = 2, "a third card: dropped");
	DROPPED(bad[3] = CARDASK_REPLACE, "\"replace\" on a folder to make: dropped");
	DROPPED(bad[3] = 2, "a flag that is none: dropped");
	DROPPED(memset(bad + 4, 0, 4), "the number 0: dropped");
	DROPPED(bad[CARDASK_A] = 0, "no name: dropped");
	DROPPED(bad[CARDASK_A + 20] = 'x', "a byte after the name's end: dropped");
	DROPPED(memset(bad + CARDASK_A, 'n', CARDASK_A_ROOM), "a name with no end in its room: dropped");
	DROPPED(memset(bad + CARDASK_A, 'n', CARDASK_NAME_MAX + 1); bad[CARDASK_A + CARDASK_NAME_MAX + 1] = 0,
	        "that is in fact the same: a name of 256 bytes has no end");
	DROPPED(bad[CARDASK_B] = 'y', "a second text where a folder to make has none: dropped");
	DROPPED(bad[CARDASK_RECORD - 1] = 'y', "a byte at the record's very end: dropped");
	DROPPED(bad[1] = CARDASK_RENAME, "a rename with no new name: dropped");
	DROPPED(bad[1] = CARDASK_BIOS_PUT, "a BIOS file to put with no file to copy: dropped");
	DROPPED(bad[1] = CARDASK_BIOS_REMOVE; bad[2] = 1, "a BIOS file to remove on the second card, which has no Bios the system reads: dropped");
	DROPPED(bad[1] = CARDASK_RENAME; memset(bad + CARDASK_B, 'n', CARDASK_NAME_MAX + 1),
	        "a rename to a name of more than 255 bytes: dropped");
#undef DROPPED
	memset(bad, 0, sizeof bad);
	check(!cardask_read(bad, &got), "1024 zeros: dropped");
	memset(bad, 0xff, sizeof bad);
	check(!cardask_read(bad, &got), "1024 bytes of 0xff: dropped");

	cardask_said(said, 0xa1b2c3d4u, CARDASK_NOT_EMPTY);
	check(said[0] == CARDASK_SAID_MARK && said[1] == CARDASK_NOT_EMPTY && !said[2] && !said[3] && said[4] == 0xd4 &&
	      said[7] == 0xa1 && cardask_said_read(said, &id, &result) && id == 0xa1b2c3d4u && result == CARDASK_NOT_EMPTY,
	      "an answer: 8 bytes, the mark, the result, the request's number");
	said[1] = CARDASK_RESULTS;
	ok = !cardask_said_read(said, &id, &result);
	said[1] = 0;
	said[0] = CARDASK_MARK;
	ok = ok && !cardask_said_read(said, &id, &result);
	check(ok, "an answer with a result past the last, or a request's mark: none");
	{
		unsigned char far_rec[CARDASK_FAR];
		uint32_t done = 0, total = 0;

		cardask_far(far_rec, 0xa1b2c3d4u, 524288, 2097152);
		check(far_rec[0] == CARDASK_FAR_MARK && !far_rec[1] && !far_rec[2] && !far_rec[3] && far_rec[4] == 0xd4 && far_rec[7] == 0xa1 &&
		      far_rec[8] == 0 && far_rec[10] == 0x08 && far_rec[14] == 0x20 && cardask_far_read(far_rec, &id, &done, &total) &&
		      id == 0xa1b2c3d4u && done == 524288 && total == 2097152 && CARDASK_FAR_MARK != CARDASK_SAID_MARK,
		      "how far a copy is: 16 bytes, a mark that is no answer's, the request's number, the bytes copied and the bytes there are");
		cardask_far(far_rec, 7, 9, 8);
		ok = !cardask_far_read(far_rec, &id, &done, &total);
		cardask_far(far_rec, 0, 1, 8);
		ok = ok && !cardask_far_read(far_rec, &id, &done, &total);
		cardask_far(far_rec, 7, 1, 8);
		far_rec[0] = CARDASK_SAID_MARK;
		check(ok && !cardask_far_read(far_rec, &id, &done, &total), "one that is further than its end, of no request, or an answer's mark: none");
	}
	ok = 1;
	for (i = 0; i < CARDASK_RESULTS; i++)
		if (!cardask_result_text(i)[0] || !strcmp(cardask_result_text(i), "no result")) ok = 0;
	check(ok && !strcmp(cardask_result_text(CARDASK_RESULTS), "no result"), "each result has its words for a log");
}

/* ---- The names ---- */

/* The short name FAT gives a long one: its first six characters that a
 * short name takes, in capitals, "~1", and three of what is after its last
 * dot */
static void fat_short(const char *name, char out[16])
{
	const char *dot = strrchr(name, '.');
	size_t n = 0, i;

	if (dot == name) dot = NULL;
	for (i = 0; name[i] && (!dot || name + i < dot) && n < 6; i++) {
		char c = name[i];

		if (c == ' ' || c == '.') continue;
		out[n++] = c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
	}
	out[n++] = '~';
	out[n++] = '1';
	if (dot && dot[1]) {
		out[n++] = '.';
		for (i = 1; dot[i] && i <= 3; i++) out[n++] = dot[i] >= 'a' && dot[i] <= 'z' ? (char)(dot[i] - 32) : dot[i];
	}
	out[n] = '\0';
}

static void names(void)
{
	static const char *const FREE[] = {
		"Comics", "My Photos", "fotos 2024", "\303\234bung", "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e", "a.b", "Roms 2",
		"ZyperOSS", "ZyperOS2", "x~y", "REPORT~A", "Appss", "Bio", "LongerThanEight~1", "A~1.JPEG", "com0", "Con2",
		"Received", "my.tar.gz",
	};
	static const char *const BAD[] = {
		"", "a/b", "a\\b", "a:b", "a*b", "a?b", "a\"b", "a<b", "a>b", "a|b", "a\nb", "a\tb", "a\x7f", " lead", "trail ",
		"dot.", "two..", "\xff", "caf\xe9", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe6\x97",
		"DEVELO~1", "ZYPERO~1.NEX", "A~1", "EMUL~12", "develo~1", "X~9.TXT",
	};
	static const char *const OWN[] = {
		".hidden", ".", "..", ".userdata", "ZyperOS", "zyperos", "ZYPEROS", "ZyperOS.next", "zyperos.PREV",
		"ZyperOS.anything at all", "CON", "nul", "Com1", "LPT9", "aux", "PRN",
	};
#define X(n) n,
	static const char *const TABLE[] = { CARDOWN_HIDDEN_NAMES(X) CARDOWN_STEMS(X) CARDOWN_KEPT_NAMES(X)
		                             CARDOWN_GAMES_NAMES(X) CARDOWN_SHELF_NAMES(X) CARDOWN_LITTER_NAMES(X) };
#undef X
	char name[CARDASK_NAME_MAX + 8], twin[16];
	size_t i, k;
	int ok;

	printf("a name at a card's top\n");
	ok = 1;
	for (i = 0; i < sizeof FREE / sizeof FREE[0]; i++)
		if (cardask_name_new(FREE[i]) != CARDASK_NAME_OK || cardask_name_there(FREE[i]) != CARDASK_NAME_OK) {
			printf("       \"%s\" is not taken\n", FREE[i]);
			ok = 0;
		}
	check(ok, "the player's own: a word, two, letters of any language, a dot inside, a name that only starts like "
	          "the system's, a ~ that is no short name's");
	ok = 1;
	for (i = 0; i < sizeof BAD / sizeof BAD[0]; i++)
		if (cardask_name_new(BAD[i]) != CARDASK_NAME_BAD) {
			printf("       \"%s\" as a new name is %d\n", BAD[i], (int)cardask_name_new(BAD[i]));
			ok = 0;
		}
	check(ok, "no new name: none, a path, each of \" * / : < > ? \\ |, a control character, a space at either end, "
	          "a dot at the end, bytes that are no UTF-8 (a lone byte, a too long form, half a pair, past the last "
	          "character, one cut short), and the shape of a FAT short name with a number");
	memset(name, 'n', sizeof name);
	name[CARDASK_NAME_MAX] = '\0';
	ok = cardask_name_new(name) == CARDASK_NAME_OK && cardask_name_there(name) == CARDASK_NAME_OK;
	name[CARDASK_NAME_MAX] = 'n';
	name[CARDASK_NAME_MAX + 1] = '\0';
	check(ok && cardask_name_new(name) == CARDASK_NAME_BAD && cardask_name_there(name) == CARDASK_NAME_BAD &&
	      cardask_name_new(NULL) == CARDASK_NAME_BAD && cardask_name_there(NULL) == CARDASK_NAME_BAD &&
	      cardask_name_there("") == CARDASK_NAME_BAD && cardask_name_there("a/b") == CARDASK_NAME_BAD,
	      "255 bytes is a name, 256 is not; no name and a path are none there either");
	ok = 1;
	for (i = 0; i < sizeof OWN / sizeof OWN[0]; i++)
		if (cardask_name_new(OWN[i]) != CARDASK_NAME_OWN || cardask_name_there(OWN[i]) != CARDASK_NAME_OWN) {
			printf("       \"%s\" is not the system's\n", OWN[i]);
			ok = 0;
		}
	check(ok && cardask_name_new("ZyperOS.") != CARDASK_NAME_OK && cardask_name_there("ZyperOS.") == CARDASK_NAME_OWN,
	      "the system's: every dot name, ZyperOS in any case and with a dot and anything after it or nothing, and "
	      "the names Windows keeps for a device");
	/* Every name of the one table, as it is, in capitals and in small
	 * letters; and the short name FAT would keep beside it */
	ok = 1;
	for (i = 0; i < sizeof TABLE / sizeof TABLE[0]; i++) {
		int c;

		for (c = 0; c < 3; c++) {
			snprintf(name, sizeof name, "%s", TABLE[i]);
			for (k = 0; name[k] && c; k++) {
				if (c == 1 && name[k] >= 'a' && name[k] <= 'z') name[k] = (char)(name[k] - 32);
				if (c == 2 && name[k] >= 'A' && name[k] <= 'Z') name[k] = (char)(name[k] + 32);
			}
			if (cardask_name_new(name) != CARDASK_NAME_OWN || cardask_name_there(name) != CARDASK_NAME_OWN) {
				printf("       \"%s\" is not the system's\n", name);
				ok = 0;
			}
		}
	}
	check(ok && sizeof TABLE / sizeof TABLE[0] >= 20,
	      "every name of the one table (src/cardown.h: hidden, kept, a games root, the system's folders of the "
	      "player's files), in three cases: never a new name, never one to rename or remove");
	ok = 1;
	for (i = 0; i < sizeof TABLE / sizeof TABLE[0] + 3; i++) {
		static const char *const more[] = { "ZyperOS.next", "ZyperOS.prev", ".userdata" };
		const char *of = i < sizeof TABLE / sizeof TABLE[0] ? TABLE[i] : more[i - sizeof TABLE / sizeof TABLE[0]];

		/* A name of eight or fewer with no dot is its own short name */
		if (strlen(of) <= 8 && !strchr(of, '.') && !strchr(of, ' ')) continue;
		fat_short(of, twin);
		if (cardask_name_new(twin) == CARDASK_NAME_OK) {
			printf("       \"%s\", the short name of %s, is taken as a new name\n", twin, of);
			ok = 0;
		}
	}
	check(ok && cardask_short_twin("DEVELO~1") && cardask_short_twin("ZYPERO~1.NEX") && cardask_short_twin("SY1234~1") &&
	      !cardask_short_twin("Developer") && !cardask_short_twin("NINECHARS~1") &&
	      !cardask_short_twin("A~1.JPEG") && !cardask_short_twin("A~B"),
	      "the short name FAT keeps beside each of the system's long names (DEVELO~1, EMULAT~1, ZYPERO~1.NEX, "
	      "SCREEN~1, USERDA~1): no new name on any card, whatever filesystem it has");
}

static void bios_names(void)
{
	static const char *const NOT[] = {
		"", "scph5501", "scph5501.bin.bak", "x/scph5501.bin", "dc", "dc/", "dc_boot.bin", "dc\\dc_boot.bin",
		"../scph5501.bin", "/scph5501.bin", "Bios/scph5501.bin", "PICO-8/pico8_64", "pico-8/pico8.dat", "PICO-8",
		"freej2me_plus-lr.jar", "FREEJ2ME_plus_runtime/bin/java", "freej2me_plus_runtime_linux-arm64.tar.gz",
		"scummvm/extra/x", "anything.exe",
	};
	char name[64];
	size_t i, k;
	int ok = cardask_bios_count() >= 12, n;

	printf("the BIOS names\n");
	for (n = 0; n < cardask_bios_count(); n++) {
		const char *listed = cardask_bios_name(n), *slash = strchr(listed, '/');

		snprintf(name, sizeof name, "%s", listed);
		for (k = 0; name[k]; k++)
			if (name[k] >= 'a' && name[k] <= 'z') name[k] = (char)(name[k] - 32);
		if (cardask_bios(listed) != n || cardask_bios(name) != n || !cardask_bios_system(n) ||
		    !cardask_bios_system(n)[0] || cardask_bios_runs(listed) || (slash && strchr(slash + 1, '/')) ||
		    cardask_name_new(slash ? slash + 1 : listed) == CARDASK_NAME_BAD) {
			printf("       %s is not a name of the list as it stands\n", listed);
			ok = 0;
		}
	}
	check(ok && cardask_bios("scph5501.bin") >= 0 && !strcmp(cardask_bios_system(cardask_bios("SCPH5501.BIN")), "PlayStation") &&
	      cardask_bios("DC/DC_BOOT.BIN") >= 0 && cardask_bios("bios7.bin") >= 0 &&
	      !strcmp(cardask_bios_system(cardask_bios("firmware.bin")), "Nintendo DS") &&
	      !cardask_bios_name(-1) && !cardask_bios_name(cardask_bios_count()) && !cardask_bios_system(-1),
	      "every name config/systems.cfg lists as a BIOS, in any case, with the system it is for: a file's name, or "
	      "one folder's and a file's");
	ok = 1;
	for (i = 0; i < sizeof NOT / sizeof NOT[0]; i++)
		if (cardask_bios(NOT[i]) >= 0) {
			printf("       \"%s\" is taken for a BIOS name\n", NOT[i]);
			ok = 0;
		}
	check(ok && cardask_bios(NULL) < 0 && cardask_bios_runs("PICO-8/pico8_64") && cardask_bios_runs("pico-8") &&
	      cardask_bios_runs("FreeJ2ME_plus-lr.jar") && !cardask_bios_runs("pico") && !cardask_bios_runs("scph5501.bin"),
	      "and no other: a name with more after it, a path, another folder, and never one in a place of Bios the "
	      "system runs programs from (your PICO-8, the J2ME runtime)");
	check(cardask_path_ok("a") && cardask_path_ok("Downloads/Dreamcast/dc_boot.bin") && cardask_path_ok("a b/.c/d..e") &&
	      !cardask_path_ok("") && !cardask_path_ok(NULL) && !cardask_path_ok("/a") && !cardask_path_ok("a/") &&
	      !cardask_path_ok("a//b") && !cardask_path_ok("a/./b") && !cardask_path_ok("a/../b") && !cardask_path_ok("..") &&
	      !cardask_path_ok(".") && !cardask_path_ok("../a"),
	      "the path of a file to copy: parts under its card's top, never from /, never a step up or one that stands still");
}

/* ---- The doer, on a card made here ---- */

static char T[96];          /* the scratch folder */
static char top[3][128], view[2][128];   /* the two cards as the system and the app have them; a card whose Bios is a link */
static char layers[2048];   /* what was done to the app's view, in order */

static const char *at(const char *rel)
{
	static char path[8][400];
	static int turn;
	char *p = path[turn++ % 8];

	snprintf(p, sizeof path[0], "%s/%s", T, rel);
	return p;
}

static bool put(const char *rel, const char *text)
{
	FILE *f = fopen(at(rel), "w");

	if (!f) return false;
	fputs(text, f);
	return fclose(f) == 0;
}

static const char *reads(const char *rel)
{
	static char text[4][256];
	static int turn;
	char *t = text[turn++ % 4];
	FILE *f = fopen(at(rel), "r");
	size_t n;

	t[0] = '\0';
	if (!f) return "(none)";
	n = fread(t, 1, sizeof text[0] - 1, f);
	t[n] = '\0';
	fclose(f);
	return t;
}

static bool is_dir(const char *rel)
{
	struct stat st;

	return lstat(at(rel), &st) == 0 && S_ISDIR(st.st_mode);
}

static bool is_link(const char *rel)
{
	struct stat st;

	return lstat(at(rel), &st) == 0 && S_ISLNK(st.st_mode);
}

static bool there(const char *rel)
{
	struct stat st;

	return lstat(at(rel), &st) == 0;
}

/* Whether the folder lists an entry of exactly this spelling */
static bool spelled(const char *dir, const char *name)
{
	DIR *d = opendir(at(dir));
	struct dirent *e;
	bool is = false;

	if (!d) return false;
	while (!is && (e = readdir(d))) is = strcmp(e->d_name, name) == 0;
	closedir(d);
	return is;
}

/* How many entries of the folder have `part` in their name */
static int named(const char *dir, const char *part)
{
	DIR *d = opendir(at(dir));
	struct dirent *e;
	int n = 0;

	if (!d) return -1;
	while ((e = readdir(d))) n += strstr(e->d_name, part) != NULL;
	closedir(d);
	return n;
}

/* A change of capitals, written down before it begins (carddo's recase_note) */
static char noted[512];
static bool note_fails, note_before, note_done_called;
static int note_it(const char *via)
{
	snprintf(noted, sizeof noted, "%s", via);
	/* Asked before anything is renamed: the old spelling is still the card's */
	note_before = spelled("top", "books") && named("top", CARDDO_RN) == 0;
	if (note_fails) {
		errno = ENOSPC;
		return -1;
	}
	return 0;
}
static void note_done(void)
{
	note_done_called = true;
}

static void said_on(void *ctx, int card, const char *name)
{
	(void)ctx;
	snprintf(layers + strlen(layers), sizeof layers - strlen(layers), "+%d:%s ", card, name);
}

static void said_off(void *ctx, int card, const char *name)
{
	(void)ctx;
	snprintf(layers + strlen(layers), sizeof layers - strlen(layers), "-%d:%s ", card, name);
}

static uint32_t next_id = 100;

/* One request, a copy run to its end: the result */
static int does(struct carddo *d, int what, int card, bool replace, const char *a, const char *b)
{
	struct cardask ask = asked(what, card, replace, ++next_id, a, b);
	unsigned char rec[CARDASK_RECORD];
	int r;

	layers[0] = '\0';
	/* As the keeper has it: only what its reader takes is ever done */
	if (!cardask_write(&ask, rec) || !cardask_read(rec, &ask)) return -100;
	r = carddo_ask(d, &ask);
	while (r == CARDDO_WORKING) r = carddo_step(d);
	return r;
}

static bool card_make(void)
{
	static const char *const dirs[] = {
		"top", "view", "out", "top/ZyperOS", "top/Apps", "top/Apps/other", "top/Apps/other/data", "top/Roms",
		"top/Roms/GBA", "top/Saves", "top/Music", "top/Empty", "top/Full", "top/Bios", "top/Bios/PICO-8",
		"view/Downloads", "view/Apps", "view/Race.dir", "out/dir", "top2", "view2", "view2/Dumps", "top3",
	};
	size_t i;
	int fd;

	snprintf(T, sizeof T, "/tmp/zyapp-cards.XXXXXX");
	if (!mkdtemp(T)) return false;
	for (i = 0; i < sizeof dirs / sizeof dirs[0]; i++)
		if (mkdir(at(dirs[i]), 0755) != 0) return false;
	if (!put("top/ZyperOS/launch.sh", "#!/bin/sh\n") || !put("top/Apps/other/data/save", "another app's\n") ||
	    !put("top/readme.txt", "read\n") || !put("top/Music/song", "la\n") || !put("top/Full/file", "x\n") ||
	    !put("top/Bios/PICO-8/pico8_64", "program\n") || !put("top/Bios/scph5501.bin", "old\n") ||
	    !put("view/Downloads/scph5501.bin", "new\n") || !put("view/Downloads/dc_boot.bin", "dreamcast\n") ||
	    !put("view/Downloads/saturn.bin", "saturn\n") || !put("view/Race.dir/scph5501.bin", "inside\n") ||
	    !put("out/secret", "OUTSIDE\n") || !put("out/dir/scph5501.bin", "OUTSIDE\n") ||
	    !put("out/dir/secret.bin", "OUTSIDE\n") || !put("view2/Dumps/bios7.bin", "from the second card\n"))
		return false;
	/* Links: at a card's top, on the way to a file to copy and at its end,
	 * and in Bios where a folder and a file would go */
	if (symlink("Music", at("top/lnk")) != 0 || symlink(at("out/secret"), at("view/Downloads/link.bin")) != 0 ||
	    symlink(at("out/dir"), at("view/LinkDir")) != 0 || symlink(at("out/dir"), at("view/Race.lnk")) != 0 ||
	    symlink(at("out/dir"), at("top/Bios/neocd")) != 0 || symlink(at("out/secret"), at("top/Bios/bios9.bin")) != 0 ||
	    symlink(at("out/dir"), at("top3/Bios")) != 0 || mkfifo(at("view/Downloads/pipe.bin"), 0644) != 0)
		return false;
	/* More than a BIOS may be, with nothing in it */
	if ((fd = open(at("view/Downloads/huge.bin"), O_WRONLY | O_CREAT, 0644)) < 0 ||
	    ftruncate(fd, (off_t)CARDASK_BIOS_MOST + 1) != 0 || close(fd) != 0)
		return false;
	return rename(at("view/Race.dir"), at("view/Race")) == 0;
}

/* A row's words with what stands after them (`how`) */
#define ROW_ROOM 400

static void doer_top(struct carddo *d, const char *how)
{
	char what[ROW_ROOM];
	int r;

#define ROW(cond, text) (snprintf(what, sizeof what, "%s%s", text, how), check(cond, what))
	r = does(d, CARDASK_MAKE, 0, false, "Comics", "");
	ROW(r == CARDASK_DONE && is_dir("top/Comics") && !strcmp(layers, "+0:Comics "),
	    "a folder made at the top: there, and given its layer in the app's view");
	r = does(d, CARDASK_MAKE, 0, false, "comics", "");
	ROW(r == CARDASK_EXISTS && !layers[0], "the same name in another case: taken, as a card holds the two to be one");
	ROW(does(d, CARDASK_MAKE, 0, false, "ZyperOS.next", "") == CARDASK_OWN && !there("top/ZyperOS.next") &&
	    does(d, CARDASK_MAKE, 0, false, "Developer", "") == CARDASK_OWN && !there("top/Developer") &&
	    does(d, CARDASK_MAKE, 0, false, "roms", "") == CARDASK_OWN && does(d, CARDASK_MAKE, 0, false, ".keys", "") == CARDASK_OWN &&
	    !there("top/.keys") && does(d, CARDASK_MAKE, 0, false, "Emulators", "") == CARDASK_OWN && !there("top/Emulators"),
	    "no ZyperOS.next, no Developer, no second games root, no dot folder, no Emulators: the system's, none made");
	ROW(does(d, CARDASK_MAKE, 0, false, "a:b", "") == CARDASK_BAD_NAME && does(d, CARDASK_MAKE, 0, false, "DEVELO~1", "") == CARDASK_BAD_NAME &&
	    does(d, CARDASK_MAKE, 0, false, "end.", "") == CARDASK_BAD_NAME && !there("top/DEVELO~1") && !there("top/end."),
	    "no name a card does not take, and no FAT short name");
	ROW(does(d, CARDASK_MAKE, 0, false, "lnk", "") == CARDASK_EXISTS && is_link("top/lnk"),
	    "a name a link has: taken, the link as it was");
	ROW(does(d, CARDASK_MAKE, 1, false, "Comics", "") == CARDASK_GONE, "on the second card while it is out: the card went away");

	r = does(d, CARDASK_RENAME, 0, false, "Comics", "Books");
	ROW(r == CARDASK_DONE && is_dir("top/Books") && !there("top/Comics") && !strcmp(layers, "-0:Comics +0:Books "),
	    "a folder renamed: its layer taken off under the old name first, and put on under the new");
	r = does(d, CARDASK_RENAME, 0, false, "Books", "books");
	ROW(r == CARDASK_DONE && spelled("top", "books") && !spelled("top", "Books"),
	    "renamed to its own name in another case: done, the one name a card says \"exists\" of that is itself");
	{
		const size_t want = strlen("/top/Books" CARDDO_RN);

		d->recase_note = note_it;
		d->recase_done = note_done;
		r = does(d, CARDASK_RENAME, 0, false, "books", "Books");
		ROW(r == CARDASK_DONE && spelled("top", "Books") && !spelled("top", "books") && note_before && note_done_called &&
		    strlen(noted) > want && !strcmp(noted + strlen(noted) - want, "/top/Books" CARDDO_RN),
		    "a change of capitals is written down before its first rename, by the whole path of its second name: the new name "
		    "and the system's ending for it");
		ROW(named("top", CARDDO_RN) == 0 && named("top", ".part") == 0,
		    "and nothing is left under a second name, nor under any name that ends in .part");
		note_fails = true;
		note_done_called = false;
		r = does(d, CARDASK_RENAME, 0, false, "Books", "books");
		ROW(r == CARDASK_NO_ROOM && spelled("top", "Books") && !spelled("top", "books") && named("top", CARDDO_RN) == 0 && !note_done_called,
		    "where it cannot be written down the change does not begin: the answer is why (no room), the name as it was, no second name made");
		note_fails = false;
		d->recase_note = NULL;
		d->recase_done = NULL;
		r = does(d, CARDASK_RENAME, 0, false, "Books", "books");
		ROW(r == CARDASK_DONE && spelled("top", "books") && named("top", CARDDO_RN) == 0,
		    "with nobody to write it down it is made all the same, as before");
	}
	r = does(d, CARDASK_RENAME, 0, false, "BOOKS", "Shelf");
	ROW(r == CARDASK_DONE && spelled("top", "Shelf") && !strcmp(layers, "-0:books +0:Shelf "),
	    "named in another case than the card spells it: the entry the card lists, by its own spelling");
	r = does(d, CARDASK_RENAME, 0, false, "readme.txt", "notes.txt");
	ROW(r == CARDASK_DONE && !strcmp(reads("top/notes.txt"), "read\n") && !layers[0],
	    "a loose file renamed: no layer, a file has none");
	r = does(d, CARDASK_RENAME, 0, false, "notes.txt", "shelf");
	ROW(r == CARDASK_EXISTS && !strcmp(reads("top/notes.txt"), "read\n") && is_dir("top/Shelf"),
	    "onto a name that is taken, in any case: refused, and nothing replaced");
	r = does(d, CARDASK_RENAME, 0, false, "Full", "Empty");
	ROW(r == CARDASK_EXISTS && !strcmp(reads("top/Full/file"), "x\n") && is_dir("top/Empty") && !layers[0],
	    "a folder onto an empty folder, which a plain rename would replace: refused before any layer is touched");
	ROW(does(d, CARDASK_RENAME, 0, false, "Music", "Tunes") == CARDASK_OWN && is_dir("top/Music") &&
	    does(d, CARDASK_RENAME, 0, false, "Saves", "Old Saves") == CARDASK_OWN && is_dir("top/Saves") &&
	    does(d, CARDASK_RENAME, 0, false, "ZyperOS", "Mine") == CARDASK_OWN && is_dir("top/ZyperOS") &&
	    does(d, CARDASK_RENAME, 0, false, "Roms", "Games") == CARDASK_OWN && does(d, CARDASK_RENAME, 0, false, "Bios", "B") == CARDASK_OWN,
	    "one of the system's folders renamed away (Music, Saves, ZyperOS, Roms, Bios): refused");
	ROW(does(d, CARDASK_RENAME, 0, false, "Shelf", "ZyperOS.next") == CARDASK_OWN && does(d, CARDASK_RENAME, 0, false, "Shelf", "Developer") == CARDASK_OWN &&
	    does(d, CARDASK_RENAME, 0, false, "Shelf", "APPS") == CARDASK_OWN && does(d, CARDASK_RENAME, 0, false, "Shelf", ".userdata") == CARDASK_OWN &&
	    does(d, CARDASK_RENAME, 0, false, "notes.txt", "BIOS") == CARDASK_OWN && is_dir("top/Shelf") && !there("top/ZyperOS.next") &&
	    !there("top/Developer"),
	    "a folder or a file renamed to one of the system's names (ZyperOS.next, Developer, APPS, .userdata, BIOS): refused");
	ROW(does(d, CARDASK_RENAME, 0, false, "Shelf", "a?b") == CARDASK_BAD_NAME && does(d, CARDASK_RENAME, 0, false, "Shelf", "SHELF~1") == CARDASK_BAD_NAME &&
	    is_dir("top/Shelf"), "or to a name no card takes");
	ROW(does(d, CARDASK_RENAME, 0, false, "Nothing", "x") == CARDASK_NOT_THERE, "nothing there by the name: said");
	ROW(does(d, CARDASK_RENAME, 0, false, "lnk", "lnk2") == CARDASK_NOT_PLAIN && is_link("top/lnk") && !there("top/lnk2"),
	    "a link renamed: refused, never a link");
	/* The short name FAT keeps for a long one opens the long one's
	 * folder there. Here it names what the card lists, or nothing. */
	mkdir(at("top/Developer"), 0755);
	put("top/Developer/authorized_keys", "key\n");
	ROW(does(d, CARDASK_RENAME, 0, false, "DEVELO~1", "Mine") == CARDASK_NOT_THERE &&
	    does(d, CARDASK_REMOVE, 0, false, "DEVELO~1", "") == CARDASK_NOT_THERE &&
	    !strcmp(reads("top/Developer/authorized_keys"), "key\n") && !there("top/Mine"),
	    "Developer asked for by its FAT short name, to rename or to remove: a name the card does not list names nothing");
	unlink(at("top/Developer/authorized_keys"));
	rmdir(at("top/Developer"));

	r = does(d, CARDASK_REMOVE, 0, false, "Empty", "");
	ROW(r == CARDASK_DONE && !there("top/Empty") && !strcmp(layers, "-0:Empty "), "an empty folder removed: its layer first");
	r = does(d, CARDASK_REMOVE, 0, false, "Full", "");
	ROW(r == CARDASK_NOT_EMPTY && !strcmp(reads("top/Full/file"), "x\n") && !layers[0],
	    "a folder with a file in it: refused, its layer never touched");
	{
		/* A file at a card's top with a kept name of its size and time
		 * (what File Transfer or the launcher put aside after a power
		 * cut): the two may be one data, so the file is put apart */
		const struct timeval one[2] = { { 1700000000, 0 }, { 1700000000, 0 } };

		put("top/twin.txt", "mine\n");
		put("top/.twin.txt.zyperos-kept", "MINE\n");
		utimes(at("top/twin.txt"), one);
		utimes(at("top/.twin.txt.zyperos-kept"), one);
		r = does(d, CARDASK_REMOVE, 0, false, "twin.txt", "");
		ROW(r == CARDASK_DONE && !there("top/twin.txt") && !strcmp(reads("top/.twin.txt.zyperos-kept"), "MINE\n") &&
		    !strcmp(reads("top/.twin.txt.zyperos-kept2"), "mine\n") && !layers[0],
		    "a file removed that has a kept name of its size and time: put apart under its next kept name with its "
		    "bytes, not removed, and the name is gone as asked");
		unlink(at("top/.twin.txt.zyperos-kept2"));
		unlink(at("top/.twin.txt.zyperos-kept"));
	}
	ROW(does(d, CARDASK_REMOVE, 0, false, "notes.txt", "") == CARDASK_DONE && !there("top/notes.txt") && !layers[0],
	    "a loose file removed");
	ROW(does(d, CARDASK_REMOVE, 0, false, "lnk", "") == CARDASK_NOT_PLAIN && is_link("top/lnk") && is_dir("top/Music"),
	    "a link removed: refused, the link and what it leads to as they were");
	ROW(does(d, CARDASK_REMOVE, 0, false, "ZyperOS", "") == CARDASK_OWN && does(d, CARDASK_REMOVE, 0, false, "Saves", "") == CARDASK_OWN &&
	    does(d, CARDASK_REMOVE, 0, false, "roms", "") == CARDASK_OWN && does(d, CARDASK_REMOVE, 0, false, "Apps", "") == CARDASK_OWN &&
	    does(d, CARDASK_REMOVE, 0, false, ".nomedia", "") == CARDASK_OWN && is_dir("top/Saves") && is_dir("top/Roms"),
	    "one of the system's folders removed (ZyperOS, Saves, roms, Apps, a dot name): refused, empty or not");
	ROW(does(d, CARDASK_REMOVE, 0, false, "Nothing", "") == CARDASK_NOT_THERE, "nothing there by the name: said");
	/* Put back for the second pass */
	does(d, CARDASK_RENAME, 0, false, "Shelf", "Gone");
	does(d, CARDASK_REMOVE, 0, false, "Gone", "");
	mkdir(at("top/Empty"), 0755);
	put("top/readme.txt", "read\n");
#undef ROW
}

static void doer_bios(struct carddo *d, const char *how)
{
	char what[ROW_ROOM];
	int r;

#define ROW(cond, text) (snprintf(what, sizeof what, "%s%s", text, how), check(cond, what))
	r = does(d, CARDASK_BIOS_PUT, 0, false, "SCPH5501.BIN", "Downloads/scph5501.bin");
	ROW(r == CARDASK_EXISTS && !strcmp(reads("top/Bios/scph5501.bin"), "old\n"),
	    "a BIOS file put where one is, in any case of its name, with no word that it may go: the one there stays");
	r = does(d, CARDASK_BIOS_PUT, 0, true, "SCPH5501.BIN", "Downloads/scph5501.bin");
	ROW(r == CARDASK_DONE && !strcmp(reads("top/Bios/scph5501.bin"), "new\n") && !there("top/Bios/" CARDDO_PART) &&
	    spelled("top/Bios", "scph5501.bin") && !layers[0],
	    "with the word: copied from the app's view, whole under the name the list spells, no part left, Bios no layer's");
	r = does(d, CARDASK_BIOS_PUT, 0, false, "dc/dc_boot.bin", "Downloads/dc_boot.bin");
	ROW(r == CARDASK_DONE && !strcmp(reads("top/Bios/dc/dc_boot.bin"), "dreamcast\n"),
	    "one with a folder of its own (dc/dc_boot.bin): the folder made in Bios");
	r = does(d, CARDASK_BIOS_PUT, 0, false, "saturn_bios.bin", "Downloads/saturn.bin");
	ROW(r == CARDASK_DONE && !strcmp(reads("top/Bios/saturn_bios.bin"), "saturn\n"),
	    "the file to copy has any name: what it becomes is the list's");
	ROW(does(d, CARDASK_BIOS_PUT, 0, true, "pico8_64", "Downloads/scph5501.bin") == CARDASK_NOT_BIOS &&
	    does(d, CARDASK_BIOS_PUT, 0, true, "PICO-8/pico8_64", "Downloads/scph5501.bin") == CARDASK_NOT_BIOS &&
	    does(d, CARDASK_BIOS_PUT, 0, true, "freej2me_plus-lr.jar", "Downloads/scph5501.bin") == CARDASK_NOT_BIOS &&
	    does(d, CARDASK_BIOS_PUT, 0, true, "scph5501.bin.sh", "Downloads/scph5501.bin") == CARDASK_NOT_BIOS &&
	    does(d, CARDASK_BIOS_PUT, 0, true, "../ZyperOS/launch.sh", "Downloads/scph5501.bin") == CARDASK_NOT_BIOS &&
	    !strcmp(reads("top/Bios/PICO-8/pico8_64"), "program\n") && !strcmp(reads("top/ZyperOS/launch.sh"), "#!/bin/sh\n") &&
	    !there("top/Bios/pico8_64") && !there("top/Bios/freej2me_plus-lr.jar"),
	    "a name no system lists (your PICO-8's program, the J2ME runtime, a script, a path out of Bios): refused, nothing written");
	ROW(does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "Downloads/link.bin") == CARDASK_NO_SOURCE &&
	    does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "LinkDir/secret.bin") == CARDASK_NO_SOURCE &&
	    does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "LinkDir/../LinkDir/secret.bin") == CARDASK_NO_SOURCE &&
	    !there("top/Bios/bios7.bin"),
	    "the file to copy is a link, or is behind a link on the way (the first part, a part in the middle): not read");
	ROW(does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "../out/secret") == CARDASK_NO_SOURCE &&
	    does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "Downloads/../../out/secret") == CARDASK_NO_SOURCE &&
	    does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", at("out/secret")) == CARDASK_NO_SOURCE &&
	    does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "/etc/hosts") == CARDASK_NO_SOURCE && !there("top/Bios/bios7.bin"),
	    "or a step up out of the card, or a path of the computer's own: not read");
	ROW(does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "Downloads") == CARDASK_NO_SOURCE &&
	    does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "Downloads/pipe.bin") == CARDASK_NO_SOURCE &&
	    does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "Downloads/none.bin") == CARDASK_NO_SOURCE,
	    "or a folder, a pipe (which is not waited on), or nothing at all");
	ROW(does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "Apps/other/data/save") == CARDASK_NO_SOURCE &&
	    !strcmp(reads("top/Apps/other/data/save"), "another app's\n") && !there("top/Bios/bios7.bin"),
	    "another app's save, which the card has and the app's view of it has not: looked for in the view alone");
	ROW(does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "Downloads/huge.bin") == CARDASK_TOO_LARGE &&
	    !there("top/Bios/bios7.bin") && !there("top/Bios/" CARDDO_PART),
	    "a file of 64 MB and a byte: too large, and not a byte of it copied");
	ROW(does(d, CARDASK_BIOS_PUT, 0, true, "neocd/neocd.bin", "Downloads/scph5501.bin") == CARDASK_NOT_PLAIN &&
	    !there("out/dir/neocd.bin") && !there("out/dir/" CARDDO_PART),
	    "the folder it goes to is a link in Bios (neocd): refused, nothing written where the link leads");
	ROW(does(d, CARDASK_BIOS_PUT, 0, true, "bios9.bin", "Downloads/scph5501.bin") == CARDASK_NOT_PLAIN &&
	    is_link("top/Bios/bios9.bin") && !strcmp(reads("out/secret"), "OUTSIDE\n"),
	    "the name it takes is a link's: refused even with the word that it may go, the link and its file as they were");
	/* A part someone left as a link: the copy never goes through it */
	if (symlink(at("out/secret"), at("top/Bios/" CARDDO_PART)) != 0) check(0, "a link made here");
	r = does(d, CARDASK_BIOS_PUT, 0, false, "bios7.bin", "Downloads/scph5501.bin");
	ROW(r == CARDASK_DONE && !strcmp(reads("top/Bios/bios7.bin"), "new\n") && !strcmp(reads("out/secret"), "OUTSIDE\n") &&
	    !there("top/Bios/" CARDDO_PART),
	    "a link left under the copy's own part name: taken away first, the copy made new, nothing written through it");
	{
		/* A part that a copy left when the power was cut in its rename can
		 * be a BIOS file's own data: two names on the same bytes */
		const struct timeval same[2] = { { 1700000000, 0 }, { 1700000000, 0 } };

		const char *const part = CARDDO_PART;

		ROW(strstr(part, ".part") == NULL && part[0] == '.' && strlen(part) > 12 &&
		    !strcmp(&part[strlen(part) - 12], ".zyperos-new"),
		    "the part's name is the system's form for a file that is being written, and does not end in .part");
		put("top/Bios/kept.bin", "data\n");
		put("top/Bios/" CARDDO_PART, "DATA\n");
		utimes(at("top/Bios/kept.bin"), same);
		utimes(at("top/Bios/" CARDDO_PART), same);
		r = does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "Downloads/scph5501.bin");
		ROW(r == CARDASK_DONE && !strcmp(reads("top/Bios/.kept.bin.zyperos-kept"), "DATA\n") &&
		    !strcmp(reads("top/Bios/kept.bin"), "data\n") && !strcmp(reads("top/Bios/bios7.bin"), "new\n") &&
		    !there("top/Bios/" CARDDO_PART),
		    "a part left with the size and the time of a BIOS file in the folder, whichever file it was for: kept "
		    "aside under that file's kept name with its bytes, never removed, and the new copy is made");
		put("top/Bios/" CARDDO_PART, "a part of thirty-seven bytes, nobody's\n");
		r = does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "Downloads/scph5501.bin");
		ROW(r == CARDASK_DONE && named("top/Bios", ".zyperos-kept") == 1 && !there("top/Bios/" CARDDO_PART) &&
		    !strcmp(reads("top/Bios/bios7.bin"), "new\n"),
		    "a part that is no file's twin goes as before: removed, and nothing more is kept");
		/* A removal asks too: once the file is gone the part has no twin to
		 * be told by, and the next copy would free the same bytes again */
		put("top/Bios/" CARDDO_PART, "NEW\n");
		utimes(at("top/Bios/scph5501.bin"), same);
		utimes(at("top/Bios/" CARDDO_PART), same);
		r = does(d, CARDASK_BIOS_REMOVE, 0, false, "scph5501.bin", "");
		ROW(r == CARDASK_DONE && !there("top/Bios/scph5501.bin") && !there("top/Bios/" CARDDO_PART) &&
		    !strcmp(reads("top/Bios/.scph5501.bin.zyperos-kept"), "NEW\n") &&
		    !strcmp(reads("top/Bios/.scph5501.bin.zyperos-kept2"), "new\n"),
		    "a BIOS file removed with a part beside it that has its size and time: the part is kept aside first, "
		    "and the file, which may share its bytes with it, is put apart too and not removed: two kept files, "
		    "no BIOS file, and nothing freed");
		r = does(d, CARDASK_BIOS_PUT, 0, false, "scph5501.bin", "Downloads/scph5501.bin");
		ROW(r == CARDASK_DONE && !strcmp(reads("top/Bios/scph5501.bin"), "new\n") &&
		    !strcmp(reads("top/Bios/.scph5501.bin.zyperos-kept"), "NEW\n") &&
		    !strcmp(reads("top/Bios/.scph5501.bin.zyperos-kept2"), "new\n") && named("top/Bios", ".zyperos-kept") == 3,
		    "and a new copy after it finds no part to remove: both kept ones are as they were");
		/* A copy that takes a file's place asks the same of that file */
		utimes(at("top/Bios/scph5501.bin"), same);
		r = does(d, CARDASK_BIOS_PUT, 0, true, "scph5501.bin", "Downloads/scph5501.bin");
		ROW(r == CARDASK_DONE && !strcmp(reads("top/Bios/scph5501.bin"), "new\n") &&
		    !strcmp(reads("top/Bios/.scph5501.bin.zyperos-kept3"), "new\n") && named("top/Bios", ".zyperos-kept") == 4,
		    "a copy that takes the place of a file with a kept name of its size and time: that file is put apart, "
		    "not written over, and the copy takes the free name");
		unlink(at("top/Bios/.scph5501.bin.zyperos-kept3"));
		unlink(at("top/Bios/.scph5501.bin.zyperos-kept2"));
		unlink(at("top/Bios/.scph5501.bin.zyperos-kept"));
		unlink(at("top/Bios/.kept.bin.zyperos-kept"));
		unlink(at("top/Bios/kept.bin"));
	}
	{
		d->card[0].top = top[2];
		ROW(does(d, CARDASK_BIOS_PUT, 0, true, "bios7.bin", "Downloads/scph5501.bin") == CARDASK_NOT_PLAIN &&
		    !there("out/dir/bios7.bin") && does(d, CARDASK_BIOS_REMOVE, 0, false, "scph5501.bin", "") == CARDASK_NOT_PLAIN &&
		    !strcmp(reads("out/dir/scph5501.bin"), "OUTSIDE\n"),
		    "Bios itself a link at the card's top: nothing put through it, nothing removed through it");
		d->card[0].top = top[0];
	}

	ROW(does(d, CARDASK_BIOS_REMOVE, 0, false, "Saturn_BIOS.bin", "") == CARDASK_DONE && !there("top/Bios/saturn_bios.bin"),
	    "a BIOS file removed, named in any case");
	ROW(does(d, CARDASK_BIOS_REMOVE, 0, false, "saturn_bios.bin", "") == CARDASK_NOT_THERE &&
	    does(d, CARDASK_BIOS_REMOVE, 0, false, "sega_101.bin", "") == CARDASK_NOT_THERE &&
	    does(d, CARDASK_BIOS_REMOVE, 0, false, "neocd/neocd.bin", "") == CARDASK_NOT_PLAIN,
	    "one that is not there: said; one behind a link: refused");
	ROW(does(d, CARDASK_BIOS_REMOVE, 0, false, "bios9.bin", "") == CARDASK_NOT_PLAIN && is_link("top/Bios/bios9.bin") &&
	    !strcmp(reads("out/secret"), "OUTSIDE\n"), "a link under a BIOS name: not removed");
	ROW(does(d, CARDASK_BIOS_REMOVE, 0, false, "PICO-8/pico8_64", "") == CARDASK_NOT_BIOS &&
	    does(d, CARDASK_BIOS_REMOVE, 0, false, "PICO-8", "") == CARDASK_NOT_BIOS &&
	    !strcmp(reads("top/Bios/PICO-8/pico8_64"), "program\n"),
	    "your PICO-8 in Bios: no BIOS name, never removed");
	ROW(does(d, CARDASK_BIOS_REMOVE, 0, false, "dc/dc_boot.bin", "") == CARDASK_DONE && is_dir("top/Bios/dc") &&
	    does(d, CARDASK_BIOS_REMOVE, 0, false, "bios7.bin", "") == CARDASK_DONE,
	    "one in a folder of its own: the file goes, its folder stays");
	/* Put back for the second pass */
	rmdir(at("top/Bios/dc"));
	put("top/Bios/scph5501.bin", "old\n");
#undef ROW
}

/* One request at a time, and a card that goes while a copy runs */
static void doer_busy(struct carddo *d, const char *how)
{
	static char big[3 * CARDDO_PIECE + 100];
	struct cardask ask;
	char what[ROW_ROOM];
	uint32_t id = 0;
	FILE *f;
	int r, steps = 0;

#define ROW(cond, text) (snprintf(what, sizeof what, "%s%s", text, how), check(cond, what))
	memset(big, 'b', sizeof big);
	if ((f = fopen(at("view/Downloads/big.bin"), "w"))) {
		fwrite(big, 1, sizeof big, f);
		fclose(f);
	}
	if ((f = fopen(at("view2/Dumps/big.bin"), "w"))) {
		fwrite(big, 1, sizeof big, f);
		fclose(f);
	}
	ask = asked(CARDASK_BIOS_PUT, 0, false, 501, "firmware.bin", "Downloads/big.bin");
	r = carddo_ask(d, &ask);
	ROW(r == CARDDO_WORKING && carddo_working(d, &id) && id == 501 && there("top/Bios/" CARDDO_PART) &&
	    !there("top/Bios/firmware.bin"),
	    "a copy begins and the call returns: the file is under its part's name, not under its own yet");
	ask = asked(CARDASK_MAKE, 0, false, 502, "Meanwhile", "");
	ROW(carddo_ask(d, &ask) == CARDASK_BUSY && !there("top/Meanwhile"),
	    "a second request while it runs: busy, and not done");
	{
		unsigned long long done = 1, total = 0, was = 0;
		uint32_t whose = 0;
		bool far_ok = carddo_far(d, &whose, &done, &total) && whose == 501 && done == 0 && total == sizeof big;

		while ((r = carddo_step(d)) == CARDDO_WORKING) {
			steps++;
			if (!carddo_far(d, &whose, &done, &total) || done <= was || done > total || total != sizeof big) far_ok = false;
			was = done;
		}
		ROW(far_ok && was > 0 && !carddo_far(d, &whose, &done, &total),
		    "how far it is at each piece: further than the last, never past the file's bytes, and nothing once it has ended");
	}
	ROW(r == CARDASK_DONE && steps >= 3 && !carddo_working(d, NULL) && !there("top/Bios/" CARDDO_PART) &&
	    carddo_step(d) == CARDASK_FAILED,
	    "the copy a piece at a call, 256 KB at the most each: whole under its name at the last");
	{
		struct stat st;

		ROW(stat(at("top/Bios/firmware.bin"), &st) == 0 && (size_t)st.st_size == sizeof big &&
		    does(d, CARDASK_MAKE, 0, false, "Meanwhile", "") == CARDASK_DONE,
		    "every byte of it there, and the next request is taken");
	}
	does(d, CARDASK_REMOVE, 0, false, "Meanwhile", "");
	does(d, CARDASK_BIOS_REMOVE, 0, false, "firmware.bin", "");

	/* The second card is in, a copy from it runs, and it is pulled */
	d->card[1].top = top[1];
	d->card[1].view = view[1];
	ROW(does(d, CARDASK_BIOS_PUT, 1, false, "bios7.bin", "Dumps/bios7.bin") == CARDASK_DONE &&
	    !strcmp(reads("top/Bios/bios7.bin"), "from the second card\n") &&
	    does(d, CARDASK_MAKE, 1, false, "On Two", "") == CARDASK_DONE && is_dir("top2/On Two") && !strcmp(layers, "+1:On Two ") &&
	    !there("top/On Two"),
	    "the second card in: a file of it into the system card's Bios, and a folder made at its own top");
	ask = asked(CARDASK_BIOS_PUT, 1, false, 503, "firmware.bin", "Dumps/big.bin");
	r = carddo_ask(d, &ask);
	if (r == CARDDO_WORKING) r = carddo_step(d);
	id = 0;
	ROW(r == CARDDO_WORKING && carddo_working(d, NULL), "a copy from the second card at work");
	ROW(carddo_gone(d, 1, &id) && id == 503 && !carddo_working(d, NULL) && d->job.src == -1 && d->job.dst == -1 &&
	    d->job.dir == -1 && !there("top/Bios/firmware.bin") && !there("top/Bios/" CARDDO_PART) && !carddo_gone(d, 1, &id),
	    "the card pulled in the middle of it: the copy ends at once, every file of it closed, no part left, and its "
	    "request is the one to answer \"the card went away\"");
	d->card[1].top = d->card[1].view = NULL;
	ROW(does(d, CARDASK_BIOS_PUT, 1, false, "firmware.bin", "Dumps/big.bin") == CARDASK_GONE &&
	    does(d, CARDASK_RENAME, 1, false, "On Two", "x") == CARDASK_GONE && does(d, CARDASK_REMOVE, 1, false, "On Two", "") == CARDASK_GONE,
	    "and once it is out, every request that names it: the card went away");
	ask = asked(CARDASK_BIOS_PUT, 0, false, 504, "firmware.bin", "Downloads/big.bin");
	r = carddo_ask(d, &ask);
	carddo_end(d);
	ROW(r == CARDDO_WORKING && !carddo_working(d, NULL) && !there("top/Bios/" CARDDO_PART) && !there("top/Bios/firmware.bin"),
	    "the app ends in the middle of a copy: nothing of it left");
	does(d, CARDASK_BIOS_REMOVE, 0, false, "bios7.bin", "");
	rmdir(at("top2/On Two"));
#undef ROW
}

/* The app swaps a folder on the way to the file for a link, again and
 * again, while the copy is asked for: what lands in Bios is the file that
 * was inside the card, or nothing, and never the file the link leads to */
static volatile int race_on;

static void *race_swap(void *arg)
{
	char dir[400], lnk[400], on[400], aside[400], away[400];

	(void)arg;
	snprintf(on, sizeof on, "%s/view/Race", T);
	snprintf(dir, sizeof dir, "%s/view/Race.dir", T);
	snprintf(lnk, sizeof lnk, "%s/view/Race.lnk", T);
	snprintf(aside, sizeof aside, "%s/view/Race.aside", T);
	snprintf(away, sizeof away, "%s/view/Race.away", T);
	while (race_on) {
		/* The folder aside and the link in its place, then back */
		if (rename(on, aside) != 0 || rename(lnk, on) != 0) break;
		if (rename(on, away) != 0 || rename(aside, on) != 0 || rename(away, lnk) != 0) break;
	}
	return NULL;
}

static void doer_race(struct carddo *d, const char *how)
{
	char what[ROW_ROOM];
	pthread_t swapper;
	int i, done = 0, refused = 0, outside = 0, other = 0;

	race_on = 1;
	if (pthread_create(&swapper, NULL, race_swap, NULL) != 0) {
		check(0, "a thread for the swap");
		return;
	}
	for (i = 0; i < 1500; i++) {
		const int r = does(d, CARDASK_BIOS_PUT, 0, true, "scph5501.bin", "Race/scph5501.bin");
		const char *got = reads("top/Bios/scph5501.bin");

		if (r == CARDASK_DONE) done++;
		else if (r == CARDASK_NO_SOURCE) refused++;
		else other++;
		if (strstr(got, "OUTSIDE")) outside++;
		if (r == CARDASK_DONE && strcmp(got, "inside\n") != 0) other++;
	}
	race_on = 0;
	pthread_join(swapper, NULL);
	/* However the swapper stopped, the folder is the folder again */
	if (!is_dir("view/Race")) {
		if (is_dir("view/Race.aside")) {
			if (is_link("view/Race")) rename(at("view/Race"), at("view/Race.lnk"));
			rename(at("view/Race.aside"), at("view/Race"));
		}
		if (is_link("view/Race.away")) rename(at("view/Race.away"), at("view/Race.lnk"));
	}
	snprintf(what, sizeof what, "a folder on the way swapped for a link 1500 requests long: %d copied the file that was "
	         "inside, %d were refused, none read through the link%s", done, refused, how);
	check(outside == 0 && other == 0 && done + refused == 1500 && is_dir("view/Race"), what);
	put("top/Bios/scph5501.bin", "old\n");
}

/* ---- The reader, on bytes nobody meant ---- */

static unsigned seed = 0x9E3779B9u;

static unsigned rnd(void)
{
	seed ^= seed << 13;
	seed ^= seed >> 17;
	seed ^= seed << 5;
	return seed;
}

static void fuzz(struct carddo *d)
{
	static const char *const NAMES[] = { "Comics", "ZyperOS", "..", "a/b", "Bios", "scph5501.bin", "dc/dc_boot.bin",
		                             "PICO-8/pico8_64", "Downloads/scph5501.bin", "../out/secret", "lnk", "Music", "" };
	unsigned char rec[CARDASK_RECORD], again[CARDASK_RECORD];
	struct cardask ask;
	int i, taken = 0, wrong = 0, results[CARDASK_RESULTS + 1] = { 0 };
	const char *before_secret, *before_launch;
	char said[200];

	for (i = 0; i < 20000; i++) {
		const unsigned kind = rnd() % 4;
		int flips, r;

		if (kind == 0) {
			for (r = 0; r < CARDASK_RECORD; r++) rec[r] = (unsigned char)rnd();
		} else {
			/* A request someone might write, then some of its bytes changed */
			ask = asked((int)(rnd() % 7), (int)(rnd() % 3), rnd() % 2, rnd() % 4 ? rnd() : 0,
			            NAMES[rnd() % (sizeof NAMES / sizeof NAMES[0])], NAMES[rnd() % (sizeof NAMES / sizeof NAMES[0])]);
			memset(rec, 0, sizeof rec);
			rec[0] = CARDASK_MARK;
			rec[1] = (unsigned char)ask.what;
			rec[2] = (unsigned char)ask.card;
			rec[3] = ask.replace ? CARDASK_REPLACE : 0;
			memcpy(rec + 4, &ask.id, 4);
			memcpy(rec + CARDASK_A, ask.a, strlen(ask.a));
			memcpy(rec + CARDASK_B, ask.b, strlen(ask.b));
			for (flips = kind == 1 ? 0 : (int)(rnd() % 4); flips > 0; flips--)
				rec[rnd() % (rnd() % 2 ? CARDASK_RECORD : 300)] = (unsigned char)rnd();
		}
		if (!cardask_read(rec, &ask)) continue;
		taken++;
		/* What is taken is a request whole: its texts end, it is one of
		 * the five, and written again it is the same bytes */
		if (ask.what < CARDASK_MAKE || ask.what > CARDASK_BIOS_REMOVE || (ask.card != 0 && ask.card != 1) || !ask.id ||
		    !memchr(ask.a, '\0', sizeof ask.a) || !memchr(ask.b, '\0', sizeof ask.b) || !ask.a[0] ||
		    !cardask_write(&ask, again) || memcmp(rec, again, sizeof rec) != 0)
			wrong++;
		r = carddo_ask(d, &ask);
		while (r == CARDDO_WORKING) r = carddo_step(d);
		if (r < 0 || r >= CARDASK_RESULTS) wrong++;
		else results[r]++;
	}
	before_secret = reads("out/secret");
	before_launch = reads("top/ZyperOS/launch.sh");
	snprintf(said, sizeof said, "20000 records of changed and of random bytes: %d taken, each a whole request and the "
	         "same bytes written again; %d of them done by the doer, %d refused", taken, results[CARDASK_DONE],
	         taken - results[CARDASK_DONE]);
	check(wrong == 0 && taken > 300 && results[CARDASK_DONE] > 0, said);
	check(!strcmp(before_secret, "OUTSIDE\n") && !strcmp(before_launch, "#!/bin/sh\n") && !strcmp(reads("out/dir/secret.bin"), "OUTSIDE\n") &&
	      !strcmp(reads("top/Apps/other/data/save"), "another app's\n") && !strcmp(reads("top/Bios/PICO-8/pico8_64"), "program\n") &&
	      is_link("top/lnk") && is_dir("top/Roms/GBA") && !there("top/Developer") && !there("top/ZyperOS.next"),
	      "and after all of them: nothing outside the card written, the system's folders and your PICO-8 as they were, "
	      "no Developer, no ZyperOS.next");
}

int cards_check(void)
{
	struct carddo d;
	char text[320];
	int pass;

	requests();
	names();
	bios_names();
	printf("the doer, on a card made here\n");
	if (!card_make()) {
		check(0, "a card made here");
		return fails;
	}
	carddo_init(&d);
	snprintf(top[0], sizeof top[0], "%s/top", T);
	snprintf(view[0], sizeof view[0], "%s/view", T);
	snprintf(top[1], sizeof top[1], "%s/top2", T);
	snprintf(view[1], sizeof view[1], "%s/view2", T);
	snprintf(top[2], sizeof top[2], "%s/top3", T);
	d.card[0].top = top[0];
	d.card[0].view = view[0];
	d.on = said_on;
	d.off = said_off;
	for (pass = 0; pass < 2; pass++) {
#ifdef __linux__
		const char *how = pass ? " (a part at a time)" : "";
#else
		const char *how = "";

		if (pass) break;
#endif
		d.by_parts = pass == 1;
		doer_top(&d, how);
		doer_bios(&d, how);
		doer_busy(&d, how);
		doer_race(&d, how);
	}
#ifdef __linux__
	{
		/* Whether the first pass was the kernel's own walk: openat2 by its
		 * number, on a folder that is there */
		struct { unsigned long long flags, mode, resolve; } how = { O_RDONLY | O_DIRECTORY | O_CLOEXEC, 0, 0x08 };
		const int fd = (int)syscall(437, AT_FDCWD, ".", &how, sizeof how);

		if (fd >= 0) close(fd);
		else printf("  (this kernel has no openat2, %s: both passes walked a part at a time)\n", strerror(errno));
	}
#else
	printf("  (openat2 is Linux's: here every path is walked a part at a time, the way of a kernel before 5.6)\n");
#endif
	printf("the reader and the doer, on bytes nobody meant\n");
	fuzz(&d);
	carddo_end(&d);
	snprintf(text, sizeof text, "chmod -R u+rwx '%s' 2> /dev/null; rm -rf '%s'", T, T);
	if (system(text) != 0) printf("       %s is left\n", T);
	return fails;
}
