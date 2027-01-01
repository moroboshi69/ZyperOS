/* SPDX-License-Identifier: MIT */
/* Text: the system's typeface through SDL2_ttf, which every ZyperOS image
 * carries beside SDL2.
 *
 * The faces are the system's own files, in one folder:
 *
 *   menu.ttf, title.ttf            Lexend, Regular and SemiBold
 *   zh-menu.otf, zh-title.otf      Noto Sans SC, for Chinese
 *   ja-menu.otf, ja-title.otf      Noto Sans JP, for Japanese
 *   ko-menu.ttf, ko-title.ttf      Noto Sans KR, for Korean
 *   ru-menu.ttf, ru-title.ttf      Inter, for Cyrillic
 *
 * The env ZY_FONTS names the folder. Not set: the image's copy of what it
 * puts on the card, /usr/share/zyperos/card/ZyperOS, which an app's box
 * has read only; and on a computer fonts/ beside the program (sdk/Makefile
 * copies the repository's design/fonts there).
 *
 * A line is drawn once, in white, into a texture, and tinted each time it
 * is put: the same words cost one copy a frame whatever their color. The
 * last LINES lines are kept, the one put longest ago going first.
 *
 * A line whose characters Lexend has is Lexend's. One with others is drawn
 * in the first face that has them all: Cyrillic's for a line with a
 * Cyrillic letter, the player's language's, then Japanese's, Chinese's and
 * Korean's. Where no face has them all it is the
 * face that has the most, and what that face lacks is left out of the line:
 * a gap reads better than a row of boxes. The first time that happens it is
 * said on stderr, with the folder, since it means the folder lacks a face.
 *
 * The system's Chinese, Japanese and Korean files hold the characters its
 * own words and a game's name use, not every one a language has. An app
 * that shows words from elsewhere (a book's title, a song's) puts whole
 * faces of its own behind them (zy_text_behind): a line no system face has
 * whole is looked for in those, in the order they were given. */
#include "internal.h"

#include <zyper/tokens.h>

#include <SDL.h>
#include <SDL_ttf.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FONTS_IMAGE "/usr/share/zyperos/card/ZyperOS"

#define FACES 24
/* The app's own files behind the system's, at most */
#define BEHIND 4
#define LINES 96
/* A line longer than this many bytes is drawn as far as that */
#define LINE_BYTES 512

/* The files, Regular then SemiBold (the CJK faces' second is their Bold) */
enum { SET_LEXEND = ZY_FACE_LEXEND, SET_ZH = ZY_FACE_ZH, SET_JA = ZY_FACE_JA, SET_KO = ZY_FACE_KO,
       SET_RU = ZY_FACE_RU,
       SETS = ZY_FACE_SETS };
static const char *const FILES[SETS][2] = {
	{ "menu.ttf", "title.ttf" },
	{ "zh-menu.otf", "zh-title.otf" },
	{ "ja-menu.otf", "ja-title.otf" },
	{ "ko-menu.ttf", "ko-title.ttf" },
	{ "ru-menu.ttf", "ru-title.ttf" },
};

struct face {
	TTF_Font *font;         /* NULL: this file could not be opened at this size */
	int       set, px;        /* SETS and up: the app's file set - SETS */
	bool      semibold;
	int       cap;          /* a capital's height */
	unsigned  used;
	bool      taken;
};

struct line {
	struct zy_line pub;
	SDL_Texture *tex;
	char        *utf8;
	int          px;
	bool         semibold, marks;
	unsigned     used;
};

/* Where a line too long for its place was last cut for its "...", so a
 * list's rows are not measured again every frame */
#define CUTS 32
struct cut {
	unsigned key;           /* the line, its size and its room; 0 for none */
	int      bytes;         /* the bytes of it that stay */
};

struct zy_text {
	bool        ok;         /* SDL2_ttf runs and Lexend is in the folder */
	bool        ttf;        /* SDL2_ttf runs */
	char        dir[512];
	struct face face[FACES];
	struct line line[LINES];
	unsigned    clock;
	bool        said_missing;
	char        behind[BEHIND][1024];
	int         behinds;
	struct cut  cut[CUTS];
	unsigned    cut_next;
};

/* ---- UTF-8 ---- */

/* The character at *s, and *s past it; a byte that starts none is read as
 * U+FFFD, one byte long, so a broken string still ends */
static unsigned next(const char **s)
{
	const unsigned char *p = (const unsigned char *)*s;
	unsigned c = p[0];
	int more = 0, i;

	if (c < 0x80) more = 0;
	else if ((c & 0xE0) == 0xC0) { c &= 0x1F; more = 1; }
	else if ((c & 0xF0) == 0xE0) { c &= 0x0F; more = 2; }
	else if ((c & 0xF8) == 0xF0) { c &= 0x07; more = 3; }
	else { *s += 1; return 0xFFFD; }
	for (i = 1; i <= more; i++) {
		if ((p[i] & 0xC0) != 0x80) { *s += 1; return 0xFFFD; }
		c = c << 6 | (p[i] & 0x3F);
	}
	*s += more + 1;
	return c;
}

/* Chinese and Japanese writing, and their punctuation: written with no
 * spaces, so a line may break at any of them */
static bool ideographic(unsigned c)
{
	return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF00 && c <= 0xFFEF) ||
	       (c >= 0x20000 && c <= 0x2FFFF);
}

