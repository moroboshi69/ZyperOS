/* SPDX-License-Identifier: GPL-3.0-only */
/* The small tape's cells: see pixtape_small.h. */
#include "pixtape_small.h"

#include <string.h>

/* What each cell is. The shell: O its outline, S its face, H the light row
 * (top and left), D the dark one (bottom and right), x a screw. The label:
 * P its paper, p the paper's dark last row. The window: w its frame, W its
 * inside, T tape on a reel, h a hub, c a hub's hole. The head end: n its
 * raised part, o a hole in it. A dot is nothing. */
static const char MAP[PTS_H][PTS_W + 1] = {
	"..OOOOOOOOOOOOOOOOOOOOOOOOOOOOOOOOOOOO..",
	".OHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHHO.",
	"OHSxSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSxSDO",
	"OHSSPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPSSDO",
	"OHSSPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPSSDO",
	"OHSSPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPSSDO",
	"OHSSPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPSSDO",
	"OHSSPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPSSDO",
	"OHSSPPPPPPPwwwwwwwwwwwwwwwwwwPPPPPPPSSDO",
	"OHSSPPPPPPPwTTThhTTTWWThhTWWwPPPPPPPSSDO",
	"OHSSPPPPPPPwTThcchTTWWhcchWWwPPPPPPPSSDO",
	"OHSSPPPPPPPwTThcchTTWWhcchWWwPPPPPPPSSDO",
	"OHSSPPPPPPPwTTThhTTTWWThhTWWwPPPPPPPSSDO",
	"OHSSPPPPPPPwwwwwwwwwwwwwwwwwwPPPPPPPSSDO",
	"OHSSPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPPSSDO",
	"OHSSppppppppppppppppppppppppppppppppSSDO",
	"OHSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSDO",
	"OHSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSDO",
	"OHSSSSSSSSnnnnnnnnnnnnnnnnnnnnSSSSSSSSDO",
	"OHSSSSSSSnnnnnnnnnnnnnnnnnnnnnnSSSSSSSDO",
	"OHSSSSSSSnnnnnnnnnnnnnnnnnnnnnnSSSSSSSDO",
	"OHSSSSSSSnnnnonnnnnoonnnnnonnnnSSSSSSSDO",
	"OHSxSSSSSnnnnnnnnnnnnnnnnnnnnnnSSSSSxSDO",
	"OHSSSSSSSnnnnnnnnnnnnnnnnnnnnnnSSSSSSSDO",
	".ODDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDDO.",
	"..OOOOOOOOOOOOOOOOOOOOOOOOOOOOOOOOOOOO..",
};

/* The paper's columns and rows, and the window's rows */
#define PAPER_0     4
#define PAPER_1     35
#define PAPER_FIRST 3
#define PAPER_LAST  15
#define WIN_0       8
#define WIN_1       13

typedef struct { int r, g, b, a; } rgba;

static rgba hex(unsigned rgb, int a) { return (rgba){ (int)(rgb >> 16 & 255), (int)(rgb >> 8 & 255), (int)(rgb & 255), a }; }

/* `a` a part `t` of 100 of the way to `b`; its own alpha */
static rgba mix(rgba a, rgba b, int t)
{
	return (rgba){ a.r + (b.r - a.r) * t / 100, a.g + (b.g - a.g) * t / 100, a.b + (b.b - a.b) * t / 100, a.a };
}

static uint32_t pack(rgba c)
{
	return (uint32_t)c.a << 24 | (uint32_t)c.r << 16 | (uint32_t)c.g << 8 | (uint32_t)c.b;
}

static const rgba WHITE = { 255, 255, 255, 255 }, BLACK = { 0, 0, 0, 255 };
static const rgba HOLE = { 18, 20, 19, 255 };          /* a hole through the shell, as the large tape's */
static const rgba TAPE = { 62, 44, 36, 255 };          /* the tape on a reel */
static const rgba TAN  = { 217, 184, 112, 255 };       /* Worn's yellowed paper, as the large tape's */
static const rgba RULE = { 142, 162, 194, 255 };       /* its card's blue rules */

