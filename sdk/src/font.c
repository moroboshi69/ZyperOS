/* SPDX-License-Identifier: MIT */
/* A typeface of the app's own: a face at a size, measured with and drawn
 * in, fast enough to set a whole page of a book each time it is turned.
 *
 * text.c draws a line once into a texture of its own, which is right for
 * the few lines of a menu and wrong for a page: two thousand letters would
 * be a hundred textures made again at every turn. Here each glyph is drawn
 * once, the first time it is seen, into one texture a face (its atlas), and
 * a line is put from there: four corners a letter, a whole line or page in
 * one call to SDL's renderer, which is one draw on a handheld's GPU. The
 * glyphs a line draws for the first time go to the GPU together, as one
 * piece of the atlas, just before the line is put: a page of sixty new
 * letters is one upload, not sixty, each of which a handheld's GPU takes
 * milliseconds over.
 *
 * A letter's first draw is still work: its outline made into pixels, some
 * third of a millisecond on a handheld, and a page that shows a face for
 * the first time has sixty of them in its one frame. An app that makes
 * its pages ready ahead has the time for them before: zy_font_prepare
 * draws a run's missing letters into the atlas and gives them to the GPU,
 * PREPARE_MOST of them a call, so the call is short enough for a round of
 * the app's loop that shows nothing, and says whether more are left. The
 * page then draws with nothing made in its frame.
 *
 * That work stays on the app's thread. The upload must: it is SDL's. The
 * making of the pixels could go to a thread of the library's, as a
 * picture's decoding does, but a face is not for two threads at once: the
 * thread would need each face opened a second time (its file read and its
 * tables built again, ten milliseconds a face on a handheld, and its
 * memory twice), and the atlas and its table a lock that every measure
 * and every draw would take. A call an app makes in its idle rounds takes
 * the same work out of the frame with none of that.
 *
 * The atlas starts small and grows downward as glyphs come, to
 * ATLAS_MOST a side. A face that fills even that (a long book in Chinese at
 * a large size) starts it again: the glyphs on the page are drawn once
 * more, and the rest when they are next seen.
 *
 * A letter stands on whole pixels, and a line's width is the sum of its
 * letters' advances and of the kerning SDL2_ttf gives between two of them:
 * what is measured is what is drawn, to the pixel.
 *
 * Measuring is not drawing. A book is measured a file at a time, every
 * word of it, long before most of its letters are on a page: a glyph is
 * drawn into the atlas the first time it is drawn, and until then only its
 * advance is asked of the face. And the letters a text is mostly made of
 * are looked up, not looked for: the advance of each ASCII character of the
 * face, and the kerning of each two of them, are kept in a table by the
 * characters themselves, so a word of plain letters is measured by a few
 * reads of memory, as cheaply as an app could keep its own widths.
 *
 * A character the face lacks is looked for in the system's faces (the env
 * ZY_FONTS, text.c): Lexend, then the cut of the player's language, then
 * Japanese's, Chinese's and Korean's, each opened at the same size the first
 * time it is needed and drawn on the same baseline. */
#include "internal.h"

#include <SDL.h>
#include <SDL_ttf.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The face itself and the system's five after it */
#define FACES      (1 + ZY_FACE_SETS)
#define NO_FACE    255
/* The largest em, in pixels: a letter is to fit its atlas many times */
#define PX_MOST    400
#define ATLAS_MOST 2048
/* Glyphs to one call of the renderer, and the pairs whose kerning is kept */
#define BATCH      256
#define KERNS      1024
/* The new glyphs one zy_font_prepare makes: two or three milliseconds of
 * a handheld's time, and one piece of the atlas for its GPU */
#define PREPARE_MOST 8

struct glyph {
	Uint32 ch;             /* the character and 1; 0 for a place not taken */
	Uint16 x, y, w, h;     /* its ink in the atlas; w is 0 for none (a space) */
	Sint16 dx, dy;         /* its ink's corner from the pen on the baseline */
	Sint16 advance;
	Uint8  face;           /* the face that has it, or NO_FACE */
	Uint8  inked;          /* its ink is in the atlas, or it has none: measured
	                        * only, it is drawn there the first time it is drawn */
};

/* What is kept of the face's own ASCII characters, by the characters: each
 * one's advance, and the kerning of each two */
#define QUICK       128
#define QUICK_NONE  (-32768)   /* not asked yet, or not the first face's */
#define KERN_NONE   (-128)     /* not asked yet */
#define KERN_FAR    (-127)     /* more than a table's byte holds: asked each time */
struct quick {
	Sint16 advance[QUICK];
	Sint8  kern[QUICK * QUICK];
};

struct kern {
	Uint32 a, b;           /* the pair, each and 1; 0 for none kept here */
	Sint16 by;
	Uint8  face;
};

