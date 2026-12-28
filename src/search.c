/* SPDX-License-Identifier: GPL-3.0-only */
/* Search Games' matching. See src/search.h. */
#include "search.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define SR_TEXT 512

/* The letter each accented Latin one is, its accents off, a row of 32 for each
 * block of the two ranges a title is written in: Western and Central Europe's,
 * the long vowels of romanized Japanese, and Vietnamese. ' ' for one that is
 * no single letter, or no letter: two_letters has those that are two, and the
 * rest stay as they are. */
static const char LATIN[] =                 /* U+00C0 to U+023F */
	"aaaaaa ceeeeiiiidnooooo ouuuuy  "  /* U+00C0 */
	"aaaaaa ceeeeiiiidnooooo ouuuuy y"  /* U+00E0 */
	"aaaaaaccccccccddddeeeeeeeeeegggg"  /* U+0100 */
	"gggghhhhiiiiiiiiii  jjkkkllllll "  /* U+0120 */
	" llnnnnnnnnnoooooo  rrrrrrssssss"  /* U+0140 */
	"ssttttttuuuuuuuuuuuuwwyyyzzzzzzs"  /* U+0160 */
	"bb    o  dd     e f    i       o"  /* U+0180 */
	"oo             uu    zz         "  /* U+01A0 */
	"             aaiioouuuuuuuuuu aa"  /* U+01C0 */
	"aa  ggggkkoooo  j   gg  nnaa  oo"  /* U+01E0 */
	"aaaaeeeeiiiioooorrrruuuusstt  hh"  /* U+0200 */
	"      aaeeooooooooyy   j  a     "; /* U+0220 */
static const char LATIN_MORE[] =            /* U+1E00 to U+1EFF */
	"aabbbbbbccddddddddddeeeeeeeeeeff"  /* U+1E00 */
	"gghhhhhhhhhhiiiikkkkkkllllllllmm"  /* U+1E20 */
	"mmmmnnnnnnnnoooooooopppprrrrrrrr"  /* U+1E40 */
	"ssssssssssttttttttuuuuuuuuuuvvvv"  /* U+1E60 */
	"wwwwwwwwwwxxxxyyzzzzzzhtwy s    "  /* U+1E80 */
	"aaaaaaaaaaaaaaaaaaaaaaaaeeeeeeee"  /* U+1EA0 */
	"eeeeeeeeiiiioooooooooooooooooooo"  /* U+1EC0 */
	"oooouuuuuuuuuuuuuuyyyyyyyy      "; /* U+1EE0 */
_Static_assert(sizeof LATIN == 0x240 - 0xC0 + 1 && sizeof LATIN_MORE == 0x100 + 1, "a row of 32 each");

/* The letters written as two on a keyboard without them; NULL for the others */
static const char *two_letters(unsigned c)
{
	switch (c) {
	case 0x00C6: case 0x00E6: case 0x01FC: case 0x01FD: return "ae";
	case 0x0152: case 0x0153: return "oe";
	case 0x0132: case 0x0133: return "ij";
	case 0x00DF: case 0x1E9E: return "ss";
	case 0x00DE: case 0x00FE: return "th";
	default: return NULL;
	}
}

/* Marks with no width of their own: an accent written after its letter, as a
 * Mac names files, and the joiners and soft hyphens inside a word */
static bool no_width(unsigned c)
{
	return (c >= 0x0300 && c <= 0x036F) || c == 0x00AD || (c >= 0x200B && c <= 0x200D) ||
	       c == 0x2060 || c == 0xFEFF;
}

/* Signs and spaces past ASCII, between words as ASCII's are: Latin-1's, the
 * curly quotes and dashes, the trademark's, the full-width ones, and Japanese's
 * own but the three of them that are read as part of a word. Asked of what
 * `letters` has no letter for */
static bool between(unsigned c)
{
	return (c >= 0x0080 && c <= 0x00BF) || c == 0x00D7 || c == 0x00F7 ||
	       (c >= 0x2000 && c <= 0x206F) || (c >= 0x2100 && c <= 0x214F) ||
	       (c >= 0x3000 && c <= 0x303F && !(c >= 0x3005 && c <= 0x3007)) || c == 0x30FB ||
	       (c >= 0xFF01 && c <= 0xFF65);
}

/* The character at `s` and its bytes; a byte that starts none is itself, 0 */
static size_t next_char(const char *s, unsigned *c)
{
	const unsigned char *u = (const unsigned char *)s;
	size_t len = u[0] < 0x80 ? 1 : u[0] >= 0xF0 ? 4 : u[0] >= 0xE0 ? 3 : u[0] >= 0xC2 ? 2 : 0, i;

	*c = len == 1 ? u[0] : len ? u[0] & (0x7Fu >> len) : 0;
	for (i = 1; i < len; i++) {
		if ((u[i] & 0xC0) != 0x80) { *c = 0; return 1; }
		*c = *c << 6 | (u[i] & 0x3F);
	}
	return len ? len : 1;
}

