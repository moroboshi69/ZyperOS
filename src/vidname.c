/* SPDX-License-Identifier: GPL-3.0-only */
/* See vidname.h. */
#include "vidname.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define DIGIT(c) isdigit((unsigned char)(c))
#define ALNUM(c) (isalnum((unsigned char)(c)) || (unsigned char)(c) >= 0x80)

/* ---- words ---------------------------------------------------------------- */

/* Words that only a release has: the name ends at the first of them */
static const char *const RELEASE[] = {
	"x264", "x265", "h264", "h265", "hevc", "avc", "av1", "xvid", "divx", "10bit", "8bit",
	"webrip", "web-dl", "webdl", "web-rip", "bluray", "blu-ray", "brrip", "bdrip", "bdremux",
	"dvdrip", "hdtv", "hdrip", "pdtv", "dsr", "remux", "uhd", "hdr", "hdr10", "sdr",
	"aac", "aac2", "ac3", "eac3", "dts", "dts-hd", "ddp", "ddp5", "dd5", "dd2", "truehd", "atmos",
	NULL
};
/* Words a title can have too: dropped only right before one of those */
static const char *const MAYBE[] = {
	"web", "dvd", "bd", "hd", "proper", "repack", "internal", "multi", "dual", "audio", "subbed",
	"dubbed", "limited", "complete", "amzn", "nf", "dsnp", "hmax", "hulu", "atvp", "pcok", "h",
	"english", "french", "german", "italian", "spanish", "portuguese", "japanese", "korean", NULL
};

static const char *const EPISODE_WORDS[] = {
	"episode", "episodio", "episódio", "Episódio", "épisode", "Épisode", "folge", "tập", "Tập",
	"ep", "エピソード", "에피소드", NULL
};
static const char *const SEASON_WORDS[] = {
	"season", "series", "temporada", "saison", "staffel", "stagione", "mùa", "Mùa", "phần", "Phần",
	"シーズン", "시즌", NULL
};
static const char *const SPECIAL_WORDS[] = {
	"specials", "special", "especiales", "especiais", "spéciaux", "Spéciaux", "speciali",
	"特别篇", "スペシャル", "스페셜", NULL
};
static const char *const EXTRA_WORDS[] = {
	"extras", "extra", "featurettes", "behind the scenes", "deleted scenes", "interviews", "bonus",
	NULL
};

static bool word_in(const char *w, size_t n, const char *const *list)
{
	int i;

	for (i = 0; list[i]; i++)
		if (strlen(list[i]) == n && !strncasecmp(w, list[i], n)) return true;
	return false;
}

/* "720p", "1080i", "2160p": a picture's height */
static bool height_word(const char *w, size_t n)
{
	size_t i;

	if (n < 4 || n > 5 || (tolower((unsigned char)w[n - 1]) != 'p' && tolower((unsigned char)w[n - 1]) != 'i'))
		return false;
	for (i = 0; i + 1 < n; i++) if (!DIGIT(w[i])) return false;
	return true;
}

static bool release_word(const char *w, size_t n)
{
	const char *dash = memchr(w, '-', n);

	while (n && strchr("([{", *w)) { w++; n--; }
	while (n && strchr(")]},", w[n - 1])) n--;
	if (!n) return false;
	if (height_word(w, n) || word_in(w, n, RELEASE)) return true;
	/* The group's name on its last word: x264-GRP */
	return dash && dash > w && (height_word(w, (size_t)(dash - w)) || word_in(w, (size_t)(dash - w), RELEASE));
}

static int year_at(const char *p)
{
	int y;

	if (!DIGIT(p[0]) || !DIGIT(p[1]) || !DIGIT(p[2]) || !DIGIT(p[3]) || DIGIT(p[4])) return 0;
	y = (p[0] - '0') * 1000 + (p[1] - '0') * 100 + (p[2] - '0') * 10 + p[3] - '0';
	return y >= 1900 && y < 2040 ? y : 0;
}