/* A mark that stays on the line of what it follows: one that closes, a
 * small kana, or Japanese's long mark */
static bool closes(unsigned c)
{
	static const unsigned MARK[] = {
		0x3001, 0x3002, 0xFF0C, 0xFF0E, 0xFF01, 0xFF1F, 0xFF1A, 0xFF1B, /* 、 。 ， ． ！ ？ ： ； */
		0xFF09, 0x300D, 0x300F, 0x300B, 0x3009, 0x3011, 0x201D, 0x2019, /* ） 」 』 》 〉 】 ” ’ */
		0x2026, 0x30FC, 0x00B7, 0x30FB,                                 /* … ー · ・ */
		0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087, 0x308E,
		0x30A1, 0x30A3, 0x30A5, 0x30A7, 0x30A9, 0x30C3, 0x30E3, 0x30E5, 0x30E7, 0x30EE, 0x30F5, 0x30F6
	};
	size_t i;

	for (i = 0; i < sizeof MARK / sizeof MARK[0]; i++)
		if (c == MARK[i]) return true;
	return false;
}

/* A mark that goes to the next line with what it opens: （ 「 『 《 〈 【 “ ‘ */
static bool opens(unsigned c)
{
	return c == 0xFF08 || c == 0x300C || c == 0x300E || c == 0x300A || c == 0x3008 || c == 0x3010 || c == 0x201C || c == 0x2018;
}

bool zy__may_break(unsigned before, unsigned after)
{
	return (ideographic(before) || ideographic(after)) && !closes(after) && !opens(before);
}

/* ---- The faces ---- */

static bool has_lexend(const char *dir)
{
	char path[600];
	FILE *f;

	snprintf(path, sizeof path, "%s/%s", dir, FILES[SET_LEXEND][0]);
	if (!(f = fopen(path, "rb"))) return false;
	fclose(f);
	return true;
}

/* The folder looked for and SDL2_ttf started, once an app */
static struct zy_text *text_made(zy_app *app)
{
	const char *env = getenv("ZY_FONTS");
	struct zy_text *t = app->text;

	if (t) return t;
	t = app->text = calloc(1, sizeof *t);
	if (!t) return NULL;
	if (env && *env) {
		snprintf(t->dir, sizeof t->dir, "%s", env);
	} else if (has_lexend(FONTS_IMAGE)) {
		snprintf(t->dir, sizeof t->dir, "%s", FONTS_IMAGE);
	} else {
		char *base = SDL_GetBasePath();

		snprintf(t->dir, sizeof t->dir, "%sfonts", base ? base : "./");
		SDL_free(base);
	}
	/* Counted by SDL2_ttf, so an app that draws with it too keeps its own */
	t->ttf = TTF_Init() == 0;
	t->ok = t->ttf && has_lexend(t->dir);
	return t;
}

static struct zy_text *text_of(zy_app *app)
{
	static bool said;
	struct zy_text *t = text_made(app);

	if (!t || t->ok) return t;
	/* Once: an app draws its text every frame */
	if (!said && !t->ttf) zy__fail("no typeface: %s", TTF_GetError());
	else if (!said) zy__fail("no typeface: %s/%s is not there (the env ZY_FONTS names the folder)", t->dir, FILES[SET_LEXEND][0]);
	said = true;
	return NULL;
}

bool zy__ttf(zy_app *app)
{
	const struct zy_text *t = text_made(app);

	return t && t->ttf;
}

const char *zy__faces_dir(zy_app *app)
{
	const struct zy_text *t = text_made(app);

	return t && t->ok ? t->dir : NULL;
}

const char *zy__face_file(int set, bool bold)
{
	return set >= 0 && set < SETS ? FILES[set][bold ? 1 : 0] : NULL;
}

static void line_drop(struct line *l)
{
	if (l->tex) SDL_DestroyTexture(l->tex);
	free(l->utf8);
	memset(l, 0, sizeof *l);
}

/* The face of `set` at `px`, opened the first time it is asked for and kept;
 * NULL where its file is not in the folder */
static struct face *face_of(struct zy_text *t, int set, int px, bool semibold)
{
	struct face *f, *old = &t->face[0];
	char path[600];
	int i, minx, maxx, miny, maxy, adv;

	if (px < 1) px = 1;
	for (i = 0; i < FACES; i++) {
		f = &t->face[i];
		if (f->taken && f->set == set && f->px == px && f->semibold == semibold) {
			f->used = ++t->clock;
			return f->font ? f : NULL;
		}
		if (!f->taken || (old->taken && f->used < old->used)) old = f;
	}
	/* A new one, in the place of the one used longest ago. No line drawn
	 * keeps a face: each has its own texture. */
	f = old;
	if (f->font) TTF_CloseFont(f->font);
	memset(f, 0, sizeof *f);
	f->taken = true;
	f->set = set;
	f->px = px;
	f->semibold = semibold;
	f->used = ++t->clock;
	if (set >= SETS) {
		/* One file is one cut: a title in it is made thicker from its outlines */
		f->font = TTF_OpenFont(t->behind[set - SETS], px);
		if (f->font && semibold) TTF_SetFontStyle(f->font, TTF_STYLE_BOLD);
	} else {
		snprintf(path, sizeof path, "%s/%s", t->dir, FILES[set][semibold ? 1 : 0]);
		f->font = TTF_OpenFont(path, px);
	}
	/* The SemiBold beside it is missing: the title in Regular */
	if (!f->font && semibold && set < SETS) {
		snprintf(path, sizeof path, "%s/%s", t->dir, FILES[set][0]);
		f->font = TTF_OpenFont(path, px);
	}
	if (!f->font) return NULL;
	f->cap = TTF_GlyphMetrics32(f->font, 'H', &minx, &maxx, &miny, &maxy, &adv) == 0 ? maxy : TTF_FontAscent(f->font);
	return f;
}

