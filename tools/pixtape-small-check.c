/* SPDX-License-Identifier: GPL-3.0-only */
/* The small tape of Quick Settings' song tile (src/pixtape_small.h), its
 * cells alone: seven styles, each with a whole outline that reads on both
 * grounds of a tile in both themes; each another picture; Cover Band the
 * cover's color and no other style; two hubs that go round in four steps
 * and change nothing else; and the tape inside the tile's box at every
 * screen's scale.
 *
 *   pixtape-small-check             the rows
 *   pixtape-small-check --pam DIR   also writes each style and each hub step as PAM images */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/design.h"
#include "../src/pixtape_small.h"

static int fails;

#define CHECK(cond, ...) do { \
	if (!(cond)) { fails++; printf("  FAIL "); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

static const char *const NAME[MP4T_COUNT] = { "pinstripe", "cover-band", "ferric", "metal", "clear", "red", "worn" };
static const char *pam_dir;

static void dump(const char *name, const uint32_t *px, int w, int h)
{
	char path[512];
	FILE *f;
	int i;

	if (!pam_dir) return;
	snprintf(path, sizeof path, "%s/%s.pam", pam_dir, name);
	if (!(f = fopen(path, "wb"))) return;
	fprintf(f, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", w, h);
	for (i = 0; i < w * h; i++) {
		unsigned char p[4] = { px[i] >> 16 & 255, px[i] >> 8 & 255, px[i] & 255, px[i] >> 24 };

		fwrite(p, 1, 4, f);
	}
	fclose(f);
}

#define AT(px, r, c) ((px)[(r) * PTS_W + (c)])
#define A(v) ((int)((v) >> 24))

/* How far a color is from a ground, the three parts' differences added */
static int far_from(uint32_t v, ds_rgb g)
{
	return abs((int)(v >> 16 & 255) - g.r) + abs((int)(v >> 8 & 255) - g.g) + abs((int)(v & 255) - g.b);
}

/* The outline: in each row and each column the first and the last cell that
 * is there are the same solid color, and that color reads on every ground a
 * tile has */
static void outline(mp4t_id style, const uint32_t *px)
{
	const uint32_t line = AT(px, 0, PTS_W / 2);
	int r, c, th;

	CHECK(A(line) == 255, "%s: the outline is not solid", NAME[style]);
	for (r = 0; r < PTS_H; r++) {
		int first = -1, last = -1;

		for (c = 0; c < PTS_W; c++)
			if (A(AT(px, r, c))) { if (first < 0) first = c; last = c; }
		CHECK(first >= 0 && first <= 2 && last >= PTS_W - 3, "%s: row %d does not reach the tape's sides", NAME[style], r);
		if (first >= 0) CHECK(AT(px, r, first) == line && AT(px, r, last) == line, "%s: row %d does not begin and end with the outline", NAME[style], r);
	}
	for (c = 0; c < PTS_W; c++) {
		int first = -1, last = -1;

		for (r = 0; r < PTS_H; r++)
			if (A(AT(px, r, c))) { if (first < 0) first = r; last = r; }
		CHECK(first >= 0 && first <= 2 && last >= PTS_H - 3, "%s: column %d does not reach the tape's top and bottom", NAME[style], c);
		if (first >= 0) CHECK(AT(px, first, c) == line && AT(px, last, c) == line, "%s: column %d does not begin and end with the outline", NAME[style], c);
	}
	/* The corners are round: nothing in the four corner cells */
	CHECK(!A(AT(px, 0, 0)) && !A(AT(px, 0, PTS_W - 1)) && !A(AT(px, PTS_H - 1, 0)) && !A(AT(px, PTS_H - 1, PTS_W - 1)),
	      "%s: a corner cell is filled", NAME[style]);
	for (th = 0; th < DS_THEMES; th++) {
		CHECK(far_from(line, DS_THEME[th].raised) >= 60, "%s: the outline is lost on %s's raised tile (%d)", NAME[style],
		      DS_THEME[th].name, far_from(line, DS_THEME[th].raised));
		CHECK(far_from(line, DS_THEME[th].accent) >= 60, "%s: the outline is lost on %s's accent tile (%d)", NAME[style],
		      DS_THEME[th].name, far_from(line, DS_THEME[th].accent));
	}
}

/* The label: some solid cell inside the tape is far from the outline, on
 * every style, so the tape is more than a dark block on a dark tile */
static void label(mp4t_id style, const uint32_t *px)
{
	const uint32_t line = AT(px, 0, PTS_W / 2);
	int r, c, th, light = 0;

	for (r = 2; r < PTS_H - 2; r++)
		for (c = 2; c < PTS_W - 2; c++) {
			const uint32_t v = AT(px, r, c);
			bool reads = A(v) == 255;

			for (th = 0; th < DS_THEMES && reads; th++) reads = far_from(v, DS_THEME[th].raised) >= 90 && far_from(v, DS_THEME[th].accent) >= 90;
			if (reads && v != line) light++;
		}
	CHECK(light >= 40, "%s: only %d cells inside read on every ground", NAME[style], light);
}

static void hubs(mp4t_id style, const uint32_t *still)
{
	uint32_t hub[PTS_STEPS][PTS_HUB * PTS_HUB];
	char name[64];
	int full, s, t, i, r, c;

	for (full = 1; full >= 0; full--) {
		const int x0 = full ? PTS_HUB_X0 : PTS_HUB_X1;

		for (s = 0; s < PTS_STEPS; s++) {
			pts_hub(style, s, full, hub[s]);
			snprintf(name, sizeof name, "hub-%s-%s-%d", NAME[style], full ? "full" : "empty", s);
			dump(name, hub[s], PTS_HUB, PTS_HUB);
		}
		/* The first step is what the still tape has there */
		for (r = 0; r < PTS_HUB; r++)
			for (c = 0; c < PTS_HUB; c++)
				CHECK(hub[0][r * PTS_HUB + c] == AT(still, PTS_HUB_Y + r, x0 + c), "%s: the %s hub's first step is not the still tape's (%d, %d)",
				      NAME[style], full ? "full" : "empty", r, c);
		/* Each step another picture: one lit cell of the hole, in another place */
		for (s = 0; s < PTS_STEPS; s++)
			for (t = s + 1; t < PTS_STEPS; t++) {
				int differ = 0;

				for (i = 0; i < PTS_HUB * PTS_HUB; i++) differ += hub[s][i] != hub[t][i];
				CHECK(differ == 2, "%s: the %s hub's steps %d and %d differ in %d cells, not 2", NAME[style], full ? "full" : "empty", s, t, differ);
			}
	}
}

/* The tile's box is 128 x 96 units; a cell is as many pixels as the pixel
 * marks' (src/osdbar.c: 3 a unit, to whole pixels, 1 at the least) */
static void fits(void)
{
	static const float SCALE[] = { 0.625f, 0.6818f, 0.7882f, 0.9357f, 1.0f };
	unsigned k;

	for (k = 0; k < sizeof SCALE / sizeof SCALE[0]; k++) {
		const int cell = (int)lroundf(3.0f * SCALE[k]) > 1 ? (int)lroundf(3.0f * SCALE[k]) : 1;
		const float bw = 128.0f * SCALE[k], bh = 96.0f * SCALE[k];

		/* Half a pixel over at one scale is no pixel on the panel */
		CHECK(PTS_W * cell <= bw + 0.5f && PTS_H * cell <= bh + 0.5f, "at scale %.4f the tape is %d x %d pixels in a box of %.1f x %.1f",
		      (double)SCALE[k], PTS_W * cell, PTS_H * cell, (double)bw, (double)bh);
		CHECK(PTS_W * cell >= bw * 0.6f, "at scale %.4f the tape is only %d pixels wide in a box of %.1f", (double)SCALE[k], PTS_W * cell, (double)bw);
	}
}

int main(int argc, char **argv)
{
	static uint32_t px[MP4T_COUNT][PTS_W * PTS_H], band[PTS_W * PTS_H];
	const uint32_t blue = 0xff3f7fb5u;
	char name[64];
	int s, t, i, n;

	if (argc == 3 && !strcmp(argv[1], "--pam")) pam_dir = argv[2];
	for (s = 0; s < MP4T_COUNT; s++) {
		pts_cells((mp4t_id)s, 0, px[s]);
		snprintf(name, sizeof name, "tape-%s", NAME[s]);
		dump(name, px[s], PTS_W, PTS_H);
		outline((mp4t_id)s, px[s]);
		label((mp4t_id)s, px[s]);
		hubs((mp4t_id)s, px[s]);
	}
	for (s = 0; s < MP4T_COUNT; s++)
		for (t = s + 1; t < MP4T_COUNT; t++)
			CHECK(memcmp(px[s], px[t], sizeof px[s]), "%s and %s are the same picture", NAME[s], NAME[t]);
	/* The cover's color: Cover Band's band, and no other style's anything */
	for (s = 0; s < MP4T_COUNT; s++) {
		pts_cells((mp4t_id)s, blue & 0xffffff, band);
		for (i = n = 0; i < PTS_W * PTS_H; i++) n += band[i] == blue;
		if (s == MP4T_BAND) {
			CHECK(n >= 3 * 30, "Cover Band has %d cells of the cover's color", n);
			dump("tape-cover-band-blue", band, PTS_W, PTS_H);
			for (i = n = 0; i < PTS_W * PTS_H; i++) n += px[s][i] == blue;
			CHECK(n == 0, "Cover Band with no cover has the cover's color");
		} else {
			CHECK(!memcmp(px[s], band, sizeof band), "%s changed with the cover's color", NAME[s]);
		}
	}
	/* A style that is none: the first one */
	pts_cells((mp4t_id)99, 0, band);
	CHECK(!memcmp(band, px[MP4T_DEFAULT], sizeof band), "a style that is none is not the first style");
	fits();
	if (fails) { printf("pixtape-small-check: %d failed\n", fails); return 1; }
	printf("pixtape-small-check: seven small tapes, each outlined and read on both tiles of both themes, hubs in four steps, inside the tile's box\n");
	return 0;
}