/* One space at a time, and nothing at the ends that only joined words */
static void trim(char *s)
{
	char *r, *w;
	size_t n;

	for (r = w = s; *r; r++)
		if (*r != ' ' || (w > s && w[-1] != ' ')) *w++ = *r;
	*w = '\0';
	r = s;
	while (*r && strchr(" -.,:_", *r)) r++;
	memmove(s, r, strlen(r) + 1);
	for (n = strlen(s); n > 0 && strchr(" -,:_", s[n - 1]); ) s[--n] = '\0';
}

/* A name as words: the extension off, what joined words made spaces, and the
 * brackets a release puts its own notes in taken out. `joined`, when it had
 * no spaces of its own. */
static bool words(const char *name, char *out, size_t n)
{
	static const char *const EXT[] = { "mp4", "m4v", "mov", "mkv", "webm", "avi", "mpg", "mpeg", "ts", NULL };
	const char *dot = strrchr(name, '.');
	char s[512], whole[512];
	size_t len = strlen(name), o = 0, i;
	int dashes = 0;
	bool joined;

	if (dot && dot > name && word_in(dot + 1, strlen(dot + 1), EXT)) len = (size_t)(dot - name);
	if (len >= sizeof s) len = sizeof s - 1;
	memcpy(s, name, len);
	s[len] = '\0';
	for (i = 0; i < len; i++) { if (s[i] == '_') s[i] = ' '; if (s[i] == '-') dashes++; }
	joined = !strchr(name, ' ') || !strchr(s, ' ');
	if (!strchr(s, ' '))
		for (i = 0; i < len; i++) if (s[i] == '.') s[i] = ' ';
	if (!strchr(s, ' ') && dashes >= 2)
		for (i = 0; i < len; i++) if (s[i] == '-') s[i] = ' ';
	snprintf(whole, sizeof whole, "%s", s);
	/* [Group], [1080p], {tags}; and (1080p BD), which a title's (2010) or
	 * (Part 1) is not */
	for (i = 0; i < len; i++) {
		const char *end = s[i] == '[' ? strchr(s + i, ']') : s[i] == '{' ? strchr(s + i, '}')
		                : s[i] == '(' ? strchr(s + i, ')') : NULL;

		if (end && s[i] == '(') {
			const char *p = s + i + 1;
			bool rel = false;

			while (p < end) {
				size_t k = strcspn(p, " ,)");

				if (release_word(p, k)) rel = true;
				p += k + 1;
			}
			if (!rel) end = NULL;
		}
		if (end) { i = (size_t)(end - s); whole[o++] = ' '; continue; }
		whole[o++] = s[i];
	}
	whole[o] = '\0';
	trim(whole);
	if (!whole[0]) { snprintf(whole, sizeof whole, "%s", s); trim(whole); }
	if (!whole[0]) snprintf(whole, sizeof whole, "%s", s);
	snprintf(out, n, "%s", whole);
	return joined;
}

/* The name without its release's tail. True when there was one. */
static bool cut_release(char *s)
{
	char *p = s, *at = NULL;

	while (*p) {
		size_t n = strcspn(p, " ");

		if (p > s && release_word(p, n)) { at = p; break; }
		p += n;
		while (*p == ' ') p++;
	}
	/* A name that starts with one has no title but it */
	if (!at) return false;
	for (;;) {
		char *e = at, *b;

		while (e > s && e[-1] == ' ') e--;
		for (b = e; b > s && b[-1] != ' '; b--) { }
		if (b <= s || !word_in(b, (size_t)(e - b), MAYBE)) break;
		at = b;
	}
	*at = '\0';
	trim(s);
	return true;
}

/* A copy cut to a name's room, never inside a character */
static void put(char out[VN_NAME], const char *s, size_t n)
{
	if (n >= VN_NAME) {
		n = VN_NAME - 1;
		while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
	}
	memmove(out, s, n);
	out[n] = '\0';
	trim(out);
}

/* ---- numbers ---------------------------------------------------------------- */

