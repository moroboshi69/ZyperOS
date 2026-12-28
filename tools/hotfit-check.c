/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-hotfit: what stands beside Share Screen's code (src/hotfit.h,
 * drawn by src/sharepanel.c on src/codepage.c's page) is whole on the narrowest canvas, 1024 x 768, in
 * all ten languages; and the line under the title of the list of places and of
 * a TV's page (src/sharepanel.c), with a TV's name as long as one is kept.
 *
 * Its widths are the fonts' own advances (hmtx, by the characters of cmap),
 * times the type's size. The launcher rounds each letter to a pixel, so a line
 * is held to the room less a fiftieth; make check-i18n-shots has the drawn
 * picture. */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/canvasfit.h"
#include "../src/hotfit.h"
#include "../src/i18n.h"
#include "../src/linebreak.h"
#include "../src/qr.h"

static int fails;
static void check(bool ok, const char *fmt, ...)
{
	va_list ap;

	if (ok) return;
	fails++;
	printf("  FAIL ");
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	puts("");
}

/* ---- a font's advances ------------------------------------------------------ */

typedef struct {
	uint8_t *d;
	size_t n;
	uint32_t hmtx, cmap;         /* cmap: its format 4 or 12 table */
	int em, metrics;
} face;

static uint32_t u16(const face *f, size_t at) { return at + 2 <= f->n ? (uint32_t)f->d[at] << 8 | f->d[at + 1] : 0; }
static uint32_t u32(const face *f, size_t at) { return u16(f, at) << 16 | u16(f, at + 2); }

static face face_open(const char *path)
{
	face f = { 0 };
	FILE *in = fopen(path, "rb");
	uint32_t cmap = 0;

	if (!in) { printf("  FAIL no %s\n", path); exit(1); }
	fseek(in, 0, SEEK_END);
	f.n = (size_t)ftell(in);
	rewind(in);
	f.d = malloc(f.n);
	if (!f.d || fread(f.d, 1, f.n, in) != f.n) { printf("  FAIL %s cannot be read\n", path); exit(1); }
	fclose(in);
	for (uint32_t i = 0; i < u16(&f, 4); i++) {
		const size_t t = 12 + 16 * i;
		const uint32_t at = u32(&f, t + 8);

		if (!memcmp(f.d + t, "head", 4)) f.em = (int)u16(&f, at + 18);
		if (!memcmp(f.d + t, "hhea", 4)) f.metrics = (int)u16(&f, at + 34);
		if (!memcmp(f.d + t, "hmtx", 4)) f.hmtx = at;
		if (!memcmp(f.d + t, "cmap", 4)) cmap = at;
	}
	for (uint32_t i = 0; cmap && i < u16(&f, cmap + 2); i++) {
		const uint32_t at = cmap + u32(&f, cmap + 4 + 8 * i + 4), kind = u16(&f, at);

		if (kind == 12 || (kind == 4 && !f.cmap)) f.cmap = at;
	}
	if (!f.em || !f.metrics || !f.hmtx || !f.cmap) { printf("  FAIL %s is no font this reads\n", path); exit(1); }
	return f;
}

static uint32_t glyph(const face *f, uint32_t c)
{
	if (u16(f, f->cmap) == 12) {
		for (uint32_t i = 0; i < u32(f, f->cmap + 12); i++) {
			const size_t g = f->cmap + 16 + 12 * (size_t)i;

			if (c >= u32(f, g) && c <= u32(f, g + 4)) return u32(f, g + 8) + c - u32(f, g);
		}
		return 0;
	}
	for (uint32_t i = 0, n = u16(f, f->cmap + 6) / 2; i < n; i++) {
		const size_t end = f->cmap + 14 + 2 * i, start = end + 2 * n + 2, delta = start + 2 * n, range = delta + 2 * n;

		if (c > u16(f, end)) continue;
		if (c < u16(f, start)) return 0;
		if (!u16(f, range)) return (c + u16(f, delta)) & 0xffff;
		c = u16(f, range + u16(f, range) + 2 * (c - u16(f, start)));
		return c ? (c + u16(f, delta)) & 0xffff : 0;
	}
	return 0;
}