/* How many of `utf8`'s characters the face lacks, and how far the tallest
 * stands over the face's ascent */
static int lacks(struct face *f, const char *utf8, int *over)
{
	const int ascent = TTF_FontAscent(f->font);
	int n = 0, minx, maxx, miny, maxy, adv;

	*over = 0;
	while (*utf8) {
		const unsigned c = next(&utf8);

		if (c <= ' ' || c == 0xA0) continue;
		if (!TTF_GlyphIsProvided32(f->font, c)) {
			n++;
			continue;
		}
		if (c >= 0x80 && TTF_GlyphMetrics32(f->font, c, &minx, &maxx, &miny, &maxy, &adv) == 0 &&
		    maxy - ascent > *over)
			*over = maxy - ascent;
	}
	return n;
}

static bool ascii(const char *s)
{
	for (; *s; s++)
		if ((unsigned char)*s >= 0x80) return false;
	return true;
}

static bool has_cyrillic(const char *s)
{
	while (*s)
		if (zy__cyrillic(next(&s))) return true;
	return false;
}

/* The face a line is drawn in (the top of this file says the order), how
 * many characters it lacks into *missing, and how far the line stands over
 * the face's ascent into *over */
static struct face *face_for(zy_app *app, struct zy_text *t, int px, bool semibold, bool marks,
                             const char *utf8, int *missing, int *over)
{
	static const int REST[] = { SET_JA, SET_ZH, SET_KO };
	struct face *lexend = face_of(t, SET_LEXEND, px, semibold), *best = lexend, *f;
	const char *lang = app->look.lang;
	int order[SETS + BEHIND], n = 0, first = -1, i, least, m, o;

	*missing = *over = 0;
	if (!lexend || ascii(utf8)) return lexend;
	least = lacks(lexend, utf8, over);
	if (!least || marks) {
		*missing = least;
		return lexend;
	}
	if (strncmp(lang, "zh", 2) == 0) first = SET_ZH;
	else if (strncmp(lang, "ja", 2) == 0) first = SET_JA;
	else if (strncmp(lang, "ko", 2) == 0) first = SET_KO;
	if (has_cyrillic(utf8)) order[n++] = SET_RU;
	if (first >= 0) order[n++] = first;
	for (i = 0; i < (int)(sizeof REST / sizeof REST[0]); i++)
		if (REST[i] != first) order[n++] = REST[i];
	for (i = 0; i < t->behinds; i++) order[n++] = SETS + i;
	for (i = 0; i < n && least; i++) {
		if (!(f = face_of(t, order[i], px, semibold))) continue;
		m = lacks(f, utf8, &o);
		if (m < least) {
			least = m;
			best = f;
			*over = o;
		}
	}
	*missing = least;
	return best;
}

/* `utf8` without the characters `f` lacks, `room` bytes of it at most */
static void without(struct face *f, const char *utf8, char *out, size_t room)
{
	size_t n = 0;

	while (*utf8) {
		const char *was = utf8;
		const unsigned c = next(&utf8);
		const size_t len = (size_t)(utf8 - was);

		if (c > ' ' && c != 0xA0 && !TTF_GlyphIsProvided32(f->font, c)) continue;
		if (n + len >= room) break;
		memcpy(out + n, was, len);
		n += len;
	}
	out[n] = '\0';
}

/* The line as the face can draw it: `utf8` itself, or in `buf` with what
 * the face lacks left out and its end at a whole character */
static const char *drawable(struct zy_text *t, struct face *f, const char *utf8, int missing, char *buf, size_t room)
{
	if (!missing && strlen(utf8) < room) return utf8;
	if (missing && !t->said_missing) {
		t->said_missing = true;
		fprintf(stderr, "libzyper: no face in %s has every character of \"%s\": what the best of them lacks "
		                "is left out (the Chinese, Japanese, Korean and Cyrillic faces are %s, %s, %s and %s)\n",
		        t->dir, utf8, FILES[SET_ZH][0], FILES[SET_JA][0], FILES[SET_KO][0], FILES[SET_RU][0]);
	}
	without(f, utf8, buf, room);
	return buf;
}

int zy__role_px(zy_app *app, zy_text_role role, bool *semibold)
{
	static const struct { int size, weight; } ROLE[ZY_TEXT_ROLES] = {
		[ZY_TEXT_TITLE] = { ZY_TYPE_TITLE, ZY_TYPE_TITLE_WEIGHT },
		[ZY_TEXT_LABEL] = { ZY_TYPE_LABEL, ZY_TYPE_LABEL_WEIGHT },
		[ZY_TEXT_MENU] = { ZY_TYPE_MENU, ZY_TYPE_MENU_WEIGHT },
		[ZY_TEXT_META] = { ZY_TYPE_META, ZY_TYPE_META_WEIGHT },
		[ZY_TEXT_SUPPORT] = { ZY_TYPE_SUPPORT, ZY_TYPE_SUPPORT_WEIGHT },
		[ZY_TEXT_CHROME] = { ZY_TYPE_CHROME, ZY_TYPE_CHROME_WEIGHT },
		[ZY_TEXT_GAME_TITLE] = { ZY_TYPE_GAME_TITLE, ZY_TYPE_GAME_TITLE_WEIGHT },
	};
	int px;

	if (role < 0 || role >= ZY_TEXT_ROLES) role = ZY_TEXT_MENU;
	if (semibold) *semibold = ROLE[role].weight >= 600;
	px = (int)(zy__pxf(app, (float)ROLE[role].size) + 0.5f);
	return px < 1 ? 1 : px;
}