struct zy_font {
	zy_app         *app;
	struct zy_font *next;
	int             px;
	unsigned        style;
	bool            system;          /* the system's face, not a file */
	TTF_Font       *face[FACES];
	bool            tried[FACES];
	int             set[FACES];      /* which of the system's each is */
	int             faces;
	int             ascent, descent, skip;
	struct glyph   *map;             /* by character, an open table */
	int             map_room, map_n;
	struct kern     kern[KERNS];
	struct quick   *quick;           /* NULL where there was no memory for it */
	unsigned long   drawn, asked;    /* glyphs drawn into the atlas, and kernings asked of a face */
	unsigned long   uploads;         /* pieces of the atlas given to the GPU */
	unsigned long   restarts;        /* how often the atlas was full and started again */
	SDL_Rect        dirty;           /* what of the atlas the GPU has not yet: w is 0 for nothing */
	SDL_Texture    *tex;
	Uint32         *ink;             /* the atlas as pixels: white, as solid as the letter */
	int             aw, ah, most;
	int             pen_x, pen_y, row_h;
	bool            said_full;
	SDL_Vertex      v[BATCH * 4];
	int             idx[BATCH * 6];
	int             queued;          /* glyphs waiting in v */
};

/* ---- UTF-8 ---- */

/* The character at *s, which ends at `end`, and *s past it; a byte that
 * starts none, or one cut short by the end, is read as U+FFFD, one byte
 * long */
static Uint32 next(const char **s, const char *end)
{
	const unsigned char *p = (const unsigned char *)*s;
	Uint32 c = p[0];
	int more, i;

	if (c < 0x80) more = 0;
	else if ((c & 0xE0) == 0xC0) { c &= 0x1F; more = 1; }
	else if ((c & 0xF0) == 0xE0) { c &= 0x0F; more = 2; }
	else if ((c & 0xF8) == 0xF0) { c &= 0x07; more = 3; }
	else { *s += 1; return 0xFFFD; }
	if (more >= end - *s) { *s += 1; return 0xFFFD; }
	for (i = 1; i <= more; i++) {
		if ((p[i] & 0xC0) != 0x80) { *s += 1; return 0xFFFD; }
		c = c << 6 | (p[i] & 0x3F);
	}
	*s += more + 1;
	return c;
}

static const char *end_of(const char *utf8, size_t n)
{
	return utf8 + (n == ZY_TO_END ? strlen(utf8) : n);
}

/* ---- The atlas ---- */

/* What was drawn into the atlas since the last time, to the GPU in one piece */
static void atlas_give(zy_font *f)
{
	Uint64 t0;

	if (f->dirty.w <= 0) return;
	t0 = SDL_GetPerformanceCounter();
	SDL_UpdateTexture(f->tex, &f->dirty, f->ink + (size_t)f->dirty.y * (size_t)f->aw + (size_t)f->dirty.x, f->aw * 4);
	f->dirty.w = 0;
	f->uploads++;
	f->app->cost.uploads++;
	f->app->cost.uploading += SDL_GetPerformanceCounter() - t0;
}

/* The glyphs waiting, to the renderer in one call */
static void flush(zy_font *f)
{
	SDL_BlendMode was;

	if (!f->queued) return;
	atlas_give(f);
	SDL_GetRenderDrawBlendMode(f->app->renderer, &was);
	SDL_SetRenderDrawBlendMode(f->app->renderer, SDL_BLENDMODE_BLEND);
	SDL_RenderGeometry(f->app->renderer, f->tex, f->v, f->queued * 4, f->idx, f->queued * 6);
	SDL_SetRenderDrawBlendMode(f->app->renderer, was);
	f->queued = 0;
}

static bool atlas_make(zy_font *f, int w, int h)
{
	Uint32 *ink = calloc((size_t)w * (size_t)h, sizeof *ink);
	SDL_Texture *tex = ink ? SDL_CreateTexture(f->app->renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h) : NULL;
	int y;

	if (!tex) {
		free(ink);
		return false;
	}
	/* What was drawn so far is where it was: the atlas only grows down */
	for (y = 0; f->ink && y < f->ah && y < h; y++)
		memcpy(ink + (size_t)y * (size_t)w, f->ink + (size_t)y * (size_t)f->aw, (size_t)(f->aw < w ? f->aw : w) * 4);
	if (SDL_UpdateTexture(tex, NULL, ink, w * 4) != 0) {
		SDL_DestroyTexture(tex);
		free(ink);
		return false;
	}
	SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
	/* What waits was laid out for the texture that goes */
	flush(f);
	if (f->tex) SDL_DestroyTexture(f->tex);
	free(f->ink);
	f->tex = tex;
	f->ink = ink;
	f->aw = w;
	f->ah = h;
	/* The new texture has all of it */
	f->dirty.w = 0;
	f->uploads++;
	f->app->cost.uploads++;
	return true;
}

