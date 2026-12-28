/* SPDX-License-Identifier: MIT */
/* art.c: the pictures in Files' lists. A folder of the card, a song, a
 * film, a save and a BIOS file wear ZyperOS's own system art, as they do on
 * the home, on the Storage page and on the File Transfer page: the designs
 * are the system's own files, opened from the system (zy_image_open_art),
 * and which one a folder wears is the system's to say (zy_card_art). A kind
 * with no design of the system's has a small picture, pixel art on a 16 x 16
 * grid, whose cells and colors are the design system's too (art_made.h); a
 * game's file wears its system's design. The lock is the design system's
 * sprite (data/lock.txt); the tick is drawn here. */
#include "files.h"

#include <SDL.h>

#include <stdio.h>
#include <string.h>
#include <strings.h>

#define GRID 16

struct art {
	const char *pal;            /* a letter and its 0xRRGGBB, in turn */
	unsigned    rgb[8];
	const char *rows[GRID];
};

/* The pictures themselves are the design system's (design/pixel/files/):
 * ART_PICTURE, ART_PAGE and the rest, written by design/tools/pixelart.py */
#include "art_made.h"

static const struct art *const OF_KIND[K_KINDS] = {
	[K_PIC] = &ART_PICTURE, [K_TEXT] = &ART_PAGE, [K_MUSIC] = &ART_RECORD, [K_VIDEO] = &ART_FILM,
	[K_ZIP] = &ART_ZIP, [K_SAVE] = &ART_FLOPPY, [K_BOOK] = &ART_BOOK, [K_SYS] = &ART_CHIP, [K_FILE] = &ART_PAGE_PLAIN,
};