static int role_units(zy_text_role role)
{
	static const int SIZE[ZY_TEXT_ROLES] = { ZY_TYPE_TITLE, ZY_TYPE_LABEL, ZY_TYPE_MENU, ZY_TYPE_META,
	                                         ZY_TYPE_SUPPORT, ZY_TYPE_CHROME, ZY_TYPE_GAME_TITLE };

	return SIZE[role < 0 || role >= ZY_TEXT_ROLES ? ZY_TEXT_MENU : role];
}

static int role_line(zy_text_role role)
{
	static const int LINE[ZY_TEXT_ROLES] = { ZY_LINE_TITLE, ZY_LINE_LABEL, ZY_LINE_MENU, ZY_LINE_META,
	                                         ZY_LINE_SUPPORT, ZY_LINE_CHROME, ZY_LINE_GAME_TITLE };

	return LINE[role < 0 || role >= ZY_TEXT_ROLES ? ZY_TEXT_MENU : role];
}

/* ---- Lines ---- */

int zy__line_width(zy_app *app, int px, bool semibold, bool marks, const char *utf8, int *cap)
{
	struct zy_text *t = text_of(app);
	char buf[LINE_BYTES];
	struct face *f;
	int missing, over, w = 0, h = 0;

	if (cap) *cap = 0;
	if (!t || !utf8) return -1;
	f = face_for(app, t, px, semibold, marks, utf8, &missing, &over);
	if (!f) return -1;
	if (cap) *cap = f->cap;
	utf8 = drawable(t, f, utf8, missing, buf, sizeof buf);
	if (!*utf8 || TTF_SizeUTF8(f->font, utf8, &w, &h) != 0) return 0;
	return w;
}

int zy__prefix_width(zy_app *app, int px, bool semibold, const char *utf8, size_t n)
{
	struct zy_text *t = text_of(app);
	char part[LINE_BYTES], buf[LINE_BYTES];
	struct face *f;
	int missing, over, w = 0, h = 0;

	if (!t || !utf8) return -1;
	/* The face is the whole line's, and so is what it leaves out */
	f = face_for(app, t, px, semibold, false, utf8, &missing, &over);
	if (!f) return -1;
	if (n >= sizeof part) n = sizeof part - 1;
	memcpy(part, utf8, n);
	part[n] = '\0';
	if (missing) without(f, part, buf, sizeof buf);
	if (!*(missing ? buf : part) || TTF_SizeUTF8(f->font, missing ? buf : part, &w, &h) != 0) return 0;
	return w;
}

int zy__line_lacks(zy_app *app, int px, bool semibold, const char *utf8, bool *lacks, int most)
{
	struct zy_text *t = text_of(app);
	struct face *f;
	int missing, over, n = 0;

	if (!t || !utf8) return 0;
	f = face_for(app, t, px, semibold, false, utf8, &missing, &over);
	if (!f) return 0;
	while (*utf8 && n < most) {
		const unsigned c = next(&utf8);

		/* As the line is drawn: what its face has no picture of is left out */
		lacks[n++] = c > ' ' && c != 0xA0 && !TTF_GlyphIsProvided32(f->font, c);
	}
	return n;
}

const struct zy_line *zy__line(zy_app *app, int px, bool semibold, bool marks, const char *utf8)
{
	static const SDL_Color white = { 255, 255, 255, 255 };
	struct zy_text *t = text_of(app);
	struct line *l, *old;
	char buf[LINE_BYTES];
	const char *draw;
	struct face *f;
	SDL_Surface *s;
	int i, missing, over;

	if (!t || !app->renderer || !utf8 || !*utf8) return NULL;
	old = &t->line[0];
	for (i = 0; i < LINES; i++) {
		l = &t->line[i];
		if (l->utf8 && l->px == px && l->semibold == semibold && l->marks == marks && strcmp(l->utf8, utf8) == 0) {
			l->used = ++t->clock;
			return l->tex ? &l->pub : NULL;
		}
		if (!l->utf8 || (old->utf8 && l->used < old->used)) old = l;
	}
	f = face_for(app, t, px, semibold, marks, utf8, &missing, &over);
	if (!f) return NULL;
	l = old;
	line_drop(l);
	if (!(l->utf8 = strdup(utf8))) return NULL;
	l->px = px;
	l->semibold = semibold;
	l->marks = marks;
	l->used = ++t->clock;
	draw = drawable(t, f, utf8, missing, buf, sizeof buf);
	/* A line of nothing the face can draw is kept as that, so it is not
	 * tried again every frame */
	{
		const Uint64 t0 = SDL_GetPerformanceCounter();
		Uint64 t1;

		if (!*draw || !(s = TTF_RenderUTF8_Blended(f->font, draw, white))) return NULL;
		t1 = SDL_GetPerformanceCounter();
		l->tex = SDL_CreateTextureFromSurface(app->renderer, s);
		/* For ZY_DEBUG's line of what a frame cost */
		app->cost.lines++;
		app->cost.uploads++;
		app->cost.drawing += t1 - t0;
		app->cost.uploading += SDL_GetPerformanceCounter() - t1;
	}
	if (l->tex) {
		/* SDL_ttf draws a line with a letter over the face's ascent (a
		 * Vietnamese capital with two marks) lower in its picture, by the
		 * rows it stands over: the baseline is that much further down */
		int lift = s->h - TTF_FontHeight(f->font);

		if (lift > over) lift = over;
		if (lift < 0) lift = 0;
		SDL_SetTextureBlendMode(l->tex, SDL_BLENDMODE_BLEND);
		l->pub.w = s->w;
		l->pub.h = s->h;
		l->pub.base = TTF_FontAscent(f->font) + lift;
		l->pub.cap = f->cap;
	}
	SDL_FreeSurface(s);
	return l->tex ? &l->pub : NULL;
}

