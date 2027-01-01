/* SPDX-License-Identifier: MIT */
/* css.c: a book's style sheets, as far as a reader follows them (css.h). */
#include "css.h"

#include <stdlib.h>
#include <string.h>

#define RULES_MOST 6000
#define PARTS_MOST 6        /* "a b c d e f": tags one inside another */
#define CLASSES_MOST 3
#define MATCHES_MOST 96

typedef struct {
	const char *tag, *id, *cls[CLASSES_MOST];   /* into the rule's own text */
	unsigned short tag_n, id_n, cls_n[CLASSES_MOST];
	unsigned char n_cls;
} part;

typedef struct {
	part parts[PARTS_MOST];     /* the last is the tag the rule is about */
	unsigned char n_parts;
	unsigned weight;            /* ids, classes, tags: CSS's specificity */
	char *text;                 /* the selector's own copy */
	bk_style style;
} rule;

struct bk_css {
	rule *rules;
	int count, room;
};

static int is_space(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; }
static int is_name(int c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c >= 0x80;
}

void bk_style_lay(bk_style *s, const bk_style *o)
{
	if (o->set & BK_SET_SHOW) s->show = o->show;
	if (o->set & BK_SET_ITALIC) s->italic = o->italic;
	if (o->set & BK_SET_BOLD) s->bold = o->bold;
	if (o->set & BK_SET_ALIGN) s->align = o->align;
	if (o->set & BK_SET_INDENT) s->indent = o->indent;
	if (o->set & BK_SET_TOP) s->top = o->top;
	if (o->set & BK_SET_BOTTOM) s->bottom = o->bottom;
	if (o->set & BK_SET_LEFT) s->left = o->left;
	if (o->set & BK_SET_BREAK_BEFORE) s->break_before = o->break_before;
	if (o->set & BK_SET_BREAK_AFTER) s->break_after = o->break_after;
	if (o->set & BK_SET_CAPS) s->small_caps = o->small_caps;
	if (o->set & BK_SET_LINE) s->line = o->line;
	if (o->set & BK_SET_UPPER) s->upper = o->upper;
	if (o->set & BK_SET_PRE) s->pre = o->pre;
	if (o->set & BK_SET_MONO) s->mono = o->mono;
	if (o->set & BK_SET_RAISE) s->raise = o->raise;
	if (o->set & BK_SET_SIZE) s->size = o->size;
	s->set |= o->set;
}

/* ---- Declarations: "name: value; name: value" ---- */

/* Whether the value has `word` as a whole word */
static int has(const char *v, const char *word)
{
	size_t n = strlen(word);

	for (const char *p = v; (p = strstr(p, word)) != NULL; p += n)
		if ((p == v || !is_name((unsigned char)p[-1])) && !is_name((unsigned char)p[n]))
			return 1;
	return 0;
}

/* A length at `*p` in hundredths of an em, and `*p` past it; false where
 * there is none. `percent` is what one percent is worth, in the same. */
static int length(const char **p, int percent, long *out)
{
	const char *s = *p;
	double v = 0, scale = 1;
	int neg = 0, digits = 0;

	while (is_space((unsigned char)*s))
		s++;
	if (*s == '-' || *s == '+')
		neg = *s++ == '-';
	for (; *s >= '0' && *s <= '9'; s++, digits++)
		if (v < 1e7)
			v = v * 10 + (*s - '0');
	if (*s == '.')
		for (s++; *s >= '0' && *s <= '9'; s++, digits++)
			if (scale < 1e6) {
				scale *= 10;
				v = v * 10 + (*s - '0');
			}
	if (!digits)
		return 0;
	v /= scale;
	if (s[0] == 'e' && s[1] == 'm') { v *= 100; s += 2; }
	else if (s[0] == 'r' && s[1] == 'e' && s[2] == 'm') { v *= 100; s += 3; }
	else if (s[0] == 'e' && s[1] == 'x') { v *= 50; s += 2; }
	else if (s[0] == 'c' && s[1] == 'h') { v *= 50; s += 2; }
	else if (s[0] == 'p' && s[1] == 'x') { v *= 100.0 / 16; s += 2; }
	else if (s[0] == 'p' && s[1] == 't') { v *= 100.0 / 12; s += 2; }
	else if (s[0] == '%') { v *= percent; s += 1; }
	else if (v != 0) {
		/* Another unit (cm, vw): a length the reader does not measure */
		while (is_name((unsigned char)*s))
			s++;
		*p = s;
		return 0;
	}
	if (v > 100000)
		v = 100000;
	*out = neg ? -(long)v : (long)v;
	*p = s;
	return 1;
}