/* The number at *p, up to `most` digits; -1 when there is none or more */
static int number(const char **p, int most)
{
	const char *q = *p;
	int v = 0, n = 0;

	while (DIGIT(*q)) { v = v * 10 + *q++ - '0'; if (++n > most) return -1; }
	if (!n) return -1;
	*p = q;
	return v;
}

static const char *skip(const char *p, const char *set)
{
	while (*p && strchr(set, *p)) p++;
	return p;
}

/* A word of `list` at `p`: its length, 0 for none */
static size_t word_at(const char *p, const char *const *list)
{
	int i;

	for (i = 0; list[i]; i++) {
		size_t n = strlen(list[i]);

		if (!strncasecmp(p, list[i], n)) return n;
	}
	return 0;
}

/* The second of two episodes in one file: E01E02, E01-E02, E01-02 */
static const char *second(const char *p, int episode)
{
	const char *q = p;
	int v;
	bool e;

	if (*q == '-') q++;
	e = tolower((unsigned char)*q) == 'e';
	if (e) q++;
	else if (q == p) return p;
	v = number(&q, 4);
	if (v < 0 || ALNUM(*q)) return p;
	return e || v == episode + 1 ? q : p;
}

/* A season's number by its word: "Season 2", "2nd Season" is not one, 第2季 */
static bool season_at(const char *p, int *season, const char **end)
{
	size_t n = word_at(p, SEASON_WORDS);
	const char *q;
	int v;

	if (n) {
		q = skip(p + n, " .:#-");
		if ((v = number(&q, 2)) < 0) return false;
	} else if (!strncmp(p, "第", 3)) {
		q = skip(p + 3, " ");
		if ((v = number(&q, 2)) < 0) return false;
		q = skip(q, " ");
		if (strncmp(q, "季", 3) && strncmp(q, "期", 3)) return false;
		q += 3;
	} else {
		return false;
	}
	*season = v;
	*end = q;
	return true;
}

static bool episode_at(const char *p, int *episode, const char **end)
{
	size_t n = word_at(p, EPISODE_WORDS);
	const char *q = p;
	int v;

	if (n) {
		q = skip(p + n, " .:#-");
		if ((v = number(&q, 4)) < 0) return false;
		*episode = v;
		*end = q;
		return true;
	}
	/* E03 alone */
	if (tolower((unsigned char)*p) == 'e' && DIGIT(p[1]) && DIGIT(p[2])) {
		q = p + 1;
		v = number(&q, 4);
		if (v >= 0 && !ALNUM(*q)) { *episode = v; *end = q; return true; }
		return false;
	}
	/* 第3話, 제3화, 3화 */
	if (!strncmp(p, "第", 3) || !strncmp(p, "제", 3)) q = skip(p + 3, " ");
	if ((v = number(&q, 4)) < 0) return false;
	q = skip(q, " ");
	if (strncmp(q, "話", 3) && strncmp(q, "话", 3) && strncmp(q, "集", 3) && strncmp(q, "回", 3) &&
	    strncmp(q, "화", 3) && strncmp(q, "회", 3))
		return false;
	*episode = v;
	*end = q + 3;
	return true;
}

/* S01E03 and its spellings, or 1x03 */
static bool mark_at(const char *p, int *season, int *episode, const char **end)
{
	const char *q = p;
	int s, e;

	if (tolower((unsigned char)*q) == 's' && DIGIT(q[1])) {
		q++;
		if ((s = number(&q, 4)) < 0) return false;
		q = skip(q, " .-");
		if (tolower((unsigned char)*q) == 'x') q++;
		else if (tolower((unsigned char)*q) == 'e') { q++; if (tolower((unsigned char)*q) == 'p') q++; }
		else return false;
		q = skip(q, " .");
		if ((e = number(&q, 4)) < 0) return false;
	} else {
		if ((s = number(&q, 2)) < 0 || tolower((unsigned char)*q) != 'x') return false;
		q++;
		if (!DIGIT(q[0]) || !DIGIT(q[1]) || (e = number(&q, 3)) < 0) return false;
	}
	q = second(q, e);
	if (ALNUM(*q) && (unsigned char)*q < 0x80) return false;
	*season = s;
	*episode = e;
	*end = q;
	return true;
}