void zy__line_put(zy_app *app, const struct zy_line *line, float x, float y, zy_color c)
{
	/* `pub` is a line's first part, so the line is where its `pub` is */
	const struct line *l = (const struct line *)(const void *)line;
	const struct zy_pose *p = &app->pose;
	const float a = (float)c.a * p->alpha;
	SDL_FRect to;

	if (!line || !l->tex || a <= 0) return;
	to.x = x * p->k + p->ox;
	to.y = y * p->k + p->oy;
	to.w = (float)line->w * p->k;
	to.h = (float)line->h * p->k;
	if (p->k == 1.0f) {
		/* At rest every letter is on whole pixels */
		to.x = (float)(int)(to.x < 0 ? to.x - 0.5f : to.x + 0.5f);
		to.y = (float)(int)(to.y < 0 ? to.y - 0.5f : to.y + 0.5f);
	}
	SDL_SetTextureColorMod(l->tex, c.r, c.g, c.b);
	SDL_SetTextureAlphaMod(l->tex, (Uint8)(a >= 255 ? 255 : a + 0.5f));
	SDL_RenderCopyF(app->renderer, l->tex, NULL, &to);
}

bool zy_text_behind(zy_app *app, const char *file)
{
	struct zy_text *t;
	char path[1024];
	TTF_Font *font;
	int i;

	if (!zy__can_draw(app, "zy_text_behind") || !(t = text_of(app))) return false;
	if (!zy__app_file(app, file, path, sizeof path, "zy_text_behind")) return false;
	for (i = 0; i < t->behinds; i++)
		if (strcmp(t->behind[i], path) == 0) return true;
	if (t->behinds == BEHIND) {
		zy__fail("zy_text_behind: %d faces are behind the system's already, and that is the most", BEHIND);
		return false;
	}
	/* Opened once here, so that a file that is no font is said now and not as a gap in a line later */
	if (!(font = TTF_OpenFont(path, 16))) {
		zy__refuse("zy_text_behind: %s is not a font that can be opened: %s", path, TTF_GetError());
		return false;
	}
	TTF_CloseFont(font);
	snprintf(t->behind[t->behinds++], sizeof t->behind[0], "%s", path);
	/* A line drawn before this with a gap in it is drawn again */
	for (i = 0; i < LINES; i++) line_drop(&t->line[i]);
	t->cut_next = 0;
	memset(t->cut, 0, sizeof t->cut);
	return true;
}

void zy__text_close(zy_app *app)
{
	struct zy_text *t = app->text;
	int i;

	if (!t) return;
	for (i = 0; i < LINES; i++) line_drop(&t->line[i]);
	for (i = 0; i < FACES; i++)
		if (t->face[i].font) TTF_CloseFont(t->face[i].font);
	if (t->ttf) TTF_Quit();
	free(t);
	app->text = NULL;
}

/* ---- Wrapping ---- */

/* How wide `n` bytes at `s` are in `f` */
static int span_width(struct face *f, const char *s, int n)
{
	char buf[LINE_BYTES];
	int w = 0, h = 0;

	if (n <= 0) return 0;
	if (n >= (int)sizeof buf) n = (int)sizeof buf - 1;
	memcpy(buf, s, (size_t)n);
	buf[n] = '\0';
	return TTF_SizeUTF8(f->font, buf, &w, &h) == 0 ? w : 0;
}

