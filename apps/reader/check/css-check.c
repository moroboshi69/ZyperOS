/* SPDX-License-Identifier: MIT */
/* check-css: the part of CSS the reader keeps (src/css.c). A sheet as
 * books write one, and for each tag (written as its path, "div.poem p#x.a")
 * what the reader must take from it, written as the facts it sets. Then the
 * sheet with bytes changed at random, added and matched under the
 * sanitizers. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/css.h"

static int failures;

static const char sheet[] =
	"@charset \"utf-8\"; @import url(x.css);\n"
	"/* a comment { } */ <!--\n"
	"body { margin: 5%; font-family: Georgia, serif; color: #333; line-height: 1.4 }\n"
	"p { text-indent: 1.5em; margin: 0; text-align: justify; }\n"
	"p.first, h1 + p, .noindent { text-indent: 0 }\n"
	"h1, h2 { text-align: center; page-break-before: always; margin: 2em 0 1em; font-weight: bold }\n"
	"h2 { page-break-before: auto }\n"
	"i, em, .it { font-style: italic } .it .rm { font-style: normal }\n"
	".sc { font-variant: small-caps } .u { text-decoration: underline } .caps { text-transform: uppercase }\n"
	"div.poem { margin-left: 10%; } div.poem p { text-indent: 0; text-align: left }\n"
	"div.poem > p.i2 { margin-left: 2em }\n"
	"#colophon { text-align: right; font-size: 80% } p#colophon.big { font-size: 1.5em }\n"
	".hidden, .pagenum { display: none } span.vis { visibility: hidden }\n"
	"pre, code { font-family: \"Courier New\", monospace; white-space: pre }\n"
	"sup { vertical-align: super; font-size: smaller } a:hover { font-weight: bold } p[lang] { font-style: italic }\n"
	"@media print { p { text-indent: 3em } h1 { text-align: left } }\n"
	"@font-face { font-family: X; src: url(x.otf) }\n"
	"blockquote { margin: 1em 40px 12pt 3em; } .big { margin-top: 99em; margin-left: 99em; text-indent: -2em }\n"
	".a.b.c { font-weight: 700 } .a.b.c.d { font-weight: 400 } .late { font-weight: 300 } .late { font-style: oblique }\n"
	"td { text-align: center !important; } .x { display: inline-block } .y { display: table-cell }\n"
	"--> p.unclosed { font-weight: bold";

/* What a style sets, as the cases write it */
static void dump(const bk_style *s, char *out, size_t room)
{
	static const char *show[] = { "inline", "block", "none" }, *align[] = { "start", "center", "end", "justify" };
	static const char *line[] = { "none", "under", "through" }, *raise[] = { "none", "super", "sub" };
	size_t w = 0;

	out[0] = 0;
#define ADD(...) w += (size_t)snprintf(out + w, w < room ? room - w : 0, __VA_ARGS__)
	if (s->set & BK_SET_SHOW) ADD("show=%s ", show[s->show]);
	if (s->set & BK_SET_ITALIC) ADD("italic=%d ", s->italic);
	if (s->set & BK_SET_BOLD) ADD("bold=%d ", s->bold);
	if (s->set & BK_SET_ALIGN) ADD("align=%s ", align[s->align]);
	if (s->set & BK_SET_INDENT) ADD("indent=%d ", s->indent);
	if (s->set & BK_SET_TOP) ADD("top=%d ", s->top);
	if (s->set & BK_SET_BOTTOM) ADD("bottom=%d ", s->bottom);
	if (s->set & BK_SET_LEFT) ADD("left=%d ", s->left);
	if (s->set & BK_SET_BREAK_BEFORE) ADD("before=%d ", s->break_before);
	if (s->set & BK_SET_BREAK_AFTER) ADD("after=%d ", s->break_after);
	if (s->set & BK_SET_CAPS) ADD("caps=%d ", s->small_caps);
	if (s->set & BK_SET_LINE) ADD("line=%s ", line[s->line]);
	if (s->set & BK_SET_UPPER) ADD("upper=%d ", s->upper);
	if (s->set & BK_SET_PRE) ADD("pre=%d ", s->pre);
	if (s->set & BK_SET_MONO) ADD("mono=%d ", s->mono);
	if (s->set & BK_SET_RAISE) ADD("raise=%s ", raise[s->raise]);
	if (s->set & BK_SET_SIZE) ADD("size=%d ", s->size);
#undef ADD
	if (w && w < room)
		out[w - 1] = 0;
}