/* Every glyph forgotten and the atlas empty again */
static void atlas_again(zy_font *f)
{
	flush(f);
	memset(f->map, 0, (size_t)f->map_room * sizeof *f->map);
	f->map_n = 0;
	memset(f->ink, 0, (size_t)f->aw * (size_t)f->ah * 4);
	SDL_UpdateTexture(f->tex, NULL, f->ink, f->aw * 4);
	f->dirty.w = 0;
	f->uploads++;
	f->restarts++;
	f->app->cost.uploads++;
	f->pen_x = f->pen_y = 1;
	f->row_h = 0;
	if (!f->said_full)
		fprintf(stderr, "libzyper: a typeface of %d pixels filled its %d x %d atlas and starts it again: "
		                "its glyphs are drawn anew as they are seen\n", f->px, f->aw, f->ah);
	f->said_full = true;
}

/* Room for `w` x `h` pixels of ink, a pixel clear of every other; false
 * where the atlas cannot hold a glyph that large at all */
static bool atlas_place(zy_font *f, int w, int h, int *x, int *y)
{
	if (w + 2 > f->aw || h + 2 > f->most) return false;
	if (f->pen_x + w + 1 > f->aw) {
		f->pen_x = 1;
		f->pen_y += f->row_h + 1;
		f->row_h = 0;
	}
	while (f->pen_y + h + 1 > f->ah) {
		if (f->ah * 2 <= f->most && atlas_make(f, f->aw, f->ah * 2)) continue;
		if (f->pen_y == 1 && f->pen_x == 1) return false;
		atlas_again(f);
	}
	*x = f->pen_x;
	*y = f->pen_y;
	f->pen_x += w + 1;
	if (h > f->row_h) f->row_h = h;
	return true;
}

/* ---- The faces ---- */

/* The face at place `i`, opened the first time it is asked for; NULL where
 * its file is not there */
static TTF_Font *face_at(zy_font *f, int i)
{
	const char *dir, *file;
	char path[700];

	if (f->face[i] || f->tried[i]) return f->face[i];
	f->tried[i] = true;
	dir = zy__faces_dir(f->app);
	file = zy__face_file(f->set[i], (f->style & ZY_FONT_BOLD) != 0);
	if (!dir || !file) return NULL;
	snprintf(path, sizeof path, "%s/%s", dir, file);
	f->face[i] = TTF_OpenFont(path, f->px);
	/* No bold of it in the folder: its Regular */
	if (!f->face[i] && (f->style & ZY_FONT_BOLD)) {
		snprintf(path, sizeof path, "%s/%s", dir, zy__face_file(f->set[i], false));
		f->face[i] = TTF_OpenFont(path, f->px);
	}
	if (f->face[i] && (f->style & ZY_FONT_ITALIC)) TTF_SetFontStyle(f->face[i], TTF_STYLE_ITALIC);
	return f->face[i];
}

/* The first face that has `ch`, or NO_FACE */
static int face_with(zy_font *f, Uint32 ch)
{
	int i;

	for (i = 0; i < f->faces; i++) {
		TTF_Font *face;

		if (f->set[i] == ZY_FACE_RU && !zy__cyrillic(ch)) continue;
		face = face_at(f, i);
		if (face && TTF_GlyphIsProvided32(face, ch)) return i;
	}
	return NO_FACE;
}

/* ---- Glyphs ---- */

static unsigned hash(Uint32 ch)
{
	return ch * 2654435761u;
}

static struct glyph *slot(struct glyph *map, int room, Uint32 ch)
{
	unsigned i = hash(ch) & (unsigned)(room - 1);

	while (map[i].ch && map[i].ch != ch + 1) i = (i + 1) & (unsigned)(room - 1);
	return &map[i];
}

static bool map_grow(zy_font *f)
{
	const int room = f->map_room ? f->map_room * 2 : 256;
	struct glyph *map = calloc((size_t)room, sizeof *map);
	int i;

	if (!map) return false;
	for (i = 0; i < f->map_room; i++)
		if (f->map[i].ch) *slot(map, room, f->map[i].ch - 1) = f->map[i];
	free(f->map);
	f->map = map;
	f->map_room = room;
	return true;
}