static short held(long v, long most)
{
	return (short)(v < 0 ? 0 : v > most ? most : v);
}

/* One declaration, its name and value in lower case with a 0 after each */
static void declare(const char *name, const char *v, bk_style *s)
{
	const char *p = v;
	long len;

	if (strcmp(name, "display") == 0) {
		s->set |= BK_SET_SHOW;
		s->show = has(v, "none") ? BK_SHOW_NONE
		        : has(v, "inline") || has(v, "inline-block") || has(v, "ruby") || has(v, "contents")
		          ? BK_SHOW_INLINE : BK_SHOW_BLOCK;
	} else if (strcmp(name, "visibility") == 0) {
		if (has(v, "hidden") || has(v, "collapse")) {
			s->set |= BK_SET_SHOW;
			s->show = BK_SHOW_NONE;
		}
	} else if (strcmp(name, "font-style") == 0) {
		s->set |= BK_SET_ITALIC;
		s->italic = has(v, "italic") || has(v, "oblique");
	} else if (strcmp(name, "font-weight") == 0) {
		s->set |= BK_SET_BOLD;
		s->bold = has(v, "bold") || has(v, "bolder") || (v[0] >= '6' && v[0] <= '9' && v[1] == '0');
	} else if (strcmp(name, "font-variant") == 0 || strcmp(name, "font-variant-caps") == 0) {
		s->set |= BK_SET_CAPS;
		s->small_caps = has(v, "small-caps") || has(v, "all-small-caps");
	} else if (strcmp(name, "font-family") == 0) {
		if (has(v, "monospace") || strstr(v, "courier") || strstr(v, "mono")) {
			s->set |= BK_SET_MONO;
			s->mono = 1;
		}
	} else if (strcmp(name, "font-size") == 0) {
		int size = 0, known = 1;

		if (has(v, "smaller") || has(v, "small") || has(v, "x-small") || has(v, "xx-small")) size = -1;
		else if (has(v, "larger") || has(v, "large") || has(v, "x-large") || has(v, "xx-large")) size = 1;
		else if (has(v, "medium")) size = 0;
		else if (length(&p, 1, &len)) size = len < 90 ? -1 : len > 115 ? 1 : 0;
		else known = 0;
		if (known) {
			s->set |= BK_SET_SIZE;
			s->size = (signed char)size;
		}
	} else if (strcmp(name, "text-align") == 0) {
		s->set |= BK_SET_ALIGN;
		s->align = has(v, "center") ? BK_ALIGN_CENTER : has(v, "right") || has(v, "end") ? BK_ALIGN_END
		         : has(v, "justify") ? BK_ALIGN_JUSTIFY : BK_ALIGN_START;
	} else if (strcmp(name, "text-indent") == 0) {
		if (length(&p, 30, &len)) {
			s->set |= BK_SET_INDENT;
			s->indent = held(len, 300);
		}
	} else if (strcmp(name, "margin-top") == 0 || strcmp(name, "margin-bottom") == 0
	           || strcmp(name, "margin-left") == 0) {
		int left = name[7] == 'l';

		if (length(&p, left ? 25 : 0, &len)) {
			s->set |= left ? BK_SET_LEFT : name[7] == 't' ? BK_SET_TOP : BK_SET_BOTTOM;
			*(left ? &s->left : name[7] == 't' ? &s->top : &s->bottom) = held(len, left ? 600 : 400);
		}
	} else if (strcmp(name, "margin") == 0) {
		/* One to four lengths: all; top and bottom, sides; top, sides,
		 * bottom; top, right, bottom, left. "auto" is none. */
		long side[4] = { 0, 0, 0, 0 };
		int n = 0, ok[4] = { 0, 0, 0, 0 };

		while (n < 4) {
			while (is_space((unsigned char)*p))
				p++;
			if (!*p)
				break;
			ok[n] = length(&p, n == 0 || n == 2 ? 0 : 25, &side[n]);
			if (!ok[n])
				while (*p && !is_space((unsigned char)*p))
					p++;
			n++;
		}
		if (n >= 1 && ok[0]) { s->set |= BK_SET_TOP; s->top = held(side[0], 400); }
		if (n >= 1 && ok[n >= 3 ? 2 : 0]) { s->set |= BK_SET_BOTTOM; s->bottom = held(side[n >= 3 ? 2 : 0], 400); }
		if (n >= 1 && ok[n == 4 ? 3 : n >= 2 ? 1 : 0]) {
			s->set |= BK_SET_LEFT;
			/* A lone number is all four sides, and its percent was worth 0 */
			s->left = held(side[n == 4 ? 3 : n >= 2 ? 1 : 0], 600);
		}
	} else if (strcmp(name, "page-break-before") == 0 || strcmp(name, "break-before") == 0
	           || strcmp(name, "page-break-after") == 0 || strcmp(name, "break-after") == 0) {
		int after = strstr(name, "after") != NULL;
		int on = has(v, "always") || has(v, "page") || has(v, "left") || has(v, "right") || has(v, "recto") || has(v, "verso");

		s->set |= after ? BK_SET_BREAK_AFTER : BK_SET_BREAK_BEFORE;
		*(after ? &s->break_after : &s->break_before) = (unsigned char)on;
	} else if (strcmp(name, "text-decoration") == 0 || strcmp(name, "text-decoration-line") == 0) {
		s->set |= BK_SET_LINE;
		s->line = has(v, "underline") ? BK_LINE_UNDER : has(v, "line-through") ? BK_LINE_THROUGH : BK_LINE_NONE;
	} else if (strcmp(name, "text-transform") == 0) {
		s->set |= BK_SET_UPPER;
		s->upper = has(v, "uppercase");
	} else if (strcmp(name, "white-space") == 0) {
		s->set |= BK_SET_PRE;
		s->pre = has(v, "pre") || has(v, "pre-wrap") || has(v, "pre-line");
	} else if (strcmp(name, "vertical-align") == 0) {
		s->set |= BK_SET_RAISE;
		s->raise = has(v, "super") ? BK_RAISE_SUPER : has(v, "sub") ? BK_RAISE_SUB : BK_RAISE_NONE;
	}
}