/* What `c` is in a folded text, up to two letters in `x`; "" for a separator */
static void letters(unsigned c, char x[3])
{
	const char *two = two_letters(c);

	x[0] = x[1] = x[2] = '\0';
	if (two) { x[0] = two[0]; x[1] = two[1]; return; }
	/* Full-width letters and digits, as Japanese titles write FF7 */
	if (c >= 0xFF01 && c <= 0xFF5E) c -= 0xFF01 - '!';
	if (c >= 'A' && c <= 'Z') x[0] = (char)(c - 'A' + 'a');
	else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) x[0] = (char)c;
	else if (c == 0x00AA) x[0] = 'a';
	else if (c == 0x00BA) x[0] = 'o';
	else if (c == 0x00B9) x[0] = '1';
	else if (c == 0x00B2 || c == 0x00B3) x[0] = (char)('2' + (c - 0x00B2));
	else if (c >= 0xC0 && c < 0x240 && LATIN[c - 0xC0] != ' ') x[0] = LATIN[c - 0xC0];
	else if (c >= 0x1E00 && c < 0x1F00 && LATIN_MORE[c - 0x1E00] != ' ') x[0] = LATIN_MORE[c - 0x1E00];
}

void sr_fold(const char *in, char *out, size_t n)
{
	size_t o = 0;
	bool space = true;     /* nothing yet, so a leading separator is dropped */

	if (!n) return;
	while (*in && o + 1 < n) {
		unsigned c;
		const char *from = in;
		size_t len = next_char(in, &c);
		char x[3];

		in += len;
		if (no_width(c)) continue;
		letters(c, x);
		if (x[0]) {
			from = x;
			len = x[1] ? 2 : 1;
		} else if ((c && c < 0x80) || between(c)) {
			if (!space) out[o++] = ' ';
			space = true;
			continue;
		}
		/* else another script's letter: kept as it is, byte for byte, so a
		 * Japanese title still finds itself */
		if (o + len >= n) break;
		memcpy(out + o, from, len);
		o += len;
		space = false;
	}
	if (o && out[o - 1] == ' ') o--;
	out[o] = '\0';
}

/* Whether `w` (len bytes) starts a word somewhere in `s` */
static bool starts_word(const char *s, const char *w, size_t len)
{
	const char *p;

	for (p = s; *p; p++)
		if ((p == s || p[-1] == ' ') && !strncmp(p, w, len)) return true;
	return false;
}

/* `s` holds `w` (len bytes) anywhere */
static bool holds(const char *s, const char *w, size_t len)
{
	const char *p;

	for (p = s; *p; p++)
		if (!strncmp(p, w, len)) return true;
	return false;
}

/* How well `item` answers the folded query `q`: 0 for not at all. */
static int sr_score(const char *q, const sr_item *item)
{
	char t[SR_TEXT], f[SR_TEXT];
	const char *w = q;
	int score = 400, in_title = 1;

	if (!q || !*q) return 0;
	sr_fold(item->title ? item->title : "", t, sizeof t);
	sr_fold(item->name ? item->name : "", f, sizeof f);
	while (*w) {
		size_t len = strcspn(w, " ");

		if (holds(t, w, len)) {
			if (starts_word(t, w, len)) score += 20;
		} else if (holds(f, w, len)) {
			in_title = 0;
		} else {
			return 0;
		}
		w += len;
		while (*w == ' ') w++;
	}
	if (!in_title) return 100;
	/* What was typed is how the title begins */
	if (!strncmp(t, q, strlen(q))) score += 400;
	return score;
}

typedef struct {
	sr_item it;
	int score;
} hit;

static int hit_cmp(const void *x, const void *y)
{
	const hit *a = x, *b = y;
	int c;

	if (a->score != b->score) return b->score - a->score;
	c = strcasecmp(a->it.title ? a->it.title : "", b->it.title ? b->it.title : "");
	if (c) return c;
	if (a->it.shelf != b->it.shelf) return a->it.shelf - b->it.shelf;
	return a->it.game - b->it.game;
}

int sr_search(const char *query, const sr_item *items, int n, sr_item *out, int max)
{
	char q[SR_TEXT];
	hit *h;
	int i, found = 0;

	sr_fold(query ? query : "", q, sizeof q);
	if (!q[0] || n <= 0) return 0;
	if (!(h = malloc((size_t)n * sizeof *h))) return 0;
	for (i = 0; i < n; i++) {
		int s = sr_score(q, &items[i]);

		if (s > 0) {
			h[found].it = items[i];
			h[found].score = s;
			found++;
		}
	}
	qsort(h, (size_t)found, sizeof *h, hit_cmp);
	for (i = 0; i < found && i < max; i++) out[i] = h[i].it;
	free(h);
	return found;
}
