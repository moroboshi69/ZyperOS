/* SPDX-License-Identifier: GPL-3.0-only */
/* The pixel art of design/pixel/ as the launcher draws it (src/ds/pixel.c),
 * held to whole pixels.
 *
 * A sprite is cells, and a cell is a whole number of the panel's pixels on
 * every handheld: never a picture resized (DESIGN.md 10.1). So every sprite
 * is drawn here at each handheld's scale, from a left edge and about a
 * middle that are on no whole pixel, and read back: each cell is a square of one color, the color
 * its letter has in the palette, as many pixels a side as ds_pixel_cell
 * says; an empty cell leaves the ground alone; and nothing is drawn outside
 * the sprite's cells. The same picture drawn again is the same pixels, and
 * so is one drawn after its textures were freed.
 *
 * The cell at each scale is held too: three pixels in the row's box on a
 * 640 x 480 panel, where the art is smallest, and never a picture taller
 * than a row. */
#include <SDL.h>
#include <stdio.h>
#include <string.h>

#include "ds/layout.h"
#include "ds/pixel.h"
#include "pixelart.h"

#define SIDE 160

static int failures;

static void fail(const char *what)
{
	printf("FAIL %s\n", what);
	failures++;
}

static const char *const NAME[] = {
	"rumble", "lights", "internet", "card", "folder",
	"world", "offline", "update", "torn", "shut", "empty", "stopped", "open",
	"shutter", "lock", "seat", "key", "key-down",
	"tv", "cassette", "mp4-search", "mp4-films", "mp4-shuffle", "mp4-artist",
	"mp4-songs", "mp4-queue", "mp4-lyrics", "mp4-chapters", "mp4-now",
};
static const char *const *const ROWS[] = {
	PIXEL_ASKS_RUMBLE, PIXEL_ASKS_LIGHTS, PIXEL_ASKS_INTERNET, PIXEL_ASKS_CARD, PIXEL_ASKS_FOLDER,
	PIXEL_STORE_WORLD, PIXEL_STORE_OFFLINE, PIXEL_STORE_UPDATE, PIXEL_STORE_TORN, PIXEL_STORE_SHUT,
	PIXEL_STORE_EMPTY, PIXEL_STORE_STOPPED, PIXEL_STORE_OPEN,
	PIXEL_PARTS_SHUTTER, PIXEL_PARTS_LOCK, PIXEL_PARTS_SEAT, PIXEL_PARTS_KEY, PIXEL_PARTS_KEY_DOWN,
	PIXEL_COLOR_TV, PIXEL_COLOR_CASSETTE, PIXEL_PARTS_MP4_SEARCH, PIXEL_PARTS_MP4_FILMS,
	PIXEL_PARTS_MP4_SHUFFLE, PIXEL_PARTS_MP4_ARTIST, PIXEL_PARTS_MP4_SONGS, PIXEL_PARTS_MP4_QUEUE,
	PIXEL_PARTS_MP4_LYRICS, PIXEL_PARTS_MP4_CHAPTERS, PIXEL_PARTS_MP4_NOW,
};

_Static_assert(SDL_arraysize(NAME) == DS_PIXEL_COUNT, "list every sprite name");
_Static_assert(SDL_arraysize(ROWS) == DS_PIXEL_COUNT, "check every sprite's pixels");

/* Each panel's pixels a unit (DESIGN.md 2), and the cell a sprite has there
 * in the rows' box: of what an app asks for (14 cells), and of the store's
 * states (22) */
static const struct { const char *who; float sc; int cell, state; } PANEL[] = {
	{ "the Pixel 2 and the R36S (640 x 480)", 640.0f / 1024.0f, 3, 2 },
	{ "the R36S Plus (720 x 720)", 720.0f / 1056.0f, 3, 2 },
	{ "the Smart Pro (1280 x 720)", 1280.0f / 1624.0f, 4, 2 },
	{ "the Brick Pro (1024 x 768)", 1024.0f / 1184.0f, 4, 3 },
	{ "the Brick (1024 x 768)", 1.0f, 5, 3 },
};

static Uint32 color_of(char letter)
{
	size_t i;

	for (i = 0; i < sizeof PIXEL_PALETTE / sizeof PIXEL_PALETTE[0]; i++)
		if (PIXEL_PALETTE[i].letter == letter && PIXEL_PALETTE[i].rgb >= 0)
			return 0xFF000000u | (Uint32)PIXEL_PALETTE[i].rgb;
	return 0;
}