static uint32_t next_char(const char **s)
{
	const uint8_t *p = (const uint8_t *)*s;
	const int more = p[0] >= 0xf0 ? 3 : p[0] >= 0xe0 ? 2 : p[0] >= 0xc0 ? 1 : 0;
	uint32_t c = more ? p[0] & (0x3fu >> more) : p[0];

	for (int i = 1; i <= more; i++) c = c << 6 | (p[i] & 0x3f);
	*s += 1 + more;
	return c;
}

static int advance(const face *f, uint32_t c)
{
	const uint32_t g = glyph(f, c);

	/* One the face has not is drawn by another: a whole em, more than any is */
	if (!g) return f->em;
	return (int)u16(f, f->hmtx + 4 * (size_t)(g < (uint32_t)f->metrics ? g : (uint32_t)f->metrics - 1));
}

typedef struct { const face *f; int size; bool tabular; } type;

static int wide(void *ctx, const char *s)
{
	const type *t = ctx;
	long w = 0;
	int cell = 0;

	for (uint32_t c = '0'; c <= '9'; c++) if (advance(t->f, c) > cell) cell = advance(t->f, c);
	while (*s) {
		const uint32_t c = next_char(&s);

		if (c < ' ') continue;                 /* private_name's tag, which no text shows */
		w += t->tabular && c >= '0' && c <= '9' ? cell : advance(t->f, c);
	}
	return (int)((w * t->size + t->f->em - 1) / t->f->em);
}

/* ---- the address ------------------------------------------------------------- */

static int address_wide(void *ctx, bool small, const char *s)
{
	type t = { ctx, small ? DS_TYPE_META : DS_TYPE_MENU, true };

	return wide(&t, s);
}

static int modules(const char *address)
{
	static unsigned char m[QR_SIZE_MAX * QR_SIZE_MAX];
	char url[96];

	snprintf(url, sizeof url, "http://%s/#Zr8kQ2mXv7Lp4TnB", address);
	return qr_encode(url, m);
}

static int less(int room) { return room - room / 50; }

static hotfit address(face *f, const char *a, int canvas_w)
{
	const int room = hotfit_beside(canvas_w, modules(a));
	const hotfit h = hotfit_address(a, room, address_wide, f);
	char all[128] = "";

	for (int i = 0; i < h.lines; i++) {
		const int w = address_wide(f, h.small, h.line[i]);

		check(w <= less(room), "\"%s\" on %d: \"%s\" is %d wide, the column %d", a, canvas_w, h.line[i], w, room);
		strcat(all, h.line[i]);
	}
	check(!strcmp(all, a), "\"%s\" on %d: what stands there is \"%s\"", a, canvas_w, all);
	check(hotfit_over_pin(modules(a), hotfit_height(&h)), "\"%s\" on %d: the address meets the PIN under it", a, canvas_w);
	check(4 * CODEPAGE_KEY_W + 3 * CODEPAGE_KEY_GAP <= room, "\"%s\" on %d: the PIN's keys are wider than the column, %d", a, canvas_w, room);
	return h;
}

/* A source file; good until the next one */
static const char *source(const char *path)
{
	static char src[128 * 1024];
	FILE *f = fopen(path, "r");
	const size_t n = f ? fread(src, 1, sizeof src - 1, f) : 0;

	if (f) fclose(f);
	check(n > 0 && n < sizeof src - 1, "%s cannot be read whole", path);
	src[n] = '\0';
	return src;
}

/* The function `fn` of `src` (its first words) into `out`, false for none */
static bool function(const char *src, const char *fn, char *out, size_t size)
{
	const char *at = strstr(src, fn), *end = at ? strstr(at, "\n}\n") : NULL;

	if (!end || (size_t)(end - at) >= size) return false;
	snprintf(out, size, "%.*s", (int)(end - at), at);
	return true;
}

/* Text it draws is neither cut nor slid */
static bool draws_whole(const char *body) { return !strstr(body, "marquee") && !strstr(body, "fit_text"); }

/* The line under the title goes through the lines that are whole, never through
 * the lists' words(), which slides; the title may */