/* `ch` drawn by its face into the atlas, and what `g` needs to put it */
static void glyph_draw(zy_font *f, struct glyph *g, Uint32 ch)
{
	static const SDL_Color white = { 255, 255, 255, 255 };
	TTF_Font *face = f->face[g->face];
	int minx, maxx, miny, maxy, advance, x, y, x0, y0, x1, y1, ax, ay, origin, base, lift;
	SDL_Surface *s, *raw;
	SDL_Rect to;

	if (TTF_GlyphMetrics32(face, ch, &minx, &maxx, &miny, &maxy, &advance) != 0) return;
	g->advance = (Sint16)advance;
	if (maxx <= minx || maxy <= miny) return;
	if (!(raw = TTF_RenderGlyph32_Blended(face, ch, white))) return;
	s = raw->format->format == SDL_PIXELFORMAT_ARGB8888 ? raw : SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0);
	if (s != raw) SDL_FreeSurface(raw);
	if (!s) return;
	/* Its ink alone: the rows and columns that have any */
	x0 = s->w;
	y0 = s->h;
	x1 = y1 = -1;
	for (y = 0; y < s->h; y++) {
		const Uint32 *row = (const Uint32 *)(const void *)((const Uint8 *)s->pixels + (size_t)y * (size_t)s->pitch);

		for (x = 0; x < s->w; x++) {
			if (!(row[x] >> 24)) continue;
			if (x < x0) x0 = x;
			if (x > x1) x1 = x;
			if (y < y0) y0 = y;
			y1 = y;
		}
	}
	/* SDL2_ttf draws a glyph as a line of one: the pen is at the left edge,
	 * or as far in as the glyph reaches left of it; the baseline is the
	 * face's ascent down, and lower by the rows a glyph stands over that */
	origin = minx < 0 ? -minx : 0;
	lift = s->h - TTF_FontHeight(face);
	if (lift > maxy - TTF_FontAscent(face)) lift = maxy - TTF_FontAscent(face);
	if (lift < 0) lift = 0;
	base = TTF_FontAscent(face) + lift;
	if (x1 >= x0 && atlas_place(f, x1 - x0 + 1, y1 - y0 + 1, &ax, &ay)) {
		g->w = (Uint16)(x1 - x0 + 1);
		g->h = (Uint16)(y1 - y0 + 1);
		g->x = (Uint16)ax;
		g->y = (Uint16)ay;
		g->dx = (Sint16)(x0 - origin);
		g->dy = (Sint16)(y0 - base);
		for (y = 0; y < g->h; y++)
			memcpy(f->ink + (size_t)(ay + y) * (size_t)f->aw + (size_t)ax,
			       (const Uint8 *)s->pixels + (size_t)(y0 + y) * (size_t)s->pitch + (size_t)x0 * 4, (size_t)g->w * 4);
		/* For the GPU with the line's other new glyphs, when the line is put */
		to.x = ax;
		to.y = ay;
		to.w = g->w;
		to.h = g->h;
		if (f->dirty.w > 0) SDL_UnionRect(&f->dirty, &to, &f->dirty);
		else f->dirty = to;
	}
	SDL_FreeSurface(s);
}

/* What is known of `ch`: measured the first time it is asked for, and with
 * `ink` drawn into the atlas the first time that is wanted; a copy, since
 * the table moves as it grows */
static struct glyph glyph_of(zy_font *f, Uint32 ch, bool ink)
{
	const struct glyph none = { 0, 0, 0, 0, 0, 0, 0, 0, NO_FACE, 1 };
	struct glyph *g, fresh = none;
	int minx, maxx, miny, maxy, advance;

	/* Not a character to draw: a line's end, a tab, the soft hyphen */
	if (ch < ' ' || ch == 0x7F || ch == 0xAD) return none;
	g = f->map_room ? slot(f->map, f->map_room, ch) : NULL;
	if (g && g->ch && (g->inked || !ink)) return *g;
	if (g && g->ch) {
		fresh = *g;
	} else {
		if (f->map_n * 4 >= f->map_room * 3 && !map_grow(f)) return none;
		fresh.ch = ch + 1;
		fresh.face = (Uint8)face_with(f, ch);
		/* A space the faces lack is still a space: no-break space is the
		 * plain one's width */
		if (fresh.face == NO_FACE && ch == 0xA0) {
			fresh = glyph_of(f, ' ', ink);
			fresh.ch = ch + 1;
		} else if (fresh.face != NO_FACE &&
		           TTF_GlyphMetrics32(f->face[fresh.face], ch, &minx, &maxx, &miny, &maxy, &advance) == 0) {
			fresh.advance = (Sint16)advance;
			/* Ink to draw, when it is drawn */
			fresh.inked = !(maxx > minx && maxy > miny);
		}
	}
	if (ink && !fresh.inked) {
		const Uint64 t0 = SDL_GetPerformanceCounter();

		glyph_draw(f, &fresh, ch);
		fresh.inked = 1;
		f->drawn++;
		f->app->cost.glyphs++;
		f->app->cost.drawing += SDL_GetPerformanceCounter() - t0;
	}
	/* Looked for again: drawing it may have started the atlas, and with
	 * it the table, again */
	g = slot(f->map, f->map_room, ch);
	if (!g->ch) f->map_n++;
	*g = fresh;
	return fresh;
}

/* The kerning between `a` and `b` of one face, in pixels */
static int kern_of(zy_font *f, int face, Uint32 a, Uint32 b)
{
	struct kern *k = &f->kern[(a * 31u + b * 2654435761u + (unsigned)face) % KERNS];

	if (k->a != a + 1 || k->b != b + 1 || k->face != face) {
		k->a = a + 1;
		k->b = b + 1;
		k->face = (Uint8)face;
		k->by = (Sint16)TTF_GetFontKerningSizeGlyphs32(f->face[face], a, b);
		f->asked++;
	}
	return k->by;
}