static zy_color rgb(unsigned v)
{
	zy_color c = { (unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v, 255 };

	return c;
}

zy_color art_mix(zy_color a, zy_color b, int percent_of_a)
{
	zy_color c;

	c.r = (unsigned char)((a.r * percent_of_a + b.r * (100 - percent_of_a)) / 100);
	c.g = (unsigned char)((a.g * percent_of_a + b.g * (100 - percent_of_a)) / 100);
	c.b = (unsigned char)((a.b * percent_of_a + b.b * (100 - percent_of_a)) / 100);
	c.a = 255;
	return c;
}

static void fill_px(files *f, int x0, int y0, int x1, int y1, zy_color c)
{
	SDL_Renderer *r = zy_renderer(f->app);
	SDL_Rect box = { x0, y0, x1 - x0, y1 - y0 };

	if (box.w <= 0 || box.h <= 0) return;
	SDL_SetRenderDrawBlendMode(r, c.a == 255 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
	SDL_RenderFillRect(r, &box);
}

/* How many of the panel's pixels a cell takes so that `cells` of them are
 * nearest to `side` pixels: a whole number, for every cell the same */
static int cell_px(int side, int cells)
{
	const int n = (side + cells / 2) / cells;

	return n < 1 ? 1 : n;
}

/* One picture of the grid about the middle of a square `size` units a side:
 * each cell a box of whole pixels, all as large, runs of one color as one
 * box. `shade`: every cell
 * in that one color, for the shadow under it. */
static void put_art(files *f, const struct art *a, int x, int y, int size, const zy_color *shade)
{
	const int side = zy_px(f->app, x + size) - zy_px(f->app, x), cell = cell_px(side, GRID);
	const int px0 = zy_px(f->app, x) + (side - cell * GRID) / 2, py0 = zy_px(f->app, y) + (side - cell * GRID) / 2;

	for (int row = 0; row < GRID; row++) {
		const char *cells = a->rows[row];

		for (int col = 0; col < GRID;) {
			const char c = cells[col], *at = c == '.' ? NULL : strchr(a->pal, c);
			int end = col + 1;

			while (end < GRID && (shade ? cells[end] != '.' && c != '.' : cells[end] == c)) end++;
			if (at) {
				fill_px(f, px0 + col * cell, py0 + row * cell, px0 + end * cell, py0 + (row + 1) * cell,
				        shade ? *shade : rgb(a->rgb[at - a->pal]));
			}
			col = end;
		}
	}
}

/* ---- ZyperOS's system art ---- */

/* The system's plain folder */
#define ART_FOLDER "FOLDER"

/* The system's plain mark for games: the design of the card's games root */
#define ART_GAMES "ROMS"

/* The design of the system whose folder the file `path` is in, at any depth:
 * NULL where it is in none. A games root has a folder for each system; the
 * second card's top can be its games root itself. */
static const char *art_of_place(zy_app *app, int card, const char *path)
{
	const zy_dir_id dir = card == CARD_SECOND ? ZY_DIR_CARD2 : ZY_DIR_CARD;
	const char *top = cards_path(app, card), *one, *two;
	const size_t n = top ? strlen(top) : 0;
	const char *key = NULL;
	char folder[PATH_ROOM];

	if (!n || strncmp(path, top, n) || path[n] != '/' || !(one = strchr(path + n + 1, '/'))) return NULL;
	if ((two = strchr(one + 1, '/'))) {
		snprintf(folder, sizeof folder, "%.*s", (int)(two - path), path);
		key = zy_card_art(app, dir, folder);
	}
	if (!key && card == CARD_SECOND) {
		snprintf(folder, sizeof folder, "%.*s", (int)(one - path), path);
		key = zy_card_art(app, dir, folder);
	}
	return key;
}

void art_wear(zy_app *app, entry *e, int card, const char *path)
{
	/* What a file's kind wears where the system has a design for it: the
	 * one its folder at the card's top wears */
	static const char *const OF_FILE[K_KINDS] = {
		[K_MUSIC] = "MUSIC", [K_VIDEO] = "VIDEOS", [K_SAVE] = "SAVES", [K_SYS] = "BIOS",
	};
	const char *key = NULL;

	if (!e->folder && e->what.k == K_GAME) {
		/* Its ending says the system (kinds.c), or its folder does */
		if (!e->what.art && app && path) e->what.art = art_of_place(app, card, path);
		if (!e->what.art) e->what.art = ART_GAMES;
		return;
	}
	if (!e->folder) {
		e->what.art = OF_FILE[e->what.k];
		return;
	}
	/* One of the card's own folders at its top, or a system's folder in
	 * the games root under either of its names: the system says which
	 * design. Any other folder wears the system's plain one. */
	if (app && path) key = zy_card_art(app, card == CARD_SECOND ? ZY_DIR_CARD2 : ZY_DIR_CARD, path);
	e->what.art = key ? key : ART_FOLDER;
}

/* A design's picture, opened from the system when it is first drawn and
 * kept; NULL where the system has none, and then the picture drawn here
 * stands in */
static zy_image *design(files *f, const char *key)
{
	for (int i = 0; i < f->narts; i++)
		if (!strcmp(f->art[i].key, key)) return f->art[i].image;
	if (f->narts >= (int)(sizeof f->art / sizeof *f->art)) return NULL;
	f->art[f->narts].key = key;
	f->art[f->narts].image = zy_image_open_art(f->app, key);
	return f->art[f->narts++].image;
}

void art_close(files *f)
{
	for (int i = 0; i < f->narts; i++) zy_image_close(f->art[i].image);
	f->narts = 0;
	for (int i = 0; i < CARDS; i++) {
		zy_image_close(f->card_art[i]);
		f->card_art[i] = NULL;
		f->card_asked[i] = false;
	}
	f->lock_asked = false;
}

void art_icon(files *f, const entry *e, int x, int y, int size)
{
	const zy_theme *t = zy_theme_of(f->app);
	const struct art *a = OF_KIND[e->what.k];
	zy_image *worn = e->what.art ? design(f, e->what.art) : NULL;
	zy_color shade = t->ink;

	if (worn) {
		/* A design has air round it in its square: a third larger than
		 * the place, about its middle, as the Storage page's rows have
		 * it (64 in a row). Each pixel a sharp square, as the home draws
		 * a design. */
		const int side = size * 4 / 3;

		zy_image_draw(worn, x - (side - size) / 2, y - (side - size) / 2, side, side, ZY_IMAGE_NEAREST);
		return;
	}
	/* A folder is the system's design and no drawing of the app's: where
	 * the system has no art to open, a folder's row has its name alone */
	if (e->folder) return;
	if (!a) a = &ART_PAGE_PLAIN;
	/* A hard shadow a step under it, as pixel art has */
	shade.a = 56;
	put_art(f, a, x, y + (size >= 96 ? 4 : 2), size, &shade);
	put_art(f, a, x, y, size, NULL);
}

/* ---- Marks ---- */

/* The design system's lock, a sprite as text: a row a line, a cell a letter,
 * "." for none, a line that starts with "#" a note (make-card.py copies it) */
static void lock_read(files *f)
{
	const char *dir = zy_dir(f->app, ZY_DIR_APP);
	char path[PATH_ROOM], row[64];
	FILE *in;

	f->lock_asked = true;
	f->lock_w = f->lock_h = 0;
	if (!dir || snprintf(path, sizeof path, "%s/data/lock.txt", dir) >= (int)sizeof path || !(in = fopen(path, "r"))) return;
	while (f->lock_h < LOCK_CELLS && fgets(row, sizeof row, in)) {
		const int n = (int)strcspn(row, "\r\n");

		if (!n || row[0] == '#' || n > LOCK_CELLS) continue;
		memset(f->lock[f->lock_h], '.', LOCK_CELLS);
		memcpy(f->lock[f->lock_h++], row, (size_t)n);
		if (n > f->lock_w) f->lock_w = n;
	}
	fclose(in);
}

void art_lock(files *f, int cx, int cy, zy_color c)
{
	if (!f->lock_asked) lock_read(f);
	if (f->lock_w && f->lock_h) {
		/* In the text's color, about its middle, 26 units tall or as
		 * near as whole pixels a cell come */
		const int most = f->lock_w > f->lock_h ? f->lock_w : f->lock_h, cell = cell_px(zy_px(f->app, 26), most);
		const int x0 = zy_px(f->app, cx) - f->lock_w * cell / 2, y0 = zy_px(f->app, cy) - f->lock_h * cell / 2;

		for (int y = 0; y < f->lock_h; y++)
			for (int x = 0; x < f->lock_w; x++)
				if (f->lock[y][x] != '.') fill_px(f, x0 + x * cell, y0 + y * cell, x0 + (x + 1) * cell, y0 + (y + 1) * cell, c);
		return;
	}
	/* The sprite did not open: the lock's shape, for what it says */
	/* 26 units: a body 16 x 11 under a shackle */
	zy_fill_round(f->app, cx - 8, cy - 1, 16, 12, 3, c);
	zy_ring(f->app, cx, cy - 4, 6, 3, -90, 90, c);
	zy_fill_round(f->app, cx - 6, cy - 4, 3, 4, 0, c);
	zy_fill_round(f->app, cx + 3, cy - 4, 3, 4, 0, c);
}

void art_tick(files *f, int cx, int cy)
{
	const zy_theme *t = zy_theme_of(f->app);

	zy_fill_round(f->app, cx - 15, cy - 15, 30, 30, 15, t->accent_ink);
	art_check(f, cx, cy, 20, t->ground);
}

void art_more(files *f, int cx, int y, bool down)
{
	const float x = (float)cx, top = (float)(down ? y : y + 12), tip = (float)(down ? y + 12 : y);
	const float xy[6] = { x - 12, top, x + 12, top, x, tip };

	zy_fill_poly(f->app, xy, 3, zy_theme_of(f->app)->text_dim);
}

const char *art_card_name(int which)
{
	return which == CARD_SECOND ? "data/card-2.png" : "data/card.png";
}

void art_card(files *f, int which, int x, int y, int size, zy_color c, zy_color back)
{
	zy_image *art;
	int pw = 0, ph = 0;

	/* The design system's microSD card, and for the second card the one
	 * with a 2 for its label, which the pack carries (make-card.py): the
	 * system's art has no key for them yet */
	if (!f->card_asked[which]) {
		f->card_asked[which] = true;
		f->card_art[which] = zy_image_open_file(f->app, art_card_name(which), 0);
	}
	art = f->card_art[which];
	if (art && zy_image_size(art, &pw, &ph) && pw > 0 && ph > 0) {
		/* Pixel art on a grid of 4 pixels a cell, 18 by 22: drawn with a
		 * whole number of the screen's pixels to a cell, about 80 units
		 * tall, at its own shape, from the place's left edge and about
		 * its middle */
		const int cells = ph / 4, most = zy_px(f->app, 80);
		int cell = (most + cells / 2) / cells, w, h;

		if (cell < 1) cell = 1;
		w = zy_units(f->app, cell * (pw / 4));
		h = zy_units(f->app, cell * cells);
		zy_image_draw(art, x, y + (size - h) / 2, w, h, ZY_IMAGE_NEAREST);
		return;
	}
	/* The picture did not open: the card's mark, in one color */
	/* A memory card in a square of 100: its top right corner cut, and a
	 * notch in its right side, in the color it stands on */
	static const float BODY[] = { 18, 7, 64, 7, 82, 25, 82, 93, 18, 93 };
	static const float NOTCH[] = { 83, 39, 83, 61, 75, 54, 75, 46 };
	float xy[10];

	for (int i = 0; i < 5; i++) {
		xy[2 * i] = (float)x + BODY[2 * i] * (float)size / 100;
		xy[2 * i + 1] = (float)y + BODY[2 * i + 1] * (float)size / 100;
	}
	zy_fill_poly(f->app, xy, 5, c);
	for (int i = 0; i < 4; i++) {
		xy[2 * i] = (float)x + NOTCH[2 * i] * (float)size / 100;
		xy[2 * i + 1] = (float)y + NOTCH[2 * i + 1] * (float)size / 100;
	}
	zy_fill_poly(f->app, xy, 4, back);
}

void art_check(files *f, int cx, int cy, int size, zy_color c)
{
	const float k = (float)size / 24, x = (float)cx, y = (float)cy;

	zy_line(f->app, x - 6.5f * k, y + 0.8f * k, x - 2.6f * k, y + 4.6f * k, 3.2f * k, c);
	zy_line(f->app, x - 2.6f * k, y + 4.6f * k, x + 6.5f * k, y - 4.2f * k, 3.2f * k, c);
}

void art_box(files *f, int x, int y, int w, int h, int r, zy_color fill, zy_color edge, int line)
{
	zy_fill_round(f->app, x, y, w, h, r, edge);
	zy_fill_round(f->app, x + line, y + line, w - 2 * line, h - 2 * line, r > line ? r - line : 0, fill);
}

void art_fade(files *f, int x, int y, int w, int h, zy_color c, bool left_solid)
{
	const int x0 = zy_px(f->app, x), x1 = zy_px(f->app, x + w), y0 = zy_px(f->app, y), y1 = zy_px(f->app, y + h);

	for (int px = x0; px < x1; px++) {
		const int far = left_solid ? x1 - 1 - px : px - x0;
		zy_color k = c;

		k.a = (unsigned char)(c.a * far / (x1 - x0 > 1 ? x1 - x0 - 1 : 1));
		if (k.a) fill_px(f, px, y0, px + 1, y1, k);
	}
}

void art_fade_down(files *f, int x, int y, int w, int h, zy_color c, int from, int to)
{
	const int x0 = zy_px(f->app, x), x1 = zy_px(f->app, x + w), y0 = zy_px(f->app, y), y1 = zy_px(f->app, y + h);

	for (int py = y0; py < y1; py++) {
		zy_color k = c;

		k.a = (unsigned char)(from + (to - from) * (py - y0) / (y1 - y0 > 1 ? y1 - y0 - 1 : 1));
		if (k.a) fill_px(f, x0, py, x1, py + 1, k);
	}
}