/* A style's tones, from its materials */
typedef struct { rgba out, shell, light, dark, raised, paper, paper_dark, inside, hub, ink, dim, deco, deco2; } tones;

static void tones_of(mp4t_id style, tones *t)
{
	const pt_mat *m = pt_material(style);
	/* Clear's shell lets the tile through; its edges and its raised part
	 * are a little more there, so the shell still has a form */
	const int a = (int)(m->shell_a * 255 + 0.5f), edge = a < 128 ? 128 : a;

	t->out = hex(m->outline, 255);
	t->shell = hex(m->shell, a);
	t->light = mix(hex(m->shell, edge), WHITE, m->light_shell ? 32 : 16);
	t->dark = mix(hex(m->shell, edge), BLACK, 28);
	t->raised = hex(m->rim, edge);
	t->paper = hex(m->paper, 255);
	if (m->worn) t->paper = mix(t->paper, TAN, 22);
	t->paper_dark = mix(t->paper, BLACK, 13);
	/* Clear has no inside of its own: the reels stand in a shade of the tile */
	t->inside = m->inside ? hex(m->inside, 255) : (rgba){ HOLE.r, HOLE.g, HOLE.b, 120 };
	t->hub = hex(m->hub, 255);
	t->ink = hex(m->ink, 255);
	t->dim = hex(m->dim, 255);
	t->deco = hex(m->deco, 255);
	t->deco2 = hex(m->deco2, 255);
}

static rgba tone(const tones *t, char what)
{
	switch (what) {
	case 'O': case 'w': return t->out;
	case 'S': return t->shell;
	case 'H': return t->light;
	case 'D': return t->dark;
	case 'n': case 'x': return t->raised;
	case 'P': return t->paper;
	case 'p': return t->paper_dark;
	case 'W': return t->inside;
	case 'T': return TAPE;
	case 'h': return t->hub;
	case 'c': case 'o': return HOLE;
	default:  return (rgba){ 0, 0, 0, 0 };
	}
}

/* A print on the label: row `r` from column c0 to c1, on the paper's cells
 * alone (the window and what is in it stay) */
static void print(uint32_t *out, int r, int c0, int c1, rgba c)
{
	int x;

	for (x = c0; x <= c1; x++)
		if (MAP[r][x] == 'P' || MAP[r][x] == 'p') out[r * PTS_W + x] = pack(c);
}