int main(void)
{
	/* a ground no sprite has */
	const Uint32 ground = 0xFFFF00FFu;
	static Uint32 first[SIDE * SIDE];
	SDL_Surface *s;
	SDL_Renderer *r;
	size_t k;
	int p, x, y, cells = 0;

	if (DS_APP_ASK_ART != DS_CONFIRM_ASK_ART) fail("the page's box and the question's differ: one picture, one size");
	if (SDL_Init(0) != 0) {
		printf("FAIL SDL: %s\n", SDL_GetError());
		return 1;
	}
	s = SDL_CreateRGBSurfaceWithFormat(0, SIDE, SIDE, 32, SDL_PIXELFORMAT_ARGB8888);
	r = s ? SDL_CreateSoftwareRenderer(s) : NULL;
	if (!r) {
		printf("FAIL a software renderer: %s\n", SDL_GetError());
		return 1;
	}
	for (k = 0; k < sizeof PANEL / sizeof PANEL[0]; k++) {
		const float sc = PANEL[k].sc;
		const int cell = ds_pixel_cell(DS_CONFIRM_ASK_ART, sc);
		char what[160];

		if (cell != PANEL[k].cell) {
			snprintf(what, sizeof what, "a cell is %d pixels on %s, not %d", cell, PANEL[k].who, PANEL[k].cell);
			fail(what);
		}
		if (ds_pixel_cell_of(DS_PIXEL_WORLD, DS_APP_ASK_ART, sc) != PANEL[k].state) {
			snprintf(what, sizeof what, "a cell of the store's states is %d pixels on %s, not %d",
			         ds_pixel_cell_of(DS_PIXEL_WORLD, DS_APP_ASK_ART, sc), PANEL[k].who, PANEL[k].state);
			fail(what);
		}
		if ((float)(PIXEL_ASKS_CELLS * cell) > (float)(DS_APP_ASK_ROW + DS_LINE_SUPPORT) * sc) {
			snprintf(what, sizeof what, "the art is taller than a row on %s", PANEL[k].who);
			fail(what);
		}
		for (p = 0; p < DS_PIXEL_COUNT; p++) {
			/* its own set's grid, and its own cell in the rows' box */
			const int grid = ds_pixel_grid((ds_pixel)p), cell = ds_pixel_cell_of((ds_pixel)p, DS_CONFIRM_ASK_ART, sc);
			const Uint32 *px;
			int w, h, x0, y0, again;

			ds_pixel_size((ds_pixel)p, &w, &h);
			if (w < 1 || h < 1 || w > grid || h > grid) {
				snprintf(what, sizeof what, "%s is %d x %d cells, past the set's %d", NAME[p], w, h, grid);
				fail(what);
				continue;
			}
			for (again = 0; again < 3; again++) {
				SDL_RenderSetScale(r, 1.0f, 1.0f);
				SDL_SetRenderDrawColor(r, 255, 0, 255, 255);
				SDL_RenderClear(r);
				SDL_RenderSetScale(r, sc, sc);
				/* a left edge and a middle on no whole pixel at the
				 * scales under 1 */
				ds_pixel_draw(r, (ds_pixel)p, 31, 83, DS_CONFIRM_ASK_ART, 255);
				SDL_RenderPresent(r);
				if (again == 0) memcpy(first, s->pixels, sizeof first);
				else if (memcmp(first, s->pixels, sizeof first)) {
					snprintf(what, sizeof what, "%s on %s differs when drawn again%s", NAME[p], PANEL[k].who,
					         again == 2 ? " after its textures were freed" : "");
					fail(what);
				}
				if (again == 1) ds_pixels_free();
			}
			px = s->pixels;
			/* where its first cell is: the top left of what was drawn,
			 * less the empty cells the sprite has before it */
			x0 = y0 = SIDE;
			for (y = 0; y < SIDE; y++)
				for (x = 0; x < SIDE; x++)
					if (px[y * SIDE + x] != ground) {
						if (x < x0) x0 = x;
						if (y < y0) y0 = y;
					}
			{
				int left = w, top = h, i, j;

				for (j = 0; j < h; j++)
					for (i = 0; i < w; i++)
						if (ROWS[p][j][i] != '.') {
							if (i < left) left = i;
							if (j < top) top = j;
						}
				x0 -= left * cell;
				y0 -= top * cell;
			}
			if (x0 < 0 || y0 < 0 || x0 + w * cell > SIDE || y0 + h * cell > SIDE) {
				snprintf(what, sizeof what, "%s on %s is not on the picture", NAME[p], PANEL[k].who);
				fail(what);
				continue;
			}
			for (y = 0; y < SIDE; y++)
				for (x = 0; x < SIDE; x++) {
					const int i = x >= x0 ? (x - x0) / cell : -1, j = y >= y0 ? (y - y0) / cell : -1;
					const char letter = i >= 0 && i < w && j >= 0 && j < h ? ROWS[p][j][i] : '.';
					const Uint32 want = letter == '.' ? ground : color_of(letter);

					if (px[y * SIDE + x] != want) {
						snprintf(what, sizeof what, "%s on %s: the pixel (%d, %d) is %08X, its cell '%c' is %08X",
						         NAME[p], PANEL[k].who, x, y, (unsigned)px[y * SIDE + x], letter, (unsigned)want);
						fail(what);
						x = SIDE;
						y = SIDE;
					}
				}
			cells += w * h;
		}
	}
	/* DS_PIXEL_NONE and a box of nothing draw nothing */
	SDL_RenderSetScale(r, 1.0f, 1.0f);
	SDL_SetRenderDrawColor(r, 255, 0, 255, 255);
	SDL_RenderClear(r);
	ds_pixel_draw(r, DS_PIXEL_NONE, 80, 80, DS_CONFIRM_ASK_ART, 255);
	ds_pixel_draw(r, DS_PIXEL_CARD, 80, 80, 0, 255);
	ds_pixel_draw(r, DS_PIXEL_CARD, 80, 80, DS_CONFIRM_ASK_ART, 0);
	SDL_RenderPresent(r);
	for (x = 0; x < SIDE * SIDE; x++)
		if (((const Uint32 *)s->pixels)[x] != ground) { fail("a picture that is none was drawn"); break; }
	/* Some of a sprite's cells (ds_pixel_part): a sprite drawn a row at a
	 * time is the sprite, to the pixel, and a part that asks for more cells
	 * than there are has those there are, where they belong */
	for (p = 0; p < DS_PIXEL_COUNT; p++)
		for (k = 0; k < sizeof PANEL / sizeof PANEL[0]; k++) {
			int w, h, way;

			ds_pixel_size((ds_pixel)p, &w, &h);
			for (way = 0; way < 3; way++) {
				SDL_RenderSetScale(r, 1.0f, 1.0f);
				SDL_SetRenderDrawColor(r, 255, 0, 255, 255);
				SDL_RenderClear(r);
				SDL_RenderSetScale(r, PANEL[k].sc, PANEL[k].sc);
				if (way == 0) ds_pixel_stand(r, (ds_pixel)p, 37, 41 + h * 3, 3, 255);
				else if (way == 1)
					for (y = 0; y < h; y++)
						ds_pixel_part(r, (ds_pixel)p, (SDL_Rect){ 0, y, w, 1 }, 37, 41 + y * 3, 3, 255);
				else ds_pixel_part(r, (ds_pixel)p, (SDL_Rect){ -2, -3, 40, 40 }, 37 - 2 * 3, 41 - 3 * 3, 3, 255);
				SDL_RenderPresent(r);
				if (way == 0) memcpy(first, s->pixels, sizeof first);
				else if (memcmp(first, s->pixels, sizeof first)) {
					char what[160];

					snprintf(what, sizeof what, "%s on %s, drawn %s, is not the sprite", NAME[p], PANEL[k].who,
					         way == 1 ? "a row at a time" : "with more cells asked for than it has");
					fail(what);
				}
			}
		}
	/* Beside something that is on cells already (Zyper, on the store's
	 * states): its left and its foot on the pixels asked, a cell as many
	 * pixels as asked, at any scale of the renderer */
	for (k = 0; k < sizeof PANEL / sizeof PANEL[0]; k++) {
		const int left = 37, foot = 151, cell = 3;
		const Uint32 *px = s->pixels;
		int w, h, x0 = SIDE, y0 = SIDE, x1 = -1, y1 = -1;

		ds_pixel_size(DS_PIXEL_SHUT, &w, &h);
		SDL_RenderSetScale(r, 1.0f, 1.0f);
		SDL_SetRenderDrawColor(r, 255, 0, 255, 255);
		SDL_RenderClear(r);
		SDL_RenderSetScale(r, PANEL[k].sc, PANEL[k].sc);
		ds_pixel_stand(r, DS_PIXEL_SHUT, left, foot, cell, 255);
		SDL_RenderPresent(r);
		for (y = 0; y < SIDE; y++)
			for (x = 0; x < SIDE; x++)
				if (px[y * SIDE + x] != ground) {
					if (x < x0) x0 = x;
					if (y < y0) y0 = y;
					if (x > x1) x1 = x;
					if (y > y1) y1 = y;
				}
		if (x0 != left || y1 + 1 != foot || x1 + 1 != left + w * cell || y0 != foot - h * cell) {
			char what[200];

			snprintf(what, sizeof what, "a sprite stood at (%d, %d) on %s is drawn from (%d, %d) to (%d, %d)", left, foot,
			         PANEL[k].who, x0, y0, x1 + 1, y1 + 1);
			fail(what);
		}
	}
	ds_pixels_free();
	SDL_DestroyRenderer(r);
	SDL_FreeSurface(s);
	SDL_Quit();
	if (failures) return 1;
	printf("ok pixel art: %d sprites on %d panels, every cell whole pixels of its own color (%d cells read)\n",
	       DS_PIXEL_COUNT, (int)(sizeof PANEL / sizeof PANEL[0]), cells);
	return 0;
}