int zy__wrap(zy_app *app, int px, bool semibold, const char *utf8, int maxw, const char **at, int *len, int most)
{
	struct zy_text *t = text_of(app);
	const char *start;
	struct face *f;
	int missing, over, lines = 0;

	if (!t || !utf8) return 0;
	f = face_for(app, t, px, semibold, false, utf8, &missing, &over);
	if (!f) return 0;
	start = utf8;
	while (*start) {
		/* One line from `start`: to the last place it may break that
		 * still fits. A place is before a space or the line's end, and
		 * between two characters that may part (zy__may_break). */
		const char *fit = NULL, *p = start, *end;
		bool wide = false;

		for (;;) {
			const char *was = p;
			const unsigned c = *p ? next(&p) : 0;
			const bool ends = c == 0 || c == '\n';
			const char *here, *then = p;

			/* What follows is asked: the text's end and a space are
			 * places of their own, the next time round */
			if (!ends && c != ' ' && !(*p && zy__may_break(c, next(&then)))) continue;
			here = ends || c == ' ' ? was : p;
			if (here > start && span_width(f, start, (int)(here - start)) > maxw) {
				wide = !fit;
				break;
			}
			if (here > start || ends) fit = here;
			if (ends) break;
		}
		end = fit;
		if (wide) {
			/* One word wider than the box: as many of its characters
			 * as fit, and one at the least */
			const char *q = start;

			next(&q);
			for (;;) {
				const char *more = q;

				if (!*more) break;
				next(&more);
				if (span_width(f, start, (int)(more - start)) > maxw) break;
				q = more;
			}
			end = q;
		}
		if (lines < most) {
			int n = (int)(end - start);

			while (n > 0 && start[n - 1] == ' ') n--;
			at[lines] = start;
			len[lines] = n;
		}
		lines++;
		/* The break itself is no line's: the new line, or the spaces */
		if (*end == '\n') end++;
		else while (*end == ' ') end++;
		start = end;
	}
	return lines;
}

/* ---- What an app calls ---- */

bool zy_text_size(zy_app *app, zy_text_role role, const char *utf8, int *w, int *h)
{
	bool semibold;
	int px, wpx;

	if (w) *w = 0;
	if (h) *h = 0;
	if (!app) return false;
	px = zy__role_px(app, role, &semibold);
	wpx = zy__line_width(app, px, semibold, false, utf8 ? utf8 : "", NULL);
	if (wpx < 0) return false;
	/* As many units as hold its pixels */
	if (w) *w = (int)((float)wpx / app->screen.scale + 0.999f);
	if (h) *h = role_units(role);
	return true;
}

void zy__line_put_mid(zy_app *app, const struct zy_line *line, float x, float mid, zy_color c)
{
	if (line) zy__line_put(app, line, x, mid + (float)(line->cap / 2) - (float)line->base, c);
}

/* A line of a role with the top of its line at `top` pixels: its capitals'
 * middle two fifths of the size under it */
static void put_role(zy_app *app, const struct zy_line *line, int px, float x, float top, zy_color color)
{
	zy__line_put_mid(app, line, x, top + (float)(px * 2 / 5), color);
}

int zy_text(zy_app *app, zy_text_role role, int x, int y, zy_color color, const char *utf8)
{
	const struct zy_line *line;
	bool semibold;
	int px;

	if (!zy__can_draw(app, "zy_text") || !utf8 || !*utf8) return 0;
	px = zy__role_px(app, role, &semibold);
	if (!(line = zy__line(app, px, semibold, false, utf8))) return 0;
	put_role(app, line, px, (float)zy_px(app, x), (float)zy_px(app, y), color);
	return (int)((float)line->w / app->screen.scale + 0.999f);
}

static int cut_for(zy_app *app, struct zy_text *t, int px, bool semibold, const char *utf8, int room, const char **dots);

/* `utf8` wrapped to `w` units and drawn or measured, `most` lines of it at
 * the most (0: all of it): the height it took. Where the text has more
 * lines than that, the last one drawn is cut with the sign. */
static int boxed(zy_app *app, zy_text_role role, int x, int y, int w, int most, unsigned flags, zy_color color,
                 const char *utf8, const char *doing)
{
	enum { MOST = 64 };
	const char *at[MOST];
	int len[MOST], n, i, px, step, size, shown;
	struct zy_text *t;
	bool semibold;

	if (!app || !utf8 || w <= 0) return 0;
	if (!(flags & ZY_TEXT_MEASURE) && !zy__can_draw(app, doing)) return 0;
	px = zy__role_px(app, role, &semibold);
	n = zy__wrap(app, px, semibold, utf8, zy_px(app, w), at, len, MOST);
	step = role_line(role);
	size = role_units(role);
	shown = most > 0 && n > most ? most : n;
	if (flags & ZY_TEXT_MEASURE) return shown * step;
	for (i = 0; i < shown && i < MOST; i++) {
		const struct zy_line *line;
		char buf[LINE_BYTES];
		float lx = (float)zy_px(app, x);

		if (i == shown - 1 && shown < n && (t = text_of(app))) {
			/* The last line there is room for, and more text after it:
			 * what is left of its paragraph, cut at a whole character
			 * with the sign, as a row too long for its place is */
			char rest[LINE_BYTES - 8];
			const char *dots;
			size_t r = strcspn(at[i], "\n");

			if (r >= sizeof rest) r = sizeof rest - 1;
			while (r > 0 && ((unsigned char)at[i][r] & 0xC0) == 0x80) r--;
			memcpy(rest, at[i], r);
			rest[r] = '\0';
			snprintf(buf, sizeof buf, "%.*s", cut_for(app, t, px, semibold, rest, zy_px(app, w), &dots), rest);
			snprintf(buf + strlen(buf), sizeof buf - strlen(buf), "%s", dots);
			if (!(line = zy__line(app, px, semibold, false, buf))) continue;
		} else {
			if (len[i] <= 0 || len[i] >= (int)sizeof buf) continue;
			memcpy(buf, at[i], (size_t)len[i]);
			buf[len[i]] = '\0';
			if (!(line = zy__line(app, px, semibold, false, buf))) continue;
		}
		if (flags & ZY_TEXT_CENTER) lx += (float)((zy_px(app, w) - line->w) / 2);
		else if (flags & ZY_TEXT_RIGHT) lx += (float)(zy_px(app, w) - line->w);
		/* Each line in the middle of its box of the role's line */
		put_role(app, line, px, lx, (float)zy_px(app, y + i * step + (step - size) / 2), color);
	}
	return shown * step;
}

