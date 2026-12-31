/* SPDX-License-Identifier: GPL-3.0-only */
/* The Saturn core's CHD files closed when a game ends
 * (mk/patches/yabasanshiro-chd-close.patch), checked by
 * mk/build-yabasanshiro.sh inside its build container, against the patched
 * tree it has just built the core from.
 *
 * The core's CD reader (yabause/src/cd-libretro.c, the ISOCD interface:
 * Init when a game loads, DeInit from retro_unload_game through YabauseDeInit
 * and Cs2DeInit) loads a CD's CHD and puts it down three times, as a resident
 * Diatom plays three games, and after each one the process has exactly the
 * files it had before it. While the disc is in, the CHD is one file, and the
 * disc is there: a disc present, its track in the TOC from the CHD's own
 * metadata, its lead-out after it. Before the patch each game left two files open: the one
 * ISOCDInit opened for the header and LoadCHD never closed, and the CHD's own
 * (a GKD Pixel 2, 1.1.0-rc.8, 2026-11-20: four deleted Saturn games held
 * 1.3 GB of the card). The disc is tools/fixtures/rahash/ps1-cd.chd, a
 * one-track CD made by chdman: the reader reads any CD, not only a Saturn's.
 *
 * And every sector of each disc named is read
 * (mk/patches/yabasanshiro-chd-tracks.patch): from FAD 150 to the lead-out
 * each is found, with the same bytes whatever the memory after the reader's
 * blocks holds, and the lead-out is not. So the reader's malloc is this
 * file's (-Wl,--wrap=malloc): each block gets 1 KB more, and the block and
 * that 1 KB are filled, once with zeros and once with ones. A data
 * sector must also carry its own address in its header, so sectors that are
 * all wrong in the same way do not pass. How many sectors a disc has, and how
 * many of them are data, is said beside its name and not asked of the reader,
 * so a disc read too short does not pass either. The discs are ps1-cd.chd, one
 * track, and tools/fixtures/chd-tracks/three-tracks.chd, one of data and two
 * of sound.
 *
 *   yabasanshiro-chd-check DISC.chd SECTORS DATA [DISC.chd SECTORS DATA ...]
 *
 * Linux only: the files are counted in /proc/self/fd. */
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core.h"
#include "cdbase.h"

/* What cd-libretro.c calls of the rest of the core, which is not linked */
void YabSetError(int type, const void *extra)
{
	fprintf(stderr, "  (the reader said error %d: %s)\n", type, extra ? (const char *)extra : "");
}

void YuiMsg(const char *format, ...)
{
	(void)format;
}

/* yabause.c's, as core.h names it for strdup */
char *strdup_(const char *s)
{
	size_t n = strlen(s) + 1;
	char *d = malloc(n);

	if (d) memcpy(d, s, n);
	return d;
}

static int open_files(void)
{
	DIR *d = opendir("/proc/self/fd");
	struct dirent *e;
	int n = 0;

	if (!d) return -1;
	while ((e = readdir(d)) != NULL)
		if (e->d_name[0] != '.') n++;
	closedir(d);
	return n - 1;   /* not the directory's own */
}

/* Every block of the program, with the 1 KB after it, filled */
static int fill;
void *__real_malloc(size_t n);
void *__wrap_malloc(size_t n)
{
	void *p = __real_malloc(n + 1024);

	return p ? memset(p, fill, n + 1024) : p;
}

static unsigned bcd(unsigned v) { return v / 10 << 4 | v % 10; }

/* Every sector of one disc under the two fills: size of them, data of those
 * of data. 1 when something is wrong */
