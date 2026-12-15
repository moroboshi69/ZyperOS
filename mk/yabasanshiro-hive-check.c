/* SPDX-License-Identifier: GPL-3.0-only */
/* The Saturn core's Beehive packs (yabause/src/beehive/hive_disc.c in
 * moroboshi69/yabasanshiro-beehive), checked by mk/build-yabasanshiro-beehive.sh
 * inside its build container, against the tree it has just built the core
 * from. A pack is read through the core's own CD reader (cd-libretro.c, the
 * ISOCD interface the emulator reads discs through) and held to the same
 * disc's CUE sheet. The disc is tools/saturn-hive-fixtures.py's, made up,
 * and its pack tools/fixtures/saturn-hive/saturn-test.hive:
 *
 *   yabasanshiro-hive-check DISC.hive DISC.cue
 *
 * - the table of contents the core builds from the pack (isoTOC: every
 *   track's type and FAD, the first and last track, the lead-out) is the one
 *   it builds from the CUE sheet;
 * - every sector of every data track, its stored pregap and the gaps the pack
 *   leaves out, all 2352 bytes, is the disc's: the pack rebuilds sync,
 *   header, EDC and ECC from the user data, and the gaps;
 * - each audio track, its stored pregap with it, lines up with the disc's:
 *   Ogg Vorbis isn't the disc's bytes, so the loudness, sixteen steps a
 *   sector, is compared: it matches best with no shift, and closely, which
 *   a track read from the wrong place, at the wrong rate or in the wrong
 *   byte order doesn't; a track silent on the disc is silent in the pack;
 * - the pack leaves no file open once the game ends (Linux: /proc/self/fd).
 *
 * The disc is read here from the files the CUE sheet lists, not through the
 * core's CUE reader: that reader reads none of an audio track's INDEX 00
 * pregap (it ends each track at the next one's INDEX 01, so the pregap is
 * read past the end of the previous track's file, as zeros), and the core's
 * CHD reader can't read the last track's last sectors. Both are the
 * upstream core's own; a pack gives these sectors as the disc has them. */
#include <dirent.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core.h"
#include "cdbase.h"
#include "hive_disc.h"
#include "lec.h"

#define STEPS 16           /* loudness steps a sector */
/* The music lines up when the best match of the pack's loudness with the
 * disc's is with no shift (within four sectors either way), and that match
 * is 0.9 or more. Measured with SHIFTED=1 on Sonic R, Panzer Dragoon and
 * Shining Force III, packed at Beehive's default quality, Handheld (Ogg Vorbis q4; 36 tracks): in
 * place 0.9607 at the lowest (Panzer Dragoon's quiet orchestral tracks),
 * a sector off 0.8722 at the highest, byte-swapped 0.3000 at the highest. */
#define MIN_CORRELATION 0.9
#define MAX_LAG (4 * STEPS)  /* a misread up to four sectors either way */

/* What cd-libretro.c calls of the rest of the core, which is not linked */
void YabSetError(int type, const void *extra)
{
	fprintf(stderr, "  (the reader said error %d: %s)\n", type, extra ? (const char *)extra : "");
}

void YuiMsg(const char *format, ...)
{
	(void)format;
}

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
	return n - 1;
}

/* ---- the disc, from the CUE sheet's files ------------------------------ */

struct bin { FILE *f; long lba, sectors; };
struct gap { long lba, sectors; int data; };      /* a PREGAP no file holds */
static struct bin bins[100];
static struct gap gaps[100];
static int nbins, ngaps;

static long msf(const char *s)
{
	int m = 0, sec = 0, fr = 0;
	sscanf(s, "%d:%d:%d", &m, &sec, &fr);
	return (m * 60L + sec) * 75 + fr;
}

static int read_cue(const char *cue)
{
	char line[1024], dir[1024], path[2048], *slash;
	FILE *f = fopen(cue, "r");
	long pos = 0;
	int data = 0;

	if (!f) return -1;
	snprintf(dir, sizeof(dir), "%s", cue);
	slash = strrchr(dir, '/');
	if (slash) slash[1] = '\0'; else dir[0] = '\0';
	while (fgets(line, sizeof(line), f)) {
		char *p = line, *q;
		while (*p == ' ' || *p == '\t') p++;
		if (!strncmp(p, "FILE", 4) && (q = strchr(p, '"')) != NULL) {
			char *e = strchr(q + 1, '"');
			if (!e || nbins == 100) return -1;
			*e = '\0';
			if (nbins) pos = bins[nbins - 1].lba + bins[nbins - 1].sectors;
			snprintf(path, sizeof(path), "%s%s", dir, q + 1);
			bins[nbins].f = fopen(path, "rb");
			if (!bins[nbins].f) { printf("  FAIL can't open %s\n", path); return -1; }
			fseek(bins[nbins].f, 0, SEEK_END);
			bins[nbins].sectors = ftell(bins[nbins].f) / 2352;
			bins[nbins].lba = pos;
			nbins++;
		} else if (!strncmp(p, "TRACK", 5)) {
			data = strstr(p, "AUDIO") == NULL;
		} else if (!strncmp(p, "PREGAP", 6) && nbins && ngaps < 100) {
			long n = msf(p + 6);
			gaps[ngaps].lba = bins[nbins - 1].lba;
			gaps[ngaps].sectors = n;
			gaps[ngaps].data = data;
			ngaps++;
			bins[nbins - 1].lba += n;
		}
	}
	fclose(f);
	return nbins ? 0 : -1;
}