/* "div.poem p#x.a.b" as the tags one inside another */
static int path_of(const char *text, bk_element *path, char *store)
{
	int depth = 0;

	strcpy(store, text);
	for (char *p = strtok(store, " "); p && depth < 16; p = strtok(NULL, " ")) {
		bk_element *e = &path[depth++];
		char *hash = strchr(p, '#'), *dot = strchr(p, '.');

		memset(e, 0, sizeof(*e));
		e->tag = p;
		e->tag_n = strcspn(p, "#.");
		if (hash) {
			e->id = hash + 1;
			e->id_n = strcspn(hash + 1, ".");
		}
		if (dot && (!hash || dot > hash || 1)) {
			/* Classes are given as the attribute has them: with spaces */
			e->classes = dot + 1;
			e->classes_n = strcspn(dot + 1, "#");
			for (size_t i = 0; i < e->classes_n; i++)
				if (dot[1 + i] == '.')
					dot[1 + i] = ' ';
		}
	}
	return depth;
}

static void expect(const bk_css *css, const char *path_text, const char *inline_style, const char *want)
{
	bk_element path[16];
	char store[256], got[512];
	bk_style s = { 0 };
	int depth = path_of(path_text, path, store);

	bk_css_match(css, path, depth, &s);
	if (inline_style)
		bk_css_inline(inline_style, strlen(inline_style), &s);
	dump(&s, got, sizeof(got));
	if (strcmp(got, want) != 0) {
		fprintf(stderr, "check-css: FAIL %s%s%s\n   wanted [%s]\n   got    [%s]\n", path_text,
			inline_style ? " style=" : "", inline_style ? inline_style : "", want, got);
		failures++;
	}
}

static uint64_t rng = 5;
static unsigned rnd(void)
{
	rng = rng * 6364136223846793005ull + 1442695040888963407ull;
	return (unsigned)(rng >> 33);
}