/* ---- Opening ---- */

zy_font *zy_font_open(zy_app *app, const char *file, float size, unsigned style)
{
	const char *lang;
	char path[1024];
	zy_font *f;
	int first = -1, i, px, n = 0;
	static const int REST[] = { ZY_FACE_JA, ZY_FACE_ZH, ZY_FACE_KO };

	if (!zy__can_draw(app, "zy_font_open")) return NULL;
	if (!(size > 0)) {
		zy__fail("zy_font_open: a size of %g units", (double)size);
		return NULL;
	}
	if (!zy__ttf(app)) {
		zy__fail("zy_font_open: no typeface: %s", TTF_GetError());
		return NULL;
	}
	if (!(f = calloc(1, sizeof *f))) {
		zy__fail("zy_font_open: no memory");
		return NULL;
	}
	px = (int)(zy__pxf(app, size) + 0.5f);
	f->app = app;
	f->px = px < 1 ? 1 : px > PX_MOST ? PX_MOST : px;
	f->style = style & (ZY_FONT_BOLD | ZY_FONT_ITALIC);
	f->system = file == NULL;

	/* The faces in the order a character is looked for in them */
	lang = app->look.lang;
	if (strncmp(lang, "zh", 2) == 0) first = ZY_FACE_ZH;
	else if (strncmp(lang, "ja", 2) == 0) first = ZY_FACE_JA;
	else if (strncmp(lang, "ko", 2) == 0) first = ZY_FACE_KO;
	f->set[n++] = ZY_FACE_LEXEND;
	if (!f->system) f->set[n++] = ZY_FACE_LEXEND;
	f->set[n++] = ZY_FACE_RU;
	if (first >= 0) f->set[n++] = first;
	for (i = 0; i < (int)(sizeof REST / sizeof REST[0]); i++)
		if (REST[i] != first) f->set[n++] = REST[i];
	f->faces = n;

	if (f->system) {
		if (!zy__faces_dir(app)) {
			zy__fail("zy_font_open: the system's typeface is not there (the env ZY_FONTS names its folder)");
			free(f);
			return NULL;
		}
		face_at(f, 0);
	} else if (zy__app_file(app, file, path, sizeof path, "zy_font_open")) {
		f->tried[0] = true;
		f->face[0] = TTF_OpenFont(path, f->px);
		if (!f->face[0]) zy__refuse("zy_font_open: %s is not a font that can be opened: %s", path, TTF_GetError());
		/* A file is one cut: the style is made from its outlines */
		else TTF_SetFontStyle(f->face[0], (f->style & ZY_FONT_BOLD ? TTF_STYLE_BOLD : 0) |
		                                  (f->style & ZY_FONT_ITALIC ? TTF_STYLE_ITALIC : 0));
	}
	if (!f->face[0]) {
		if (f->system) zy__fail("zy_font_open: the system's typeface could not be opened: %s", TTF_GetError());
		free(f);
		return NULL;
	}
	f->ascent = TTF_FontAscent(f->face[0]);
	f->descent = -TTF_FontDescent(f->face[0]);
	f->skip = TTF_FontLineSkip(f->face[0]);

	/* As wide as some tens of its letters, and as high as a few rows of
	 * them to begin with */
	f->most = ATLAS_MOST;
	{
		SDL_RendererInfo info;

		if (SDL_GetRendererInfo(app->renderer, &info) == 0 && info.max_texture_width > 0 &&
		    info.max_texture_height > 0) {
			if (f->most > info.max_texture_width) f->most = info.max_texture_width;
			if (f->most > info.max_texture_height) f->most = info.max_texture_height;
		}
	}
	f->pen_x = f->pen_y = 1;
	i = f->px <= 24 ? 512 : f->px <= 64 ? 1024 : 2048;
	if (i > f->most) i = f->most;
	for (n = 256; n < 2 * f->px + 2 && n < f->most; n *= 2) {}
	if (!map_grow(f) || !atlas_make(f, i, n)) {
		zy__fail("zy_font_open: no texture for its glyphs: %s", SDL_GetError());
		free(f->map);
		TTF_CloseFont(f->face[0]);
		free(f);
		return NULL;
	}
	for (i = 0; i < BATCH; i++) {
		/* Each glyph's four corners as two triangles, the same for all */
		f->idx[i * 6 + 0] = i * 4;
		f->idx[i * 6 + 1] = i * 4 + 1;
		f->idx[i * 6 + 2] = i * 4 + 2;
		f->idx[i * 6 + 3] = i * 4;
		f->idx[i * 6 + 4] = i * 4 + 2;
		f->idx[i * 6 + 5] = i * 4 + 3;
	}
	/* The table of its ASCII characters, empty: filled as they are asked for */
	if ((f->quick = malloc(sizeof *f->quick))) {
		for (i = 0; i < QUICK; i++) f->quick->advance[i] = QUICK_NONE;
		memset(f->quick->kern, KERN_NONE, sizeof f->quick->kern);
	}
	f->next = app->fonts;
	app->fonts = f;
	return f;
}