void pts_cells(mp4t_id style, unsigned band_rgb, uint32_t *out)
{
	tones t;
	int r, c;

	if (style < 0 || style >= MP4T_COUNT) style = MP4T_DEFAULT;
	tones_of(style, &t);
	for (r = 0; r < PTS_H; r++)
		for (c = 0; c < PTS_W; c++) out[r * PTS_W + c] = pack(tone(&t, MAP[r][c]));

	/* What each style prints on its label: the large tape's print (src/pixtape.c),
	 * said again in this grid's few rows, on the paper's cells alone */
	switch (style) {
	case MP4T_PINSTRIPE:
		/* Its red stripes at the window's height, a cell apart */
		for (r = WIN_0 + 1; r <= WIN_1; r += 2) print(out, r, PAPER_0, PAPER_1, t.deco);
		break;
	case MP4T_RED:
		for (r = WIN_0 + 1; r <= WIN_1; r += 2) print(out, r, PAPER_0, PAPER_1, t.deco);
		break;
	case MP4T_BAND: {
		/* The cover's color in a band through the window, its top row
		 * lighter; with no cover at hand, the label's own quiet tone */
		const rgba band = band_rgb ? hex(band_rgb & 0xffffff, 255) : t.dim;

		for (r = WIN_0 - 1; r <= WIN_1 + 1; r++) print(out, r, PAPER_0, PAPER_1, r == WIN_0 - 1 ? mix(band, WHITE, 22) : band);
		break;
	}
	case MP4T_FERRIC:
		/* A green line along the label's top, and the brown band through
		 * the window, its last row darker */
		print(out, PAPER_FIRST, PAPER_0, PAPER_1, t.deco2);
		for (r = WIN_0 - 1; r <= WIN_1 + 1; r++) print(out, r, PAPER_0, PAPER_1, r == WIN_1 + 1 ? mix(t.deco, BLACK, 30) : t.deco);
		break;
	case MP4T_METAL:
		/* A gold ring one cell inside the dark label */
		print(out, PAPER_FIRST + 1, PAPER_0 + 1, PAPER_1 - 1, t.ink);
		print(out, PAPER_LAST - 1, PAPER_0 + 1, PAPER_1 - 1, t.ink);
		for (r = PAPER_FIRST + 1; r <= PAPER_LAST - 1; r++) {
			print(out, r, PAPER_0 + 1, PAPER_0 + 1, t.ink);
			print(out, r, PAPER_1 - 1, PAPER_1 - 1, t.ink);
		}
		break;
	case MP4T_WORN:
		/* A ruled card: a red band through the window, faded, and two
		 * blue rules every other cell */
		for (r = WIN_0 + 2; r <= WIN_0 + 3; r++) print(out, r, PAPER_0, PAPER_1, mix(t.deco, t.paper, 10));
		for (c = PAPER_0; c <= PAPER_1; c += 2) {
			print(out, PAPER_FIRST + 2, c, c, RULE);
			print(out, PAPER_LAST - 1, c, c, RULE);
		}
		break;
	case MP4T_CLEAR:
		/* Its label is a card over the top of the shell alone: under the
		 * card the shell is clear to the reels */
		for (r = WIN_0 - 1; r <= PAPER_LAST; r++) print(out, r, PAPER_0, PAPER_1, t.shell);
		print(out, PAPER_FIRST + 2, PAPER_0 + 2, PAPER_1 - 2, t.ink);
		break;
	default:
		break;
	}
	/* The hubs at their first step: the lit cell of each hole (pts_hub) */
	out[(PTS_HUB_Y + 1) * PTS_W + PTS_HUB_X0 + 1] = pack(t.hub);
	out[(PTS_HUB_Y + 1) * PTS_W + PTS_HUB_X1 + 1] = pack(t.hub);
	if (style == MP4T_WORN) {
		/* Its wear, the same on every tile: scuffs on the paper's corners
		 * and edge, rubbed places on the shell */
		static const unsigned char PAPER[][2] = { { 3, 33 }, { 4, 34 }, { 9, 5 }, { 14, 30 }, { 14, 31 }, { 7, 6 } };
		static const unsigned char SHELL[][2] = { { 17, 6 }, { 19, 33 }, { 20, 34 }, { 22, 7 } };
		unsigned k;

		for (k = 0; k < sizeof PAPER / sizeof PAPER[0]; k++) out[PAPER[k][0] * PTS_W + PAPER[k][1]] = pack(t.paper_dark);
		for (k = 0; k < sizeof SHELL / sizeof SHELL[0]; k++)
			out[SHELL[k][0] * PTS_W + SHELL[k][1]] = pack(mix(t.shell, WHITE, 20));
	}
}

void pts_hub(mp4t_id style, int step, int full, uint32_t *out)
{
	/* The hole's four cells in the order a hub turns: one of them is lit */
	static const unsigned char ROUND[PTS_STEPS][2] = { { 1, 1 }, { 1, 2 }, { 2, 2 }, { 2, 1 } };
	tones t;
	int r, c;

	if (style < 0 || style >= MP4T_COUNT) style = MP4T_DEFAULT;
	tones_of(style, &t);
	for (r = 0; r < PTS_HUB; r++)
		for (c = 0; c < PTS_HUB; c++) {
			const char what = MAP[PTS_HUB_Y + r][(full ? PTS_HUB_X0 : PTS_HUB_X1) + c];

			out[r * PTS_HUB + c] = pack(tone(&t, what));
		}
	step = ((step % PTS_STEPS) + PTS_STEPS) % PTS_STEPS;
	out[ROUND[step][0] * PTS_HUB + ROUND[step][1]] = pack(t.hub);
}