/* The sector at lba as the disc has it: a file's, or a gap's (silence, or an
 * empty Mode 1 sector before a data track, as chdman writes it) */
static void disc_sector(long lba, uint8_t *buf)
{
	int i;

	memset(buf, 0, 2352);
	for (i = 0; i < nbins; i++)
		if (lba >= bins[i].lba && lba < bins[i].lba + bins[i].sectors) {
			fseek(bins[i].f, (lba - bins[i].lba) * 2352, SEEK_SET);
			if (fread(buf, 1, 2352, bins[i].f) != 2352) memset(buf, 0, 2352);
			return;
		}
	for (i = 0; i < ngaps; i++)
		if (lba >= gaps[i].lba && lba < gaps[i].lba + gaps[i].sectors) {
			if (gaps[i].data) lec_encode_mode1_sector((uint32_t)(lba + 150), buf);
			return;
		}
}

/* ---- comparing ---------------------------------------------------------- */

static void loudness(const uint8_t *buf, double *loud)
{
	int i, k, n = 588 / STEPS;

	for (k = 0; k < STEPS; k++) {
		double sum = 0;
		for (i = k * n; i < (k + 1) * n; i++) {
			int16_t l = (int16_t)(buf[i * 4] | (buf[i * 4 + 1] << 8));
			int16_t r = (int16_t)(buf[i * 4 + 2] | (buf[i * 4 + 3] << 8));
			sum += fabs((double)l) + fabs((double)r);
		}
		loud[k] = sum / n;
	}
}

/* Correlation of the disc's loudness a with the pack's b read lag steps
 * later, over the steps both have */
static double correlation(const double *a, const double *b, long n, int lag)
{
	double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0, m = 0, va, vb;
	long j;

	for (j = MAX_LAG; j < n - MAX_LAG; j++) {
		double x = a[j], y = b[j + lag];
		sa += x; sb += y; saa += x * x; sbb += y * y; sab += x * y; m++;
	}
	if (m == 0) return 0;
	va = saa - sa * sa / m;
	vb = sbb - sb * sb / m;
	return va > 0 && vb > 0 ? (sab - sa * sb / m) / sqrt(va * vb) : 0;
}

/* For the measurement the bound comes from (SHIFTED=1): the track's loudness
 * with the pack's samples read byte-swapped */
static double swapped_correlation(int t, long from, const struct beehive_track *tracks)
{
	long lba, n = 0, cap = (tracks[t].end - from) * STEPS;
	double *a = malloc(sizeof(double) * cap), *b = malloc(sizeof(double) * cap), r;
	static uint8_t hb2[2448], db2[2352];
	int i;

	for (lba = tracks[t].start - tracks[t].pregap; lba < tracks[t].end; lba++) {
		ISOCD.ReadSectorFAD((u32)(lba + 150), hb2);
		for (i = 0; i < 2352; i += 2) { uint8_t x = hb2[i]; hb2[i] = hb2[i + 1]; hb2[i + 1] = x; }
		disc_sector(lba, db2);
		loudness(db2, a + n);
		loudness(hb2, b + n);
		n += STEPS;
	}
	r = correlation(a, b, n, 0);
	free(a);
	free(b);
	return r;
}