/* The declarations of `text`, each one laid into `s` */
static void declarations(const char *text, size_t n, bk_style *s)
{
	char name[40], value[160];
	size_t i = 0;

	while (i < n) {
		size_t k = 0, v = 0;
		char quote = 0;

		while (i < n && (is_space((unsigned char)text[i]) || text[i] == ';'))
			i++;
		for (; i < n && text[i] != ':' && text[i] != ';'; i++)
			if (k < sizeof(name) - 1 && !is_space((unsigned char)text[i]))
				name[k++] = (char)lower((unsigned char)text[i]);
		name[k] = 0;
		if (i >= n || text[i] == ';')
			continue;
		/* The value to its ";", one inside quotes or brackets not counted */
		for (i++; i < n && (quote || text[i] != ';'); i++) {
			if (quote) {
				if (text[i] == quote)
					quote = 0;
			} else if (text[i] == '"' || text[i] == '\'') {
				quote = text[i];
			}
			/* No space before the value: "font-weight: 700" starts at 7 */
			if (v < sizeof(value) - 1 && (v || !is_space((unsigned char)text[i])))
				value[v++] = (char)lower((unsigned char)text[i]);
		}
		value[v] = 0;
		if (k)
			declare(name, value, s);
	}
}

void bk_css_inline(const char *text, size_t n, bk_style *style)
{
	bk_style s = { 0 };

	declarations(text, n, &s);
	bk_style_lay(style, &s);
}