void zy_font_close(zy_font *font)
{
	zy_font **at;
	int i;

	if (!font) return;
	for (at = &font->app->fonts; *at; at = &(*at)->next) {
		if (*at != font) continue;
		*at = font->next;
		break;
	}
	for (i = 0; i < FACES; i++)
		if (font->face[i]) TTF_CloseFont(font->face[i]);
	if (font->tex) SDL_DestroyTexture(font->tex);
	free(font->ink);
	free(font->map);
	free(font->quick);
	free(font);
}

void zy__fonts_close(zy_app *app)
{
	while (app->fonts) zy_font_close(app->fonts);
}

bool zy_font_metrics(zy_font *font, zy_metrics *metrics)
{
	const zy_metrics none = { 0, 0, 0 };
	float k;
	int gap;

	if (metrics) *metrics = none;
	if (!font || !metrics) return false;
	k = font->app->screen.scale;
	gap = font->skip - font->ascent - font->descent;
	metrics->ascent = (float)font->ascent / k;
	metrics->descent = (float)font->descent / k;
	metrics->line_gap = (float)(gap > 0 ? gap : 0) / k;
	return true;
}

/* ---- Measuring and drawing ---- */

/* What one more character adds to a line: its glyph, and the pen moved by
 * the kerning before it. `was` and `was_face` are the character before,
 * NO_FACE for none. */
struct step {
	Uint32 was;
	int    was_face;
	int    pen;
};

static struct glyph step(zy_font *f, struct step *st, Uint32 ch, bool ink)
{
	const struct glyph g = glyph_of(f, ch, ink);

	if (g.face == NO_FACE) {
		st->was_face = NO_FACE;
		return g;
	}
	if (st->was_face == g.face) st->pen += kern_of(f, g.face, st->was, ch);
	st->was = ch;
	st->was_face = g.face;
	return g;
}

/* The pen's way over one more character, the kerning before it already in
 * st->pen, with nothing drawn: by the table where the character and the
 * one before it are the face's own ASCII, and as step() does it where not */
static int advance(zy_font *f, struct step *st, Uint32 ch)
{
	struct quick *q = f->quick;
	struct glyph g;

	if (q && ch < QUICK && q->advance[ch] != QUICK_NONE) {
		if (st->was_face == 0 && st->was < QUICK) {
			Sint8 *k = &q->kern[st->was * QUICK + ch];

			if (*k == KERN_NONE) {
				const int by = TTF_GetFontKerningSizeGlyphs32(f->face[0], st->was, ch);

				f->asked++;
				*k = by > 126 || by < -126 ? KERN_FAR : (Sint8)by;
			}
			st->pen += *k == KERN_FAR ? kern_of(f, 0, st->was, ch) : *k;
		} else if (st->was_face == 0) {
			st->pen += kern_of(f, 0, st->was, ch);
		}
		st->was = ch;
		st->was_face = 0;
		return q->advance[ch];
	}
	g = step(f, st, ch, false);
	if (q && ch < QUICK && g.face == 0) q->advance[ch] = g.advance;
	return g.advance;
}

bool zy_font_measure(zy_font *font, const char *utf8, size_t n_bytes, float *w)
{
	struct step st = { 0, NO_FACE, 0 };
	const char *end;

	if (w) *w = 0;
	if (!font || !utf8) return false;
	end = end_of(utf8, n_bytes);
	while (utf8 < end) {
		/* A plain letter is a byte: read as one, with no decoding */
		const Uint32 ch = (unsigned char)*utf8 < 0x80 ? (Uint32)(unsigned char)*utf8++ : next(&utf8, end);

		st.pen += advance(font, &st, ch);
	}
	if (w) *w = (float)st.pen / font->app->screen.scale;
	return true;
}

size_t zy_font_advances(zy_font *font, const char *utf8, size_t n_bytes, float *at, size_t most)
{
	struct step st = { 0, NO_FACE, 0 };
	const char *s = utf8, *end;
	float scale;
	size_t i;

	if (!font || !utf8) return 0;
	end = end_of(utf8, n_bytes);
	scale = font->app->screen.scale;
	while (s < end) {
		const char *was = s;
		const Uint32 ch = (unsigned char)*s < 0x80 ? (Uint32)(unsigned char)*s++ : next(&s, end);
		const float before = (float)st.pen / scale;

		/* Each byte of a character is where the character starts */
		for (i = (size_t)(was - utf8); at && i < (size_t)(s - utf8) && i < most; i++) at[i] = before;
		st.pen += advance(font, &st, ch);
	}
	if (at && (size_t)(end - utf8) < most) at[end - utf8] = (float)st.pen / scale;
	return (size_t)(end - utf8) + 1;
}