void vn_read(const char *file, vn_episode *out)
{
	char s[512], body[512], rest[sizeof s + 2];
	const char *p, *end = NULL, *from = NULL;
	int season = -1, episode = -1, v;
	const char *start = NULL;

	memset(out, 0, sizeof *out);
	out->season = out->episode = -1;
	words(file, s, sizeof s);
	for (p = s; *p && !end; p++) {
		if (p > s && ALNUM(p[-1]) && (unsigned char)p[-1] < 0x80) continue;
		if (((unsigned char)*p & 0xC0) == 0x80) continue;
		if (mark_at(p, &season, &episode, &end)) { start = from ? from : p; out->how = VN_SURE; break; }
		if (season < 0 && season_at(p, &v, &end)) { season = v; from = p; end = NULL; continue; }
		if (episode_at(p, &episode, &end)) {
			start = from ? from : p;
			out->how = season >= 0 ? VN_SURE : VN_WORD;
			break;
		}
	}
	if (out->how == VN_NONE) {
		season = -1;
		snprintf(body, sizeof body, "%s", s);
		cut_release(body);
		snprintf(s, sizeof s, "%s", body);
		/* "03 Name", "03 - Name", "03. Name", "03", and "1071 Name" of a
		 * show that long; four digits that are a year are a film's name */
		p = s;
		v = year_at(p) ? -1 : number(&p, 4);
		if (v >= 0 && (!*p || strchr(" -:)", *p) || (*p == '.' && !DIGIT(p[1])))) {
			episode = v;
			start = s;
			end = *p == ')' ? p + 1 : p;
		}
		/* "Name - 07", "Name - 07v2", "Name - 07 - Title" */
		for (p = s; !end && (p = strstr(p, " - ")); p += 3) {
			const char *q = p + 3;

			if (year_at(q) || (v = number(&q, 4)) < 0) continue;
			if (*q == 'v' && DIGIT(q[1])) q += 2;
			if (*q && *q != ' ') continue;
			episode = v;
			start = p;
			end = q;
		}
		/* "Name 07": two digits to four, no year, the last word */
		if (!end && (p = strrchr(s, ' ')) && DIGIT(p[1]) && DIGIT(p[2])) {
			const char *q = p + 1;

			if (!year_at(q) && (v = number(&q, 4)) >= 0 && !*q) { episode = v; start = p; end = q; }
		}
		if (end) out->how = VN_NUMBER;
	}
	if (out->how == VN_NONE) { put(out->title, s, strlen(s)); return; }
	out->season = season;
	out->episode = episode;
	put(out->show, s, (size_t)(start - s));
	while (start < end && !DIGIT(*start)) start++;
	out->zero = start[0] == '0' && DIGIT(start[1]);
	/* What follows the number, less the release. The cut never takes a first
	 * word for a title's, so one goes in front of it. */
	snprintf(rest, sizeof rest, "- %s", end);
	cut_release(rest);
	trim(rest);
	if (rest[0]) put(out->title, rest, strlen(rest));
}

vn_folder vn_season(const char *folder, int *season, char show[VN_NAME])
{
	char s[512];
	const char *p, *end;
	int v;

	show[0] = '\0';
	*season = 0;
	words(folder, s, sizeof s);
	if (word_in(s, strlen(s), SPECIAL_WORDS)) return VN_SEASON;
	if (word_in(s, strlen(s), EXTRA_WORDS)) return VN_EXTRAS;
	p = s;
	v = number(&p, 2);
	if (v >= 0 && !*p) { *season = v; return VN_SEASON_BARE; }
	for (p = s; *p; p++) {
		if (p > s && ALNUM(p[-1]) && (unsigned char)p[-1] < 0x80) continue;
		if (((unsigned char)*p & 0xC0) == 0x80) continue;
		if (!season_at(p, &v, &end)) {
			if (tolower((unsigned char)*p) != 's' || !DIGIT(p[1])) continue;
			end = p + 1;
			if ((v = number(&end, 2)) < 0 || ALNUM(*end)) continue;
		}
		/* "Season 1-3", "S01-S03" hold three seasons: their folders say which */
		if (*end == '-') {
			end++;
			if (tolower((unsigned char)*end) == 's') end++;
			if (DIGIT(*end)) return VN_NO_SEASON;
		}
		*season = v;
		put(show, s, (size_t)(p - s));
		return VN_SEASON;
	}
	return VN_NO_SEASON;
}