/* ---- Selectors ---- */

/* One selector (no comma in it) into a rule's parts; false for one the
 * reader cannot place, which the rule is then not kept for. `text` is the
 * rule's own copy, which the parts point into. */
static int selector(rule *r, char *text)
{
	char *p = text;

	r->n_parts = 0;
	r->weight = 0;
	for (;;) {
		part *pt;

		while (is_space((unsigned char)*p) || *p == '>')
			p++;
		if (!*p)
			break;
		if (r->n_parts == PARTS_MOST)
			return 0;
		pt = &r->parts[r->n_parts];
		memset(pt, 0, sizeof(*pt));
		if (*p == '*') {
			p++;
		} else if (is_name((unsigned char)*p)) {
			pt->tag = p;
			while (is_name((unsigned char)*p) || *p == '|')
				p++;
			pt->tag_n = (unsigned short)(p - pt->tag);
			r->weight += 1;
		}
		while (*p == '.' || *p == '#') {
			char kind = *p++;
			const char *name = p;

			while (is_name((unsigned char)*p))
				p++;
			if (p == name)
				return 0;
			if (kind == '#') {
				pt->id = name;
				pt->id_n = (unsigned short)(p - name);
				r->weight += 10000;
			} else if (pt->n_cls < CLASSES_MOST) {
				pt->cls[pt->n_cls] = name;
				pt->cls_n[pt->n_cls++] = (unsigned short)(p - name);
				r->weight += 100;
			} else {
				return 0;
			}
		}
		/* Anything else here (":first-child", "[lang]", "+", "~") is a
		 * selector the reader does not place */
		if (*p && !is_space((unsigned char)*p) && *p != '>')
			return 0;
		if (!pt->tag && !pt->id && !pt->n_cls && p[-1] != '*')
			return 0;
		r->n_parts++;
	}
	return r->n_parts > 0;
}

static int same_tag(const char *a, size_t a_n, const char *b, size_t b_n)
{
	const char *colon = memchr(b, ':', b_n);

	/* A tag with a prefix ("svg:image") is its own name */
	if (colon) {
		b_n -= (size_t)(colon + 1 - b);
		b = colon + 1;
	}
	if (a_n != b_n)
		return 0;
	for (size_t i = 0; i < a_n; i++)
		if (lower((unsigned char)a[i]) != lower((unsigned char)b[i]))
			return 0;
	return 1;
}

static int part_fits(const part *pt, const bk_element *e)
{
	if (pt->tag && !same_tag(pt->tag, pt->tag_n, e->tag, e->tag_n))
		return 0;
	if (pt->id && (pt->id_n != e->id_n || memcmp(pt->id, e->id, e->id_n) != 0))
		return 0;
	for (int c = 0; c < pt->n_cls; c++) {
		size_t i = 0;
		int found = 0;

		while (i < e->classes_n && !found) {
			size_t from;

			while (i < e->classes_n && is_space((unsigned char)e->classes[i]))
				i++;
			from = i;
			while (i < e->classes_n && !is_space((unsigned char)e->classes[i]))
				i++;
			found = i - from == pt->cls_n[c] && memcmp(e->classes + from, pt->cls[c], i - from) == 0;
		}
		if (!found)
			return 0;
	}
	return 1;
}

void bk_css_match(const bk_css *css, const bk_element *path, int depth, bk_style *style)
{
	const rule *hit[MATCHES_MOST];
	int n = 0;

	if (!css || depth < 1)
		return;
	for (int i = 0; i < css->count; i++) {
		const rule *r = &css->rules[i];
		int at = depth - 1, p = r->n_parts - 1;

		if (!part_fits(&r->parts[p], &path[at]))
			continue;
		/* Each part before it, in some tag around, the nearest first */
		for (p--, at--; p >= 0 && at >= 0; at--)
			if (part_fits(&r->parts[p], &path[at]))
				p--;
		if (p >= 0)
			continue;
		/* Kept in order: lighter first, and earlier first among equals.
		 * With no room left, the lightest goes. */
		if (n == MATCHES_MOST) {
			if (r->weight < hit[0]->weight)
				continue;
			memmove(hit, hit + 1, (size_t)(--n) * sizeof(hit[0]));
		}
		at = n++;
		while (at > 0 && hit[at - 1]->weight > r->weight) {
			hit[at] = hit[at - 1];
			at--;
		}
		hit[at] = r;
	}
	for (int i = 0; i < n; i++)
		bk_style_lay(style, &hit[i]->style);
}

