/* SPDX-License-Identifier: MIT */
/* markup.c: tokens of XML and XHTML, entities, and bytes to UTF-8
 * (markup.h). */
#include "markup.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int is_space(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; }

/* A name's first byte: a letter, "_", ":" or any byte of a UTF-8 letter */
static int name_start(int c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == ':' || c >= 0x80;
}
static int name_byte(int c)
{
	return name_start(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

void bk_markup_start(bk_markup *m, const char *text, size_t n)
{
	m->at = text;
	m->end = text + n;
	m->raw_until = NULL;
	m->raw_until_n = 0;
	m->no_raw = 0;
}

/* Where `word` (`n` bytes) next is from `p`, or the end */
static const char *seek(const char *p, const char *end, const char *word, size_t n)
{
	for (; (size_t)(end - p) >= n; p++)
		if (*p == word[0] && memcmp(p, word, n) == 0)
			return p;
	return end;
}

static int same_name(const char *a, size_t n, const char *b, size_t b_n)
{
	if (n != b_n)
		return 0;
	for (size_t i = 0; i < n; i++)
		if (lower((unsigned char)a[i]) != lower((unsigned char)b[i]))
			return 0;
	return 1;
}

int bk_name_is(const char *name, size_t n, const char *want)
{
	const char *colon = memchr(name, ':', n);

	if (colon) {
		n -= (size_t)(colon + 1 - name);
		name = colon + 1;
	}
	return same_name(name, n, want, strlen(want));
}

const bk_attr *bk_attr_get(const bk_token *t, const char *want)
{
	for (int i = 0; i < t->n_attr; i++)
		if (bk_name_is(t->attr[i].name, t->attr[i].name_n, want))
			return &t->attr[i];
	return NULL;
}

/* The inside of a tag from `p` (after its name) to its ">": attributes,
 * with or without quotes, with or without a value. Returns past the ">". */
static const char *read_attrs(const char *p, const char *end, bk_token *t)
{
	for (;;) {
		bk_attr a = { 0 };

		while (p < end && (is_space((unsigned char)*p) || *p == '/')) {
			if (*p == '/' && p + 1 < end && p[1] == '>')
				t->closed = 1;
			p++;
		}
		if (p >= end)
			return end;
		if (*p == '>')
			return p + 1;
		a.name = p;
		while (p < end && !is_space((unsigned char)*p) && *p != '=' && *p != '>' && *p != '/')
			p++;
		a.name_n = (size_t)(p - a.name);
		while (p < end && is_space((unsigned char)*p))
			p++;
		if (p < end && *p == '=') {
			p++;
			while (p < end && is_space((unsigned char)*p))
				p++;
			if (p < end && (*p == '"' || *p == '\'')) {
				char quote = *p++;

				a.value = p;
				while (p < end && *p != quote)
					p++;
				a.value_n = (size_t)(p - a.value);
				if (p < end)
					p++;
			} else {
				a.value = p;
				while (p < end && !is_space((unsigned char)*p) && *p != '>')
					p++;
				a.value_n = (size_t)(p - a.value);
			}
		}
		if (a.name_n == 0) {
			/* A byte that is no name and no end, a stray "=": past it */
			if (p < end && *p != '>')
				p++;
			continue;
		}
		if (t->n_attr < BK_ATTRS_MOST)
			t->attr[t->n_attr++] = a;
	}
}

int bk_markup_next(bk_markup *m, bk_token *t)
{
	const char *p = m->at, *end = m->end;

	memset(t, 0, sizeof(*t));
	for (;;) {
		if (p >= end) {
			m->at = end;
			t->kind = BK_TOK_END;
			return 0;
		}
		/* A script's or a style's inside is text up to its own close */
		if (m->raw_until) {
			const char *q = p;

			for (;;) {
				q = seek(q, end, "</", 2);
				if (q == end || ((size_t)(end - q) >= 2 + m->raw_until_n
				    && same_name(q + 2, m->raw_until_n, m->raw_until, m->raw_until_n)))
					break;
				q += 2;
			}
			m->raw_until = NULL;
			if (q > p) {
				t->kind = BK_TOK_TEXT;
				t->raw = 1;
				t->text = p;
				t->text_n = (size_t)(q - p);
				m->at = q;
				return 1;
			}
			continue;
		}
		if (*p != '<') {
			const char *q = memchr(p, '<', (size_t)(end - p));

			if (!q)
				q = end;
			t->kind = BK_TOK_TEXT;
			t->text = p;
			t->text_n = (size_t)(q - p);
			m->at = q;
			return 1;
		}
		if (end - p >= 4 && memcmp(p, "<!--", 4) == 0) {
			p = seek(p + 4, end, "-->", 3);
			p = p == end ? end : p + 3;
			continue;
		}
		if (end - p >= 9 && memcmp(p, "<![CDATA[", 9) == 0) {
			const char *q = seek(p + 9, end, "]]>", 3);

			t->kind = BK_TOK_TEXT;
			t->raw = 1;
			t->text = p + 9;
			t->text_n = (size_t)(q - (p + 9));
			m->at = q == end ? end : q + 3;
			if (t->text_n == 0) {
				p = m->at;
				continue;
			}
			return 1;
		}
		if (end - p >= 2 && p[1] == '?') {
			p = seek(p + 2, end, "?>", 2);
			p = p == end ? end : p + 2;
			continue;
		}
		if (end - p >= 2 && p[1] == '!') {
			/* A doctype, with what it may hold in brackets */
			int depth = 0;

			for (p += 2; p < end; p++) {
				if (*p == '[')
					depth++;
				else if (*p == ']' && depth)
					depth--;
				else if (*p == '>' && !depth)
					break;
			}
			p = p < end ? p + 1 : end;
			continue;
		}
		if (end - p >= 3 && p[1] == '/' && name_start((unsigned char)p[2])) {
			t->kind = BK_TOK_CLOSE;
			t->name = p + 2;
			for (p += 2; p < end && name_byte((unsigned char)*p); p++)
				;
			t->name_n = (size_t)(p - t->name);
			p = memchr(p, '>', (size_t)(end - p));
			m->at = p ? p + 1 : end;
			return 1;
		}
		if (end - p >= 2 && name_start((unsigned char)p[1])) {
			t->kind = BK_TOK_OPEN;
			t->name = p + 1;
			for (p += 1; p < end && name_byte((unsigned char)*p); p++)
				;
			t->name_n = (size_t)(p - t->name);
			m->at = read_attrs(p, end, t);
			if (!m->no_raw && !t->closed && (bk_name_is(t->name, t->name_n, "script")
			    || bk_name_is(t->name, t->name_n, "style"))) {
				m->raw_until = t->name;
				m->raw_until_n = t->name_n;
			}
			return 1;
		}
		/* A "<" that starts nothing: it is text */
		t->kind = BK_TOK_TEXT;
		t->text = p;
		t->text_n = 1;
		m->at = p + 1;
		return 1;
	}
}

/* ---- Entities ---- */

int bk_utf8_put(unsigned long c, char *out)
{
	if (c == 0 || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
		c = 0xFFFD;
	if (c < 0x80) {
		out[0] = (char)c;
		return 1;
	}
	if (c < 0x800) {
		out[0] = (char)(0xC0 | c >> 6);
		out[1] = (char)(0x80 | (c & 0x3F));
		return 2;
	}
	if (c < 0x10000) {
		out[0] = (char)(0xE0 | c >> 12);
		out[1] = (char)(0x80 | (c >> 6 & 0x3F));
		out[2] = (char)(0x80 | (c & 0x3F));
		return 3;
	}
	out[0] = (char)(0xF0 | c >> 18);
	out[1] = (char)(0x80 | (c >> 12 & 0x3F));
	out[2] = (char)(0x80 | (c >> 6 & 0x3F));
	out[3] = (char)(0x80 | (c & 0x3F));
	return 4;
}

/* Windows-1252's 0x80 to 0x9F, which Latin-1 leaves to controls; a file
 * that says Latin-1 and a "&#150;" both mean these */
static const unsigned short cp1252[32] = {
	0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
	0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD,
	0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
	0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178 };

/* Windows-1251's 0x80 to 0xBF (0xC0 to 0xFF are U+0410 to U+044F in order):
 * the encoding of older Russian files, FictionBook's among them */
static const unsigned short cp1251[64] = {
	0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021,
	0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
	0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
	0xFFFD, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
	0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7,
	0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
	0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7,
	0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457 };

/* Whether a file's head names Windows-1251: an XML declaration's
 * encoding, or a page's charset */
static int names_1251(const unsigned char *p, size_t n)
{
	size_t most = n < 1024 ? n : 1024;

	for (size_t i = 0; i + 8 <= most; i++) {
		if (strncasecmp((const char *)p + i, "encoding", 8) != 0 && strncasecmp((const char *)p + i, "charset", 7) != 0)
			continue;
		for (size_t k = i + 7; k + 4 <= most && k < i + 40; k++)
			if (memcmp(p + k, "1251", 4) == 0)
				return 1;
	}
	return 0;
}

/* HTML 4's names. The first list is 160 to 255 in order. */
static const char latin1_names[] =
	"nbsp iexcl cent pound curren yen brvbar sect uml copy ordf laquo not shy reg macr "
	"deg plusmn sup2 sup3 acute micro para middot cedil sup1 ordm raquo frac14 frac12 "
	"frac34 iquest Agrave Aacute Acirc Atilde Auml Aring AElig Ccedil Egrave Eacute "
	"Ecirc Euml Igrave Iacute Icirc Iuml ETH Ntilde Ograve Oacute Ocirc Otilde Ouml "
	"times Oslash Ugrave Uacute Ucirc Uuml Yacute THORN szlig agrave aacute acirc "
	"atilde auml aring aelig ccedil egrave eacute ecirc euml igrave iacute icirc iuml "
	"eth ntilde ograve oacute ocirc otilde ouml divide oslash ugrave uacute ucirc uuml "
	"yacute thorn yuml ";
static const char greek_upper[] =
	"Alpha Beta Gamma Delta Epsilon Zeta Eta Theta Iota Kappa Lambda Mu Nu Xi Omicron "
	"Pi Rho - Sigma Tau Upsilon Phi Chi Psi Omega ";      /* from 913 */
static const char greek_lower[] =
	"alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi omicron "
	"pi rho sigmaf sigma tau upsilon phi chi psi omega "; /* from 945 */
static const struct { const char *name; unsigned short code; } others[] = {
	{ "quot", 34 }, { "amp", 38 }, { "apos", 39 }, { "lt", 60 }, { "gt", 62 },
	{ "OElig", 338 }, { "oelig", 339 }, { "Scaron", 352 }, { "scaron", 353 },
	{ "Yuml", 376 }, { "fnof", 402 }, { "circ", 710 }, { "tilde", 732 },
	{ "thetasym", 977 }, { "upsih", 978 }, { "piv", 982 },
	{ "ensp", 8194 }, { "emsp", 8195 }, { "thinsp", 8201 }, { "zwnj", 8204 },
	{ "zwj", 8205 }, { "lrm", 8206 }, { "rlm", 8207 }, { "ndash", 8211 },
	{ "mdash", 8212 }, { "lsquo", 8216 }, { "rsquo", 8217 }, { "sbquo", 8218 },
	{ "ldquo", 8220 }, { "rdquo", 8221 }, { "bdquo", 8222 }, { "dagger", 8224 },
	{ "Dagger", 8225 }, { "bull", 8226 }, { "hellip", 8230 }, { "permil", 8240 },
	{ "prime", 8242 }, { "Prime", 8243 }, { "lsaquo", 8249 }, { "rsaquo", 8250 },
	{ "oline", 8254 }, { "frasl", 8260 }, { "euro", 8364 }, { "trade", 8482 },
	{ "larr", 8592 }, { "uarr", 8593 }, { "rarr", 8594 }, { "darr", 8595 },
	{ "harr", 8596 }, { "minus", 8722 }, { "lowast", 8727 }, { "radic", 8730 },
	{ "infin", 8734 }, { "asymp", 8776 }, { "ne", 8800 }, { "equiv", 8801 },
	{ "le", 8804 }, { "ge", 8805 }, { "loz", 9674 }, { "spades", 9824 },
	{ "clubs", 9827 }, { "hearts", 9829 }, { "diams", 9830 },
};

/* The place of `name` in a list of names with a space after each; -1 */
static int in_list(const char *list, const char *name, size_t n)
{
	int at = 0;

	for (const char *p = list; *p; at++) {
		const char *q = strchr(p, ' ');

		if ((size_t)(q - p) == n && memcmp(p, name, n) == 0)
			return at;
		p = q + 1;
	}
	return -1;
}

/* The character an entity's name is (case matters); 0 for none */
static unsigned long named(const char *name, size_t n)
{
	int at;

	for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++)
		if (strlen(others[i].name) == n && memcmp(others[i].name, name, n) == 0)
			return others[i].code;
	if ((at = in_list(latin1_names, name, n)) >= 0)
		return 160ul + (unsigned long)at;
	if (n == 1 && name[0] == '-')
		return 0;
	if ((at = in_list(greek_upper, name, n)) >= 0)
		return 913ul + (unsigned long)at;
	if ((at = in_list(greek_lower, name, n)) >= 0)
		return 945ul + (unsigned long)at;
	return 0;
}

/* The entity at `p` (which is "&"): its character in *c and how many bytes
 * it took; 0 where this is no entity the reader knows */
static size_t entity(const char *p, size_t n, unsigned long *c)
{
	size_t i = 1;

	if (n >= 3 && p[1] == '#') {
		unsigned long v = 0;
		int hex = p[2] == 'x' || p[2] == 'X', digits = 0;

		for (i = hex ? 3 : 2; i < n && digits < 8; i++, digits++) {
			int d = (unsigned char)p[i];

			if (d >= '0' && d <= '9') d -= '0';
			else if (hex && lower(d) >= 'a' && lower(d) <= 'f') d = lower(d) - 'a' + 10;
			else break;
			v = v * (hex ? 16 : 10) + (unsigned long)d;
		}
		if (!digits || i >= n || p[i] != ';')
			return 0;
		*c = v >= 0x80 && v <= 0x9F ? cp1252[v - 0x80] : v;
		return i + 1;
	}
	while (i < n && i < 12 && ((p[i] >= 'a' && p[i] <= 'z') || (p[i] >= 'A' && p[i] <= 'Z')
	       || (p[i] >= '0' && p[i] <= '9')))
		i++;
	if (i < 2 || i >= n || p[i] != ';' || !(*c = named(p + 1, i - 1)))
		return 0;
	return i + 1;
}

size_t bk_markup_decode(const char *text, size_t n, int raw, int fold, char *out)
{
	size_t w = 0;
	int space = 0;

	for (size_t i = 0; i < n;) {
		unsigned char ch = (unsigned char)text[i];
		unsigned long c;
		size_t took;

		if (fold && is_space(ch)) {
			space = 1;
			i++;
			continue;
		}
		if (space) {
			out[w++] = ' ';
			space = 0;
		}
		if (ch == '&' && !raw && (took = entity(text + i, n - i, &c)) != 0) {
			/* The shortest entity, "&lt;", is four bytes and one out;
			 * none is shorter than what it becomes. A line end written
			 * as "&#10;" folds as one typed does. */
			if (fold && c < 0x80 && is_space((int)c))
				out[w++] = ' ';
			else
				w += (size_t)bk_utf8_put(c, out + w);
			i += took;
			continue;
		}
		out[w++] = (char)(ch ? ch : ' ');
		i++;
	}
	if (fold) {
		/* Spaces that entities made, beside ones that were typed */
		size_t k = 0;

		for (size_t i = 0; i < w; i++)
			if (out[i] != ' ' || !k || out[k - 1] != ' ')
				out[k++] = out[i];
		w = k;
	}
	if (space && !(w && out[w - 1] == ' '))
		out[w++] = ' ';
	out[w] = 0;
	return w;
}

char *bk_markup_copy(const char *text, size_t n)
{
	char *out = malloc(n + 1);
	size_t w, from = 0;

	if (!out)
		return NULL;
	w = bk_markup_decode(text, n, 0, 1, out);
	while (w && out[w - 1] == ' ')
		out[--w] = 0;
	while (out[from] == ' ')
		from++;
	memmove(out, out + from, w - from + 1);
	return out;
}

/* ---- Bytes to UTF-8 ---- */

/* How long the UTF-8 sequence at `p` is, 0 where it is not one */
static int utf8_len(const unsigned char *p, size_t n)
{
	int len;
	unsigned long c;

	if (p[0] < 0x80) return 1;
	if (p[0] >= 0xC2 && p[0] <= 0xDF) len = 2;
	else if (p[0] >= 0xE0 && p[0] <= 0xEF) len = 3;
	else if (p[0] >= 0xF0 && p[0] <= 0xF4) len = 4;
	else return 0;
	if ((size_t)len > n)
		return 0;
	c = p[0] & (0xFF >> (len + 1));
	for (int i = 1; i < len; i++) {
		if ((p[i] & 0xC0) != 0x80)
			return 0;
		c = c << 6 | (p[i] & 0x3F);
	}
	if ((len == 3 && c < 0x800) || (len == 4 && (c < 0x10000 || c > 0x10FFFF))
	    || (c >= 0xD800 && c <= 0xDFFF))
		return 0;
	return len;
}

char *bk_to_utf8(const void *bytes, size_t n, size_t *out_n)
{
	const unsigned char *p = bytes;
	char *out;
	size_t w = 0;

	if (out_n)
		*out_n = 0;
	if (n >= 2 && ((p[0] == 0xFF && p[1] == 0xFE) || (p[0] == 0xFE && p[1] == 0xFF))) {
		int big = p[0] == 0xFE;

		/* A UTF-16 unit is three bytes of UTF-8 at most */
		out = malloc(n / 2 * 3 + 4);
		if (!out)
			return NULL;
		for (size_t i = 2; i + 1 < n; i += 2) {
			unsigned long c = big ? (unsigned long)p[i] << 8 | p[i + 1]
			                      : (unsigned long)p[i + 1] << 8 | p[i];

			if (c >= 0xD800 && c <= 0xDBFF && i + 3 < n) {
				unsigned long d = big ? (unsigned long)p[i + 2] << 8 | p[i + 3]
				                      : (unsigned long)p[i + 3] << 8 | p[i + 2];

				if (d >= 0xDC00 && d <= 0xDFFF) {
					c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00);
					i += 2;
				}
			}
			w += (size_t)bk_utf8_put(c, out + w);
		}
	} else {
		int is_utf8 = 1;

		if (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) {
			p += 3;
			n -= 3;
		}
		for (size_t i = 0; i < n && is_utf8;) {
			int len = utf8_len(p + i, n - i);

			if (!len)
				is_utf8 = 0;
			i += (size_t)len;
		}
		/* A byte of Windows-1252, or of Windows-1251, is three bytes of UTF-8 at most */
		out = malloc(is_utf8 ? n + 1 : n * 3 + 1);
		if (!out)
			return NULL;
		if (is_utf8) {
			memcpy(out, p, n);
			w = n;
		} else if (names_1251(p, n)) {
			/* Every byte by its table, and none taken for UTF-8: in a
			 * Russian text a capital before a closing quote is two bytes
			 * that would pass for one letter of UTF-8 */
			for (size_t i = 0; i < n; i++) {
				unsigned long c = p[i] < 0x80 ? p[i] : p[i] >= 0xC0 ? 0x0410ul + (p[i] - 0xC0) : cp1251[p[i] - 0x80];

				w += (size_t)bk_utf8_put(c ? c : ' ', out + w);
			}
		} else {
			for (size_t i = 0; i < n; i++) {
				int len = utf8_len(p + i, n - i);

				if (len > 1) {
					/* A file may be UTF-8 but for a few wrong bytes */
					memcpy(out + w, p + i, (size_t)len);
					w += (size_t)len;
					i += (size_t)len - 1;
				} else {
					unsigned long c = p[i] >= 0x80 && p[i] <= 0x9F ? cp1252[p[i] - 0x80] : p[i];

					w += (size_t)bk_utf8_put(c ? c : ' ', out + w);
				}
			}
		}
	}
	/* A 0 inside would end every string early */
	for (size_t i = 0; i < w; i++)
		if (!out[i])
			out[i] = ' ';
	out[w] = 0;
	if (out_n)
		*out_n = w;
	return out;
}