int zy_text_box(zy_app *app, zy_text_role role, int x, int y, int w, unsigned flags, zy_color color, const char *utf8)
{
	return boxed(app, role, x, y, w, 0, flags, color, utf8, "zy_text_box");
}

int zy_text_lines(zy_app *app, zy_text_role role, int x, int y, int w, int most_lines, unsigned flags, zy_color color,
                  const char *utf8)
{
	return most_lines > 0 ? boxed(app, role, x, y, w, most_lines, flags, color, utf8, "zy_text_lines") : 0;
}

int zy_text_line_count(zy_app *app, zy_text_role role, int w, const char *utf8)
{
	bool semibold;
	int px;

	if (!app || !utf8 || w <= 0) return 0;
	px = zy__role_px(app, role, &semibold);
	return zy__wrap(app, px, semibold, utf8, zy_px(app, w), NULL, NULL, 0);
}

/* ---- A line too long for its place ---- */

/* The slide's pace and the room its ends fade over, in units, as the
 * system's long names move (the words of ZY_MS_SLIDE_HOLD in tokens.h) */
#define SLIDE_PACE 70
#define SLIDE_FADE 36
/* A line not asked for in this many frames slides no more: its clock is
 * another line's to take, and it starts from its hold when it is back */
#define SLIDE_GONE 15

float zy__slide_at(zy_app *app, float over, unsigned ms)
{
	const float pace = zy__pxf(app, SLIDE_PACE) / 1000.0f;
	unsigned go, at;

	if (over <= 0 || pace <= 0) return 0;
	go = (unsigned)(over / pace) + 1;
	at = ms % (ZY_MS_SLIDE_HOLD + go + ZY_MS_SLIDE_END + go);
	if (at < ZY_MS_SLIDE_HOLD) return 0;
	at -= ZY_MS_SLIDE_HOLD;
	if (at < go) return (float)at * pace < over ? (float)at * pace : over;
	at -= go;
	if (at < ZY_MS_SLIDE_END) return over;
	at -= ZY_MS_SLIDE_END;
	return over - (float)at * pace > 0 ? over - (float)at * pace : 0;
}

static unsigned mix(unsigned h, const void *bytes, size_t n)
{
	const unsigned char *p = bytes;

	while (n--) h = (h ^ *p++) * 16777619u;
	return h;
}

unsigned zy__slide_ms(zy_app *app, const char *utf8, size_t n, float x, float y)
{
	const unsigned now = zy__ms(app);
	unsigned key = mix(mix(mix(2166136261u, utf8, n), &x, sizeof x), &y, sizeof y);
	int i, at = -1, old = 0;

	if (!key) key = 1;
	/* Each line has its own clock, as each of the system's long lines has
	 * its focus's: the lines that begin in one frame (a row's name and the
	 * line under it) begin together, and each goes its own length. The
	 * line asked for longest ago gives its clock to a new one. */
	for (i = 0; i < ZY__SLIDES; i++) {
		if (app->slide[i].key == key) at = i;
		/* A clock nobody has, before one a line has */
		if (app->slide[old].key && (!app->slide[i].key || app->slide[i].seen < app->slide[old].seen)) old = i;
	}
	if (at < 0 || app->frames - app->slide[at].seen > SLIDE_GONE) {
		if (at < 0) at = old;
		app->slide[at].key = key;
		app->slide[at].since = now;
	}
	app->slide[at].seen = app->frames;
	return now - app->slide[at].since;
}

float zy__slide_fade(zy_app *app, float x, float x0, float x1, bool cut_left, bool cut_right)
{
	const float fade = zy__pxf(app, SLIDE_FADE);
	float a = 1;

	if (fade <= 0) return 1;
	if (cut_left && (x - x0) / fade < a) a = (x - x0) / fade;
	if (cut_right && (x1 - x) / fade < a) a = (x1 - x) / fade;
	return a < 0 ? 0 : a;
}

/* `room` pixels of a line from `off` pixels into it, at (x, top), its ends
 * fading where the line goes on past them */