static bool sub_whole(const char *body)
{
	const char *w = body;

	if (!draws_whole(body) || !strstr(body, "hotpanel_lines(r, x, ") || !strstr(body, "sub_said(sub, name, ")) return false;
	while ((w = strstr(w, "words("))) {
		if (strncmp(w, "words(r, ft, heading,", 21)) return false;
		w++;
	}
	return true;
}

/* Nothing in the functions that draw them cuts or slides */
static void drawn_whole(void)
{
	static const char *FN[] = { "static void address_draw(", "static void code_draw(" };
	static char body[16 * 1024], bad[16 * 1024];
	const char *src = source("src/sharepanel.c");
	char *at;

	for (size_t i = 0; i < sizeof FN / sizeof FN[0]; i++) {
		check(function(src, FN[i], body, sizeof body), "src/sharepanel.c has no %s", FN[i]);
		check(draws_whole(body), "src/sharepanel.c, %s: it cuts or slides", FN[i]);
	}
	check(strstr(body, "address_draw(r, x, ") != NULL, "src/sharepanel.c: the address does not go through address_draw");
	check(function(source("src/hotpanel.c"), "int hotpanel_lines(", body, sizeof body) && draws_whole(body), "src/hotpanel.c, hotpanel_lines: it cuts or slides");
	check(function(source("src/sharepanel.c"), "static void head_draw(", body, sizeof body), "src/sharepanel.c has no head_draw");
	check(sub_whole(body), "src/sharepanel.c, head_draw: the line under the title is cut or slides");
	/* The row against itself: the same function with that line drawn as a list's row */
	at = strstr(body, "hotpanel_lines(");
	if (at) {
		snprintf(bad, sizeof bad, "%.*swords(%s", (int)(at - body), body, at + strlen("hotpanel_lines("));
		check(!sub_whole(bad), "a line under the title that slides is not seen");
	}
	/* A name goes apart from its sentence, or the sentence would be shortened with it */
	check(function(source("src/shareview_screen.c"), "static void tv_show(", body, sizeof body), "src/shareview_screen.c has no tv_show");
	check(strstr(body, "p.name = v->name;") != NULL && !strstr(body, "snprintf(sub"), "src/shareview_screen.c, tv_show: the TV's name is put into its line there");
}

/* ---- the words ---------------------------------------------------------------- */

static int lines_of(const face *f, const char *s, int room, int most)
{
	char l[LB_MAX_LINES][LB_LINE];
	type t = { f, DS_TYPE_META, false };
	const int n = lb_fill(s, less(room), LB_MAX_LINES, wide, &t, l);

	check(n <= most, "%s: \"%s\" takes %d lines of %d, %d at most", lang_code(i18n_lang()), s, n, room, most);
	/* one word wider than the room would be cut */
	check(hotfit_all(s, l, n), "%s: \"%s\" has a word wider than %d", lang_code(i18n_lang()), s, room);
	return n;
}

/* ---- the line under the title of the other pages ------------------------------- */

/* DS_RING_WAIT_D, the ring before "Asking ...": src/ds/gauge.h needs SDL */
static int ring(void)
{
	const char *at = strstr(source("src/ds/gauge.h"), "#define DS_RING_WAIT_D");
	const int d = at ? atoi(at + strlen("#define DS_RING_WAIT_D")) : 0;

	check(d > 0, "src/ds/gauge.h has no DS_RING_WAIT_D");
	return d;
}

/* `id` with a TV's name in it, as private_name gives it, its tag first: on two
 * lines at most, the words round the name whole, and the name whole unless it is
 * `may_cut` */
static void named(const face *f, str_id id, const char *name, int room, bool may_cut)
{
	const char *say = T(id), *hole = strstr(say, "%s");
	char tagged[96], out[LB_LINE];
	type t = { f, DS_TYPE_META, false };
	size_t before, after, left;
	bool all;

	check(hole != NULL, "%s: \"%s\" has no place for a name", lang_code(i18n_lang()), say);
	if (!hole) return;
	snprintf(tagged, sizeof tagged, "\x02%s", name);
	all = hotfit_named(out, sizeof out, say, tagged, less(room), HOT_LINES, wide, &t);
	check(all, "%s: \"%s\" is wider than two lines of %d", lang_code(i18n_lang()), out, room);
	before = (size_t)(hole - say);
	after = strlen(hole + 2);
	left = strlen(out);
	check(left > before + after && !strncmp(out, say, before) && !strcmp(out + left - after, hole + 2),
	      "%s: \"%s\": the words round the name are not whole", lang_code(i18n_lang()), out);
	check(out[before] == '\x02', "%s: \"%s\": the name lost its tag", lang_code(i18n_lang()), out);
	check(may_cut || strstr(out, tagged), "%s: \"%s\": the name is cut", lang_code(i18n_lang()), out);
}