void vn_film(const char *name, char title[VN_NAME], int *year)
{
	char s[512], *p, *at = NULL, *after = NULL;
	bool joined = words(name, s, sizeof s), tail = cut_release(s);

	*year = 0;
	for (p = s; *p; p++) {
		bool paren = *p == '(';
		char *d = p + (paren ? 1 : 0);
		int y;

		if (p == s || (p[-1] != ' ' && !paren) || !(y = year_at(d))) continue;
		if (paren ? d[4] != ')' : d[4] && d[4] != ' ') continue;
		/* A bare year is one only where a release writes it: a film is
		 * called Wonder Woman 1984 */
		if (!paren && !joined && !tail) continue;
		*year = y;
		at = p;
		after = d + (paren ? 5 : 4);
	}
	if (at) {
		/* An edition after the year stays with the title */
		char rest[512];

		snprintf(rest, sizeof rest, "%s", after);
		trim(rest);
		*at = '\0';
		trim(s);
		if (rest[0]) snprintf(s + strlen(s), sizeof s - strlen(s), " %s", rest);
	}
	put(title, s, strlen(s));
	if (!title[0]) put(title, name, strlen(name));
}

/* ---- comparing -------------------------------------------------------------- */

/* Letters and digits alone; the year the name says, 0 for none */
static int squash(const char *in, char *out, size_t n)
{
	char t[VN_NAME];
	size_t o = 0;
	int y;

	vn_film(in, t, &y);
	for (in = t; *in && o + 1 < n; in++)
		if (ALNUM(*in)) out[o++] = (char)((unsigned char)*in < 0x80 ? tolower((unsigned char)*in) : *in);
	out[o] = '\0';
	return y;
}

/* `with` is `name` with `year` as its last word */
static bool year_last(const char *with, const char *name, int year)
{
	const size_t n = strlen(name);

	return year && !strncmp(with, name, n) && year_at(with + n) == year;
}

bool vn_same(const char *a, const char *b)
{
	char x[VN_NAME], y[VN_NAME];
	const int xy = squash(a, x, sizeof x), yy = squash(b, y, sizeof y);

	if (!strcmp(x, y)) return !xy || !yy || xy == yy;
	return (!xy && year_last(x, y, yy)) || (!yy && year_last(y, x, xy));
}

bool vn_sample(const char *name)
{
	char s[512];
	size_t n;

	words(name, s, sizeof s);
	n = strlen(s);
	if (!strcasecmp(s, "sample") || !strcasecmp(s, "samples")) return true;
	return n > 7 && !strcasecmp(s + n - 6, "sample") && strchr("-. ", s[n - 7]);
}

int vn_cmp(const char *a, const char *b)
{
	const char *x = a, *y = b;

	while (*x && *y) {
		if (DIGIT(*x) && DIGIT(*y)) {
			size_t m, n;
			int c;

			while (*x == '0' && DIGIT(x[1])) x++;
			while (*y == '0' && DIGIT(y[1])) y++;
			for (m = 0; DIGIT(x[m]); m++) { }
			for (n = 0; DIGIT(y[n]); n++) { }
			if (m != n) return m < n ? -1 : 1;
			if ((c = strncmp(x, y, m))) return c;
			x += m;
			y += n;
			continue;
		}
		if (tolower((unsigned char)*x) != tolower((unsigned char)*y))
			return tolower((unsigned char)*x) - tolower((unsigned char)*y);
		x++;
		y++;
	}
	if (*x || *y) return *x ? 1 : -1;
	return strcmp(a, b);
}