static int sectors(char *disc, unsigned size, unsigned datas)
{
	static const unsigned char sync[12] = { 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0 };
	static u32 toc[0xCC / 2];
	static unsigned char got[2][2448];
	unsigned char *first = NULL;
	unsigned fad, end = 0, tracks = 0, data = 0, missing[2] = { 0, 0 }, other = 0, wrong = 0, past = 0;
	int pass;

	for (pass = 0; pass < 2; pass++) {
		fill = pass ? 0xFF : 0;
		if (ISOCD.Init(disc) != 0) {
			printf("  FAIL %s did not load\n", disc);
			return 1;
		}
		ISOCD.ReadTOC(toc);
		end = toc[101] & 0xFFFFFF;
		tracks = toc[100] >> 16 & 0xFF;
		if (end != 150 + size) {
			printf("  FAIL %s: the lead-out is at %u, it has to be at %u\n", disc, end, 150 + size);
			return 1;
		}
		if (!first && !(first = calloc(end, 2352))) return 1;
		for (fad = 150; fad < end; fad++) {
			unsigned char *b = got[pass];

			memset(b, 0xA5, 2448);
			if (!ISOCD.ReadSectorFAD(fad, b)) {
				missing[pass]++;
				continue;
			}
			if (!pass) memcpy(first + (size_t)fad * 2352, b, 2352);
			else if (memcmp(first + (size_t)fad * 2352, b, 2352)) other++;
			if (memcmp(b, sync, sizeof sync)) continue;
			data++;
			if (b[12] != bcd(fad / 4500) || b[13] != bcd(fad / 75 % 60) || b[14] != bcd(fad % 75)) wrong++;
		}
		past += ISOCD.ReadSectorFAD(end, got[pass]) != 0;
		ISOCD.DeInit();
	}
	fill = 0;
	free(first);
	if (missing[0] || missing[1] || other || wrong || past || data != 2 * datas) {
		printf("  FAIL %s: of %u sectors %u were not found with zeros after the table and %u with ones; "
		       "%u read otherwise, %u data sectors in both readings and not %u, %u with another address, "
		       "the lead-out read %u times\n",
		       disc, size, missing[0], missing[1], other, data, 2 * datas, wrong, past);
		return 1;
	}
	printf("  ok   %s: %u track%s, all %u sectors read, %u of data, whatever is in the memory after the table\n",
	       disc, tracks, tracks == 1 ? "" : "s", size, datas);
	return 0;
}

int main(int argc, char **argv)
{
	static u32 toc[0xCC / 2];
	int before, i, fails = 0;

	if (argc < 4 || argc % 3 != 1) {
		fprintf(stderr, "usage: %s DISC.chd SECTORS DATA [DISC.chd SECTORS DATA ...]\n", argv[0]);
		return 2;
	}
	before = open_files();
	if (before < 0) {
		fprintf(stderr, "no /proc/self/fd\n");
		return 2;
	}
	for (i = 1; i <= 3; i++) {
		int in, after;

		if (ISOCD.Init(argv[1]) != 0) {
			printf("  FAIL game %d: the CHD did not load\n", i);
			return 1;
		}
		in = open_files();
		ISOCD.ReadTOC(toc);
		if (in != before + 1) {
			printf("  FAIL game %d: %d files open with the disc in, %d before it (one, the CHD, is right)\n",
			       i, in, before);
			fails++;
		}
		/* The track at FAD 150, the lead-out past it (isoTOC's 0 and
		 * 101, BuildTOC). The sectors are read below. */
		if (ISOCD.GetStatus() != 0 || (toc[0] & 0xFFFFFF) != 150 ||
		    (toc[101] & 0xFFFFFF) <= 150) {
			printf("  FAIL game %d: no disc there (status %d, track 1 at %u, lead-out %u)\n", i,
			       ISOCD.GetStatus(), (unsigned)(toc[0] & 0xFFFFFF), (unsigned)(toc[101] & 0xFFFFFF));
			fails++;
		}
		ISOCD.DeInit();
		after = open_files();
		if (after != before) {
			printf("  FAIL game %d: %d files open after it ended, %d before it\n", i, after, before);
			fails++;
		}
	}
	if (!fails) printf("  ok   three CHD games: one file open while each runs, none left after it\n");
	for (i = 1; i < argc; i += 3) fails += sectors(argv[i], atoi(argv[i + 1]), atoi(argv[i + 2]));
	return fails != 0;
}