int main(int argc, char **argv)
{
	static u32 htoc[0xCC / 2], ctoc[0xCC / 2];
	static uint8_t hb[2448], db[2352];
	struct beehive_track tracks[99];
	int ntracks, t, fails = 0, before, i;
	long disc_end, data = 0, audio = 0;
	double lowest = 1;

	if (argc != 3) {
		fprintf(stderr, "usage: %s DISC.hive DISC.cue\n", argv[0]);
		return 2;
	}
	before = open_files();
	if (before < 0) {
		fprintf(stderr, "no /proc/self/fd\n");
		return 2;
	}

	/* The TOC from the CUE sheet, through the core's CUE reader */
	if (ISOCD.Init(argv[2]) != 0) {
		printf("  FAIL %s did not load\n", argv[2]);
		return 1;
	}
	ISOCD.ReadTOC(ctoc);
	ISOCD.DeInit();

	if (read_cue(argv[2]) != 0) {
		printf("  FAIL can't read %s\n", argv[2]);
		return 1;
	}
	before = open_files();   /* the disc's files open, the pack not yet */

	/* The pack, through the core */
	if (ISOCD.Init(argv[1]) != 0) {
		printf("  FAIL %s did not load\n", argv[1]);
		return 1;
	}
	ISOCD.ReadTOC(htoc);
	if (memcmp(htoc, ctoc, sizeof(htoc)) != 0) {
		for (i = 0; i < 102; i++)
			if (htoc[i] != ctoc[i])
				printf("  FAIL TOC entry %d: %08x from the pack, %08x from the CUE sheet\n", i,
				       (unsigned)htoc[i], (unsigned)ctoc[i]);
		return 1;
	}
	ntracks = hive_disc_info()->tracks;
	memcpy(tracks, hive_disc_info()->toc, sizeof(tracks[0]) * ntracks);
	disc_end = hive_disc_info()->disc_end;

	for (t = 0; t < ntracks; t++) {
		long first = tracks[t].start - tracks[t].pregap;
		long from = t ? tracks[t - 1].end : 0;     /* a gap the pack leaves out, then the track */
		long to = tracks[t].end, lba;
		int is_audio = tracks[t].audio;
		long n = 0, cap = (to - from) * STEPS;
		double *la = is_audio ? malloc(sizeof(double) * cap) : NULL;
		double *lb = is_audio ? malloc(sizeof(double) * cap) : NULL;
		double loudest = 0;

		for (lba = from; lba < to; lba++) {
			if (!ISOCD.ReadSectorFAD((u32)(lba + 150), hb)) {
				if (fails++ < 20) printf("  FAIL sector at FAD %ld didn't read from the pack\n", lba + 150);
				continue;
			}
			disc_sector(lba, db);
			if (!is_audio || lba < first) {
				/* data, or a gap the pack generates: the disc's bytes */
				data++;
				if (memcmp(hb, db, 2352) != 0 && fails++ < 20)
					printf("  FAIL sector at FAD %ld (track %d%s): not the disc's bytes\n", lba + 150,
					       t + 1, lba < first ? ", the gap before it" : "");
			} else {
				int k;
				loudness(db, la + n);
				loudness(hb, lb + n);
				for (k = 0; k < STEPS; k++)
					if (lb[n + k] > loudest) loudest = lb[n + k];
				n += STEPS;
			}
		}
		if (is_audio && n > 0) {
			int lag, best = 0;
			double r0 = correlation(la, lb, n, 0), rbest = r0, quiet = 1;
			long j;
			for (j = 0; j < n && quiet; j++) quiet = la[j] == 0;
			audio++;
			if (quiet) {
				/* silence on the disc: silence in the pack, within one step */
				if (loudest > 2) {
					printf("  FAIL track %d: silent on the disc, loudness up to %.1f in the pack\n", t + 1, loudest);
					fails++;
				}
			} else {
				for (lag = -MAX_LAG; lag <= MAX_LAG; lag++) {
					double r = correlation(la, lb, n, lag);
					if (r > rbest) { rbest = r; best = lag; }
				}
				if (best != 0 || !(r0 >= MIN_CORRELATION)) {
					printf("  FAIL track %d: its music doesn't line up with the disc's (%.4f in place, best %.4f %+.2f sectors off)\n",
					       t + 1, r0, rbest, best / (double)STEPS);
					fails++;
				} else {
					if (r0 < lowest) lowest = r0;
					if (getenv("SHIFTED"))
						printf("  track %d: %.4f in place, %.4f a sector off, %.4f byte-swapped\n", t + 1, r0,
						       correlation(la, lb, n, STEPS), swapped_correlation(t, from, tracks));
				}
			}
		}
		free(la);
		free(lb);
	}
	ISOCD.DeInit();
	if (open_files() != before) {
		printf("  FAIL %d files open after the game ended, %d before it\n", open_files(), before);
		fails++;
	}
	if (fails) {
		printf("  FAIL %d differences\n", fails);
		return 1;
	}
	printf("  ok   %ld sectors to the lead-out: the TOC, %ld data and gap sectors the disc's, %d audio tracks lined up (lowest %.4f), no file left open\n",
	       disc_end, data, (int)audio, lowest);
	return 0;
}