static void subs(const face *f, int ring_d)
{
	static const str_id PLAIN[] = { S_SCREENSHARE_TV_SLOW, S_SCREENSHARE_TV_HEADSET, S_SCREENSHARE_TV_NO_SOUND, S_SCREENSHARE_WIFI_GONE };
	static const str_id NAMED[] = { S_SCREENSHARE_TV_ASKING, S_SCREENSHARE_TV_SHOWS, S_SCREENSHARE_TV_CANNOT, S_SCREENSHARE_TV_TAKEN, S_SCREENSHARE_TV_GONE };
	/* 63 bytes, the most src/sharetv.c keeps: words, one word of the widest letter, and three bytes a letter */
	static const char *LONG[] = {
		"The Big Television in the Living Room of the House by the Sea 2",
		"WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW",
		"客厅里的那台很大很大的电视机在窗户旁边的墙",
	};
	const int room = CANVAS_W - DS_INSET - DS_PAGE_HEAD_X;
	int two = 0;

	/* The list's first place begins where a second line would be */
	lines_of(f, T(S_SCREENSHARE_WHERE_SUB), room, 1);
	for (size_t i = 0; i < sizeof PLAIN / sizeof PLAIN[0]; i++) two += lines_of(f, T(PLAIN[i]), room, HOT_LINES) == 2;
	for (size_t i = 0; i < sizeof NAMED / sizeof NAMED[0]; i++) {
		const int r = NAMED[i] == S_SCREENSHARE_TV_ASKING ? room - ring_d - DS_HINT_GAP : room;

		named(f, NAMED[i], "Living Room TV", r, false);
		for (size_t k = 0; k < sizeof LONG / sizeof LONG[0]; k++) named(f, NAMED[i], LONG[k], r, true);
	}
	printf("  %-7s under the title of a TV's page: %d of its 4 plain lines on two\n", lang_code(i18n_lang()), two);
}