int main(void)
{
	bk_css *css = bk_css_new();
	int n_cases = 0;

	if (!css || !bk_css_add(css, sheet, sizeof(sheet) - 1)) {
		fprintf(stderr, "check-css: no sheet\n");
		return 1;
	}
#define CASE(path, style, want) (n_cases++, expect(css, path, style, want))
	CASE("html body", NULL, "top=0 bottom=0 left=0");
	CASE("body p", NULL, "align=justify indent=150 top=0 bottom=0 left=0");
	CASE("body p.first", NULL, "align=justify indent=0 top=0 bottom=0 left=0");
	CASE("body h1", NULL, "bold=1 align=center top=200 bottom=100 left=0 before=1");
	CASE("body h2", NULL, "bold=1 align=center top=200 bottom=100 left=0 before=0");
	CASE("p i", NULL, "italic=1");
	CASE("p span.it span.rm", NULL, "italic=0");
	CASE("p span.rm", NULL, "");
	CASE("p span.sc.u.caps", NULL, "caps=1 line=under upper=1");
	CASE("body div.poem", NULL, "left=250");
	CASE("body div.poem p", NULL, "align=start indent=0 top=0 bottom=0 left=0");
	CASE("body div.poem div p.i2", NULL, "align=start indent=0 top=0 bottom=0 left=200");
	CASE("body div.other p.i2", NULL, "align=justify indent=150 top=0 bottom=0 left=0");
	CASE("body p#colophon", NULL, "align=end indent=150 top=0 bottom=0 left=0 size=-1");
	CASE("body p#colophon.big", NULL, "align=end indent=0 top=400 bottom=0 left=600 size=1");
	CASE("p span.pagenum", NULL, "show=none");
	CASE("p span.vis", NULL, "show=none");
	CASE("body pre", NULL, "pre=1 mono=1");
	CASE("p sup", NULL, "raise=super size=-1");
	CASE("p a", NULL, "");
	CASE("body blockquote", NULL, "top=100 bottom=100 left=300");
	CASE("p span.a.b.c", NULL, "bold=1");
	CASE("p span.a.b.c.d", NULL, "bold=1");
	CASE("p span.late", NULL, "italic=1 bold=0");
	CASE("tr td", NULL, "align=center");
	CASE("p span.x", NULL, "show=inline");
	CASE("p span.y", NULL, "show=block");
	CASE("body p.unclosed", NULL, "bold=1 align=justify indent=150 top=0 bottom=0 left=0");
	CASE("body P.first", NULL, "align=justify indent=0 top=0 bottom=0 left=0");
	CASE("body p.First", NULL, "align=justify indent=150 top=0 bottom=0 left=0");
	/* A style on the tag wins over every sheet */
	CASE("body p.first", "text-indent: 2em; TEXT-ALIGN : Center ;; font-weight:bold", "bold=1 align=center indent=200 top=0 bottom=0 left=0");
	CASE("body div", "margin-left: 25%; height: 3em; margin-top: 18pt; background: url('a;b.png')", "top=150 left=600");
	CASE("body div", "margin: auto; text-indent: 5vw; font-size: 12cm", "");
	CASE("body div", "page-break-after: always; break-before: page; display: none", "show=none before=1 after=1");
#undef CASE
	if (bk_css_count(css) < 30 || bk_css_count(css) > 60) {
		fprintf(stderr, "check-css: FAIL %d rules kept\n", bk_css_count(css));
		failures++;
	}
	bk_css_free(css);
	bk_css_free(NULL);

	/* A damaged sheet: added, and every tag matched, with no fault */
	for (int k = 0; k < 15000; k++) {
		static const char bits[] = "{};:,.#>*@/\"'()![]-% \n\0";
		size_t n = sizeof(sheet) - 1, len = k % 4 ? n : rnd() % n;
		char *copy = malloc(len ? len : 1);
		bk_element path[16];
		char store[64];
		bk_style s = { 0 };
		int hits = (int)(rnd() % 8), depth;

		memcpy(copy, sheet, len);
		while (len && hits--)
			copy[rnd() % len] = rnd() % 3 ? bits[rnd() % (sizeof(bits) - 1)] : (char)rnd();
		css = bk_css_new();
		bk_css_add(css, copy, len);
		depth = path_of("html body div.poem p#colophon.big.a.b span.it", path, store);
		for (int d = 1; d <= depth; d++)
			bk_css_match(css, path, d, &s);
		{
			size_t from = len ? rnd() % len : 0, take = rnd() % 60;

			bk_css_inline(copy + from, take > len - from ? len - from : take, &s);
		}
		if (s.indent < 0 || s.indent > 300 || s.top < 0 || s.top > 400 || s.left < 0 || s.left > 600
		    || s.show > BK_SHOW_NONE || s.align > BK_ALIGN_JUSTIFY) {
			fprintf(stderr, "check-css: FAIL a style out of its bounds (copy %d)\n", k);
			failures++;
			k = 15000;
		}
		bk_css_free(css);
		free(copy);
	}
	if (failures) {
		fprintf(stderr, "check-css: %d failed\n", failures);
		return 1;
	}
	printf("check-css: PASS (%d tags, 15000 damaged sheets)\n", n_cases);
	return 0;
}