bool zy_font_prepare(zy_font *font, const char *utf8, size_t n_bytes)
{
	const char *s = utf8, *end;
	unsigned long restarts;
	int made = 0;

	if (!font || !utf8) return false;
	end = end_of(utf8, n_bytes);
	restarts = font->restarts;
	while (s < end) {
		const Uint32 ch = (unsigned char)*s < 0x80 ? (Uint32)(unsigned char)*s++ : next(&s, end);
		/* Measured, where it was not: that draws nothing */
		const struct glyph g = glyph_of(font, ch, false);

		if (g.inked) continue;
		/* One more than a call makes: the rest is the next call's */
		if (made == PREPARE_MOST) {
			atlas_give(font);
			return true;
		}
		glyph_of(font, ch, true);
		made++;
		/* A face with more letters than its atlas holds started it again:
		 * no call can have them all ready, and this one stops asking */
		if (font->restarts != restarts) break;
	}
	atlas_give(font);
	return false;
}

void zy__font_counts(zy_font *font, unsigned long *drawn, unsigned long *asked, unsigned long *uploads)
{
	*drawn = font->drawn;
	*asked = font->asked;
	if (uploads) *uploads = font->uploads;
}

size_t zy_font_break(zy_font *font, const char *utf8, size_t n_bytes, float width, size_t *fit, float *w)
{
	struct step st = { 0, NO_FACE, 0 };
	const char *s = utf8, *end, *fit_at = NULL, *chars_end;
	int most, fit_w = 0, ink_w = 0;
	bool spaces = false;

	if (fit) *fit = 0;
	if (w) *w = 0;
	if (!font || !utf8) return 0;
	end = end_of(utf8, n_bytes);
	if (s == end) return 0;
	most = (int)(width * font->app->screen.scale + 0.01f);
	chars_end = s;
	while (s < end) {
		const char *at = s, *then;
		const Uint32 ch = next(&s, end);
		struct glyph g;

		if (ch == '\n') {
			/* The line ends here whatever fits: without the spaces
			 * before it, and the "\n" taken with it */
			fit_at = chars_end;
			fit_w = ink_w;
			break;
		}
		if (ch == ' ') {
			/* A line may end before a space: at the first of a row of
			 * them, which hang past the edge without breaking it */
			if (!spaces) {
				fit_at = at;
				fit_w = st.pen;
			}
			spaces = true;
			st.pen += step(font, &st, ch, false).advance;
			continue;
		}
		g = step(font, &st, ch, false);
		if (st.pen + g.advance > most && at > utf8) {
			/* It does not fit: back to the last place a line may end,
			 * or, in a word wider than the line, before this letter */
			if (!fit_at) {
				fit_at = at;
				fit_w = ink_w;
			}
			s = fit_at;
			break;
		}
		st.pen += g.advance;
		spaces = false;
		chars_end = s;
		ink_w = st.pen;
		then = s;
		if (s < end && zy__may_break(ch, next(&then, end))) {
			fit_at = s;
			fit_w = st.pen;
		}
	}
	if (s >= end && (!fit_at || s != fit_at)) {
		/* The text's end: all of it but the spaces at its end */
		fit_at = chars_end;
		fit_w = ink_w;
	} else {
		/* The break itself is no line's: its spaces, or its "\n" */
		s = fit_at;
		while (s < end && *s == ' ') s++;
		if (s < end && *s == '\n') s++;
	}
	if (fit) *fit = (size_t)(fit_at - utf8);
	if (w) *w = (float)fit_w / font->app->screen.scale;
	return (size_t)(s - utf8);
}

/* The glyphs of a line from `utf8` to `end`, the pen starting at (x0, y0)
 * pixels and `off` pixels into the line. With `room` over 0 only what is in
 * the place from x0, `room` wide, is drawn, fading at an end the line goes
 * on past. Returns the pen's way. */