int main(void)
{
	static const char *LANGS[] = { "en", "zh-Hans", "es", "pt-BR", "fr", "de", "ja", "it", "vi", "ko" };
	face lexend = face_open("design/fonts/menu.ttf"), zh = face_open("design/fonts/zh-menu.otf"),
	     ja = face_open("design/fonts/ja-menu.otf"), ko = face_open("design/fonts/ko-menu.ttf");
	const int ring_d = ring();
	hotfit h;

	h = address(&lexend, "192.168.1.45:8096/w", CANVAS_W);
	check(!h.small, "a home's address is small");
	printf("  a home's address on %d line%s, the code %d units a side\n", h.lines, h.lines == 1 ? "" : "s", hotfit_code_side(modules("192.168.1.45:8096/w")));
	h = address(&lexend, "255.255.255.255:8098/w", CANVAS_W);
	check(!strcmp(h.line[0], h.lines == 1 ? "255.255.255.255:8098/w" : "255.255.255.255"), "the longest address: %d lines, \"%s\"", h.lines, h.line[0]);
	h = address(&lexend, "10.0.0.2:8096/w", CANVAS_W);
	h = address(&lexend, "255.255.255.255:8098/w", 1368);
	check(h.lines == 1 && !h.small, "a 16:9 canvas has the longest on one line: %d", h.lines);
	drawn_whole();
	/* A second line under the title of a TV's page ends over the art, which begins 24 units into the body */
	check(DS_PAGE_SUB_Y + DS_LINE_META + DS_TYPE_META / 2 <= DS_PAGE_BODY_Y + DS_SECTION, "a second line under the title meets the art");
	/* The rows against themselves: English's longest forced to one line does not pass for whole */
	{
		type t = { &lexend, DS_TYPE_META, false };
		char l[LB_MAX_LINES][LB_LINE], out[LB_LINE];
		const int wide_as = less(CANVAS_W - DS_INSET - DS_PAGE_HEAD_X);

		i18n_set(LANG_EN);
		check(!hotfit_all(T(S_SCREENSHARE_TV_HEADSET), l, lb_fill(T(S_SCREENSHARE_TV_HEADSET), wide_as, 1, wide, &t, l)),
		      "a line cut at the end of one is not seen");
		check(!hotfit_named(out, sizeof out, "%s and a sentence round it that is much too long for the one line that it is given here", "TV", wide_as, 1, wide, &t),
		      "a sentence cut round its name is not seen");
	}

	for (size_t i = 0; i < sizeof LANGS / sizeof LANGS[0]; i++) {
		const face *f = !strcmp(LANGS[i], "zh-Hans") ? &zh : !strcmp(LANGS[i], "ja") ? &ja : !strcmp(LANGS[i], "ko") ? &ko : &lexend;
		static const str_id SUB[] = { S_MESH_GETTING_CODE, S_MESH_WAITING };
		static const str_id NOTE[] = { S_SCREENSHARE_SCAN, S_SCREENSHARE_SCAN_ONLY, S_SCREENSHARE_NEWS_SMALLER };
		static const str_id END[] = { S_MENU_NEEDS_WIFI, S_SCREENSHARE_WIFI_GONE, S_SCREENSHARE_NO_START,
		                              S_SCREENSHARE_NEWS_NO_PICTURE, S_SCREENSHARE_NEWS_STOPPED };
		/* The head's room, and with the three dots after its line */
		const int head = CANVAS_W - CODEPAGE_EDGE - DS_PAGE_HEAD_X, dots = 2 * DS_GRID + 3 * (3 * DS_GRID / 2) + 2 * DS_GRID;
		const int room = hotfit_beside(CANVAS_W, modules("255.255.255.255:8098/w")), line = CANVAS_W - 2 * CODEPAGE_EDGE;
		type title = { f, DS_TYPE_TITLE, false }, key = { f, DS_TYPE_SUPPORT, false };
		char who[96];

		i18n_set(lang_parse(LANGS[i]));
		check(!strcmp(lang_code(i18n_lang()), LANGS[i]), "no language %s", LANGS[i]);
		for (size_t k = 0; k < sizeof SUB / sizeof SUB[0]; k++) lines_of(f, T(SUB[k]), head - dots, 1);
		for (int v = 1; v <= 4; v++) {
			snprintf(who, sizeof who, TN(S_SCREENSHARE_VALUE_WATCHING, v), v);
			lines_of(f, who, head - dots, 1);
		}
		/* An end's line, in the head of the pages with the art */
		for (size_t k = 0; k < sizeof END / sizeof END[0]; k++) lines_of(f, T(END[k]), head, HOT_LINES);
		lines_of(f, T(S_SCREENSHARE_ADDRESS), room, 1);
		lines_of(f, T(S_SCREENSHARE_NEWS_PIN_OFF), room, CODEPAGE_NO_PIN_LINES);
		/* The line under the code: need_line_draw leaves out one that is too wide in **support** */
		for (size_t k = 0; k < sizeof NOTE / sizeof NOTE[0]; k++)
			check(wide(&key, T(NOTE[k])) <= less(line), "%s: \"%s\" is wider than the page", LANGS[i], T(NOTE[k]));
		/* The title, and the two keys at the foot: their words, and for each a glyph and
		 * its gaps, an inset and a line of **meta** */
		check(wide(&title, T(S_SCREENSHARE_ROW)) <= less(head), "%s: the title is wider than the page", LANGS[i]);
		check(wide(&key, T(S_KEYHINT_CLOSE)) + wide(&key, T(S_SCREENSHARE_STOP)) + 2 * (DS_INSET + DS_LINE_META) <= CANVAS_W - 2 * DS_INSET,
		      "%s: the keys are wider than the foot", LANGS[i]);
		subs(f, ring_d);
	}
	free(lexend.d); free(zh.d); free(ja.d); free(ko.d);
	printf(fails ? "check-hotfit: %d FAILED\n" : "check-hotfit: ok\n", fails);
	return fails != 0;
}