static void put_window(zy_app *app, const struct zy_line *line, float x, float top, float off, float room, zy_color c)
{
	const struct line *l = (const struct line *)(const void *)line;
	const struct zy_pose *p = &app->pose;
	const bool cut_left = off > 0.5f, cut_right = off + room < (float)line->w - 0.5f;
	const float fade = zy__pxf(app, SLIDE_FADE) < room / 2 ? zy__pxf(app, SLIDE_FADE) : room / 2;
	float at[4];
	SDL_Vertex v[8];
	int idx[18], n = 0, i;
	SDL_BlendMode was;

	if (!l->tex) return;
	at[n++] = 0;
	if (cut_left) at[n++] = fade;
	if (cut_right) at[n++] = room - fade;
	at[n++] = room;
	for (i = 0; i < n; i++) {
		const float solid = zy__slide_fade(app, x + at[i], x, x + room, cut_left, cut_right);
		const float a = (float)c.a * p->alpha * solid;
		const SDL_Color tint = { c.r, c.g, c.b, (Uint8)(a <= 0 ? 0 : a >= 255 ? 255 : a + 0.5f) };
		int k;

		for (k = 0; k < 2; k++) {
			SDL_Vertex *q = &v[2 * i + k];

			q->position.x = (x + at[i]) * p->k + p->ox;
			q->position.y = (top + (float)(k * line->h)) * p->k + p->oy;
			q->tex_coord.x = (off + at[i]) / (float)line->w;
			q->tex_coord.y = (float)k;
			q->color = tint;
		}
		if (!i) continue;
		idx[6 * (i - 1)] = 2 * i - 2;
		idx[6 * (i - 1) + 1] = 2 * i;
		idx[6 * (i - 1) + 2] = 2 * i + 1;
		idx[6 * (i - 1) + 3] = 2 * i - 2;
		idx[6 * (i - 1) + 4] = 2 * i + 1;
		idx[6 * (i - 1) + 5] = 2 * i - 1;
	}
	/* The line's own tint is for a plain put: here each corner has its own */
	SDL_SetTextureColorMod(l->tex, 255, 255, 255);
	SDL_SetTextureAlphaMod(l->tex, 255);
	SDL_GetRenderDrawBlendMode(app->renderer, &was);
	SDL_SetRenderDrawBlendMode(app->renderer, SDL_BLENDMODE_BLEND);
	SDL_RenderGeometry(app->renderer, l->tex, v, 2 * n, idx, 6 * (n - 1));
	SDL_SetRenderDrawBlendMode(app->renderer, was);
}

/* How many bytes of `utf8` stay before "..." in `room` pixels, whole
 * characters of it; the sign itself into `dots` */
static int cut_for(zy_app *app, struct zy_text *t, int px, bool semibold, const char *utf8, int room, const char **dots)
{
	const size_t len = strlen(utf8) < LINE_BYTES - 8 ? strlen(utf8) : LINE_BYTES - 8;
	unsigned key = mix(mix(mix(mix(2166136261u, utf8, len), &px, sizeof px), &room, sizeof room), &semibold, sizeof semibold);
	char buf[LINE_BYTES];
	int low = 0, high, i;

	/* One sign where the face has it, three dots where not */
	*dots = zy__line_width(app, px, semibold, false, "\xE2\x80\xA6", NULL) > 0 ? "\xE2\x80\xA6" : "...";
	if (!key) key = 1;
	for (i = 0; i < CUTS; i++)
		if (t->cut[i].key == key && t->cut[i].bytes <= (int)len) return t->cut[i].bytes;
	/* The longest start of it that fits with the sign after it: the widths
	 * grow with the bytes, so halving finds it */
	high = (int)len;
	while (low < high) {
		int mid = (low + high + 1) / 2;

		while (mid > low && ((unsigned char)utf8[mid] & 0xC0) == 0x80) mid--;
		if (mid == low) {
			mid = (low + high + 1) / 2;
			while (mid < high && ((unsigned char)utf8[mid] & 0xC0) == 0x80) mid++;
		}
		snprintf(buf, sizeof buf, "%.*s%s", mid, utf8, *dots);
		if (zy__line_width(app, px, semibold, false, buf, NULL) <= room) low = mid;
		else if (mid == high) high = low;
		else high = mid - 1;
		while (high > low && ((unsigned char)utf8[high] & 0xC0) == 0x80) high--;
	}
	while (low > 0 && utf8[low - 1] == ' ') low--;
	t->cut[t->cut_next % CUTS].key = key;
	t->cut[t->cut_next++ % CUTS].bytes = low;
	return low;
}

int zy_text_fit(zy_app *app, zy_text_role role, int x, int y, int w, zy_color color, const char *utf8, int mode)
{
	const struct zy_line *line;
	struct zy_text *t;
	char buf[LINE_BYTES];
	const char *dots;
	bool semibold;
	float left, top;
	int px, room, wide;

	if (!zy__can_draw(app, "zy_text_fit") || !utf8 || !*utf8 || w <= 0 || !(t = text_of(app))) return 0;
	px = zy__role_px(app, role, &semibold);
	left = (float)zy_px(app, x);
	room = zy_px(app, x + w) - zy_px(app, x);
	wide = zy__line_width(app, px, semibold, false, utf8, NULL);
	if (wide <= room) return zy_text(app, role, x, y, color, utf8);
	if (mode == ZY_FIT_SLIDE) {
		if (!(line = zy__line(app, px, semibold, false, utf8))) return 0;
		/* It moves: zy_sliding says so until a frame is shown without it */
		app->slide_drawn = true;
		top = (float)zy_px(app, y) + (float)(px * 2 / 5) + (float)(line->cap / 2) - (float)line->base;
		put_window(app, line, left, (float)(int)(top + 0.5f),
		           (float)(int)zy__slide_at(app, (float)(line->w - room), zy__slide_ms(app, utf8, strlen(utf8), left, top)),
		           (float)room, color);
		return w;
	}
	snprintf(buf, sizeof buf, "%.*s", cut_for(app, t, px, semibold, utf8, room, &dots), utf8);
	snprintf(buf + strlen(buf), sizeof buf - strlen(buf), "%s", dots);
	if (!(line = zy__line(app, px, semibold, false, buf))) return 0;
	put_role(app, line, px, left, (float)zy_px(app, y), color);
	return (int)((float)line->w / app->screen.scale + 0.999f) < w ? (int)((float)line->w / app->screen.scale + 0.999f) : w;
}