static int run(zy_font *font, float x0, float y0, zy_color color, const char *utf8, const char *end, float off,
               float room, int wide)
{
	struct step st = { 0, NO_FACE, 0 };
	zy_app *app = font->app;
	const struct zy_pose *p = &app->pose;
	const float a = (float)color.a * p->alpha;
	const bool cut_left = room > 0 && off > 0.5f, cut_right = room > 0 && off + room < (float)wide - 0.5f;
	SDL_Color tint;

	tint.r = color.r;
	tint.g = color.g;
	tint.b = color.b;
	tint.a = (Uint8)(a <= 0 ? 0 : a >= 255 ? 255 : a + 0.5f);
	while (utf8 < end) {
		const struct glyph g = step(font, &st, next(&utf8, end), true);
		const float px = x0 - off + (float)(st.pen + g.dx);

		if (g.w && tint.a && (room <= 0 || (px + (float)g.w > x0 && px < x0 + room))) {
			SDL_Vertex *v = &font->v[font->queued * 4];
			const float gx = px * p->k + p->ox, gy = (y0 + (float)g.dy) * p->k + p->oy;
			const float gw = (float)g.w * p->k, gh = (float)g.h * p->k;
			const float u0 = (float)g.x / (float)font->aw, v0 = (float)g.y / (float)font->ah;
			const float u1 = (float)(g.x + g.w) / (float)font->aw, v1 = (float)(g.y + g.h) / (float)font->ah;
			int i;

			v[0].position.x = gx;      v[0].position.y = gy;      v[0].tex_coord.x = u0; v[0].tex_coord.y = v0;
			v[1].position.x = gx + gw; v[1].position.y = gy;      v[1].tex_coord.x = u1; v[1].tex_coord.y = v0;
			v[2].position.x = gx + gw; v[2].position.y = gy + gh; v[2].tex_coord.x = u1; v[2].tex_coord.y = v1;
			v[3].position.x = gx;      v[3].position.y = gy + gh; v[3].tex_coord.x = u0; v[3].tex_coord.y = v1;
			for (i = 0; i < 4; i++) {
				v[i].color = tint;
				if (cut_left || cut_right) {
					const float edge = i == 1 || i == 2 ? px + (float)g.w : px;

					v[i].color.a = (Uint8)((float)tint.a * zy__slide_fade(app, edge, x0, x0 + room, cut_left, cut_right));
				}
			}
			if (++font->queued == BATCH) flush(font);
		}
		st.pen += g.advance;
	}
	flush(font);
	return st.pen;
}

/* A place in units as the whole pixel a line's pen starts on */
static float whole(zy_app *app, float units)
{
	const float v = zy__pxf(app, units);

	return (float)(int)(v < 0 ? v - 0.5f : v + 0.5f);
}

float zy_font_draw(zy_font *font, float x, float y, zy_color color, const char *utf8, size_t n_bytes)
{
	if (!font || !utf8) return 0;
	/* The pen starts on a whole pixel, and every letter is a whole number
	 * of pixels from it */
	return (float)run(font, whole(font->app, x), whole(font->app, y), color, utf8, end_of(utf8, n_bytes), 0, 0, 0) /
	       font->app->screen.scale;
}

float zy_font_fit(zy_font *font, float x, float y, float w, zy_color color, const char *utf8, size_t n_bytes, int mode)
{
	static const char DOTS[] = "\xE2\x80\xA6";
	struct step st = { 0, NO_FACE, 0 };
	const char *end, *s, *keep, *dots = DOTS;
	float x0, y0, room, wide;
	const bool clipped = font && SDL_RenderIsClipEnabled(font->app->renderer) == SDL_TRUE;
	SDL_Rect clip, place;
	int dots_w, drawn;
	zy_app *app;

	if (!font || !utf8 || !(w > 0)) return 0;
	app = font->app;
	end = end_of(utf8, n_bytes);
	x0 = whole(app, x);
	y0 = whole(app, y);
	room = whole(app, x + w) - x0;
	zy_font_measure(font, utf8, (size_t)(end - utf8), &wide);
	wide *= app->screen.scale;
	if (wide <= room + 0.5f) return (float)run(font, x0, y0, color, utf8, end, 0, 0, 0) / app->screen.scale;
	if (mode == ZY_FIT_SLIDE) {
		/* Nothing of it outside its place, whatever the pose */
		SDL_RenderGetClipRect(app->renderer, &clip);
		place.x = (int)(x0 * app->pose.k + app->pose.ox);
		place.w = (int)(room * app->pose.k);
		place.y = 0;
		place.h = app->screen.h;
		SDL_RenderSetClipRect(app->renderer, &place);
		/* It moves: zy_sliding says so until a frame is shown without it */
		app->slide_drawn = true;
		run(font, x0, y0, color, utf8, end, (float)(int)zy__slide_at(app, wide - room, zy__slide_ms(app, utf8, (size_t)(end - utf8), x0, y0)),
		    room, (int)wide);
		SDL_RenderSetClipRect(app->renderer, clipped ? &clip : NULL);
		return w;
	}
	/* One sign where a face has it, three dots where none does */
	if (glyph_of(font, 0x2026, false).face == NO_FACE) dots = "...";
	zy_font_measure(font, dots, strlen(dots), &wide);
	dots_w = (int)(wide * app->screen.scale + 0.5f);
	/* As many whole characters as leave room for the sign */
	for (s = keep = utf8; s < end;) {
		const char *was = s;
		const struct glyph g = step(font, &st, next(&s, end), false);

		if ((float)(st.pen + g.advance + dots_w) > room) {
			s = was;
			break;
		}
		st.pen += g.advance;
		keep = s;
	}
	while (keep > utf8 && keep[-1] == ' ') keep--;
	drawn = run(font, x0, y0, color, utf8, keep, 0, 0, 0);
	drawn += run(font, x0 + (float)drawn, y0, color, dots, dots + strlen(dots), 0, 0, 0);
	return (float)drawn / app->screen.scale;
}