/* ---- A sheet ---- */

bk_css *bk_css_new(void)
{
	return calloc(1, sizeof(bk_css));
}

void bk_css_free(bk_css *css)
{
	if (!css)
		return;
	for (int i = 0; i < css->count; i++)
		free(css->rules[i].text);
	free(css->rules);
	free(css);
}

int bk_css_count(const bk_css *css)
{
	return css ? css->count : 0;
}

/* Keep one selector with its style; false with no memory */
static int keep(bk_css *css, const char *sel, size_t n, const bk_style *style)
{
	rule r = { 0 };

	while (n && is_space((unsigned char)sel[0])) { sel++; n--; }
	while (n && is_space((unsigned char)sel[n - 1])) n--;
	if (!n || n > 400 || !style->set || css->count >= RULES_MOST)
		return 1;
	if (css->count == css->room) {
		int room = css->room ? css->room * 2 : 64;
		rule *more = realloc(css->rules, (size_t)room * sizeof(*more));

		if (!more)
			return 0;
		css->rules = more;
		css->room = room;
	}
	r.text = malloc(n + 1);
	if (!r.text)
		return 0;
	memcpy(r.text, sel, n);
	r.text[n] = 0;
	r.style = *style;
	if (!selector(&r, r.text)) {
		free(r.text);
		return 1;
	}
	css->rules[css->count++] = r;
	return 1;
}

int bk_css_add(bk_css *css, const char *text, size_t n)
{
	size_t i = 0;

	if (!css)
		return 0;
	while (i < n) {
		size_t from, open, close;
		bk_style style = { 0 };

		/* Comments, and what an HTML page hides its sheet in */
		while (i < n && (is_space((unsigned char)text[i]) || text[i] == ';' || text[i] == '}'))
			i++;
		if (n - i >= 2 && text[i] == '/' && text[i + 1] == '*') {
			for (i += 2; i < n && !(n - i >= 2 && text[i] == '*' && text[i + 1] == '/'); i++)
				;
			i = n - i >= 2 ? i + 2 : n;
			continue;
		}
		if (n - i >= 4 && memcmp(text + i, "<!--", 4) == 0) { i += 4; continue; }
		if (n - i >= 3 && memcmp(text + i, "-->", 3) == 0) { i += 3; continue; }
		if (i >= n)
			break;
		from = i;
		while (i < n && text[i] != '{' && text[i] != ';')
			i++;
		if (i >= n)
			break;
		if (text[i] == ';') {       /* "@import x;", "@charset x;" */
			i++;
			continue;
		}
		open = i;
		if (text[from] == '@') {
			/* @media, @font-face, @page: all of it, with what is inside */
			int depth = 0;

			for (; i < n; i++) {
				if (text[i] == '{') depth++;
				else if (text[i] == '}' && --depth == 0) break;
			}
			i = i < n ? i + 1 : n;
			continue;
		}
		for (i++; i < n && text[i] != '}'; i++)
			;
		close = i;
		i = i < n ? i + 1 : n;
		declarations(text + open + 1, close - open - 1, &style);
		/* Each selector between commas is a rule of its own */
		for (size_t s = from; s < open;) {
			size_t e = s;

			while (e < open && text[e] != ',')
				e++;
			/* A comment inside a selector list is rare: such a rule is left */
			if (!memchr(text + s, '/', e - s) && !keep(css, text + s, e - s, &style))
				return 0;
			s = e + 1;
		}
	}
	return 1;
}
