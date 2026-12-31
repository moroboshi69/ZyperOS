/* SPDX-License-Identifier: GPL-3.0-only */
/* check-pathrows: what the handheld keeps of a video and a book by its path
 * (src/pathrows.h), in a database of its own kind, as the launcher's listener
 * says a go: a file renamed, a folder moved with all that is in it, two files
 * that swap their names, a name that only begins the same left alone, nothing
 * written over, and nothing left of a file that is gone. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/db.h"
#include "../src/pathrows.h"

static int fails;
static db *d;

static void is(const char *key, const char *want)
{
	char v[64];

	db_get_str(d, key, v, sizeof v, "(none)");
	if (!strcmp(v, want)) return;
	printf("  FAIL %s is %s, want %s\n", key, v, want);
	fails++;
}

#define CARD "/card"

static void go(const pm_pair *p, int n)
{
	int i;

	for (i = 0; PATHROWS_PLACES[i]; i++)
		if (!pathrows_moved(d, CARD, PATHROWS_PLACES[i], p, n)) { printf("  FAIL %s not written\n", PATHROWS_PLACES[i]); fails++; }
}

static void moved(const char *from, const char *to) { go(&(pm_pair){ from, to }, 1); }

static void gone(const char *path)
{
	int i;

	for (i = 0; PATHROWS_PLACES[i]; i++)
		if (!pathrows_removed(d, CARD, PATHROWS_PLACES[i], &path, 1)) { printf("  FAIL %s not written\n", PATHROWS_PLACES[i]); fails++; }
}

#define V  CARD "/Videos/"
#define S1 "Videos/Night Ferry/Season 1/"
#define T1 "Videos/TV/Night Ferry/Season 1/"

int main(void)
{
	char dir[] = "/tmp/pathrows-check-XXXXXX", path[64], cmd[96];

	if (!mkdtemp(dir)) return 2;
	snprintf(path, sizeof path, "%s/device.db", dir);
	if (!(d = db_open(path, DB_DEVICE))) return 2;
	db_set_str(d, "video." S1 "01.mp4", "900.0");
	db_set_str(d, "videoseen." S1 "01.mp4", "4 1");
	db_set_str(d, "videodelay." S1 "01.mp4", "2");
	db_set_str(d, "videoseen." S1 "02.mp4", "0 1");
	db_set_str(d, "videospeed.Videos/Night Ferry/Night Ferry", "1.50");
	db_set_str(d, "video.Videos/Night Ferry 2/01.mp4", "77.0");
	db_set_str(d, "video.mode", "repeat one");
	db_set_str(d, "book.Audiobooks/Reef", "2 30.0");

	moved(CARD "/" S1 "01.mp4", CARD "/" S1 "01 Low Tide.mp4");
	is("video." S1 "01 Low Tide.mp4", "900.0");
	is("videoseen." S1 "01 Low Tide.mp4", "4 1");
	is("videodelay." S1 "01 Low Tide.mp4", "2");
	is("video." S1 "01.mp4", "(none)");
	is("videoseen." S1 "01.mp4", "(none)");
	is("videoseen." S1 "02.mp4", "0 1");

	moved(V "Night Ferry", V "TV/Night Ferry");
	is("video." T1 "01 Low Tide.mp4", "900.0");
	is("videoseen." T1 "01 Low Tide.mp4", "4 1");
	is("videodelay." T1 "01 Low Tide.mp4", "2");
	is("videoseen." T1 "02.mp4", "0 1");
	is("videospeed.Videos/TV/Night Ferry/Night Ferry", "1.50");
	is("videoseen." S1 "02.mp4", "(none)");
	is("video.Videos/Night Ferry 2/01.mp4", "77.0");
	is("video.mode", "repeat one");
	is("book.Audiobooks/Reef", "2 30.0");

	go((const pm_pair[]){ { CARD "/" T1 "01 Low Tide.mp4", CARD "/" T1 "02.mp4" },
	                      { CARD "/" T1 "02.mp4", CARD "/" T1 "01 Low Tide.mp4" } }, 2);
	is("videoseen." T1 "02.mp4", "4 1");
	is("videoseen." T1 "01 Low Tide.mp4", "0 1");
	is("videodelay." T1 "02.mp4", "2");

	/* Where a row is already, both stay */
	moved(V "Night Ferry 2/01.mp4", CARD "/" T1 "02.mp4");
	is("video." T1 "02.mp4", "900.0");
	is("video.Videos/Night Ferry 2/01.mp4", "77.0");

	/* A deleted video: another that takes its name is not watched */
	gone(CARD "/" T1 "02.mp4");
	is("video." T1 "02.mp4", "(none)");
	is("videoseen." T1 "02.mp4", "(none)");
	is("videodelay." T1 "02.mp4", "(none)");
	is("videoseen." T1 "01 Low Tide.mp4", "0 1");
	gone(V "TV");
	is("videoseen." T1 "01 Low Tide.mp4", "(none)");
	is("videospeed.Videos/TV/Night Ferry/Night Ferry", "(none)");
	is("video.Videos/Night Ferry 2/01.mp4", "77.0");

	db_close(d);
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
	if (system(cmd)) return 2;
	if (fails) { printf("check-pathrows: %d failed\n", fails); return 1; }
	printf("check-pathrows: a video's place, mark, delay and speed go where its file or its folder goes, and with it when it is gone\n");
	return 0;
}
