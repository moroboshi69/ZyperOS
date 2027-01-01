/* SPDX-License-Identifier: GPL-3.0-only */
/* See subs.h. */
#include "subs.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "textadd.h"

/* ---- the cues ---------------------------------------------------------------- */

void subs_free(sub_list *l)
{
	int i;

	for (i = 0; i < l->n; i++) free(l->v[i].text);
	free(l->v);
	*l = (sub_list){ 0 };
}

bool subs_put(sub_list *l, double at, double end, const char *text)
{
	int i = l->n;
	char *copy;

	if (!text || !text[0] || at < 0) return false;
	while (i > 0 && l->v[i - 1].at > at + 0.0005) i--;
	for (int k = i - 1; k >= 0 && fabs(l->v[k].at - at) <= 0.0005; k--)
		if (!strcmp(l->v[k].text, text)) return false;
	if (l->n == l->cap) {
		const int cap = l->cap ? l->cap * 2 : 256;
		sub_cue *more = realloc(l->v, (size_t)cap * sizeof *more);

		if (!more) return false;
		l->v = more;
		l->cap = cap;
	}
	if (!(copy = strdup(text))) return false;
	memmove(l->v + i + 1, l->v + i, (size_t)(l->n - i) * sizeof *l->v);
	l->v[i] = (sub_cue){ at, end > at ? end : 0, copy };
	l->n++;
	return true;
}

/* No cue is on longer than this: how far back one that still is can be */
#define CUE_LONGEST 60.0

bool subs_at(const sub_list *l, double t, char *out, size_t n)
{
	int lo = 0, hi = l->n, i;
	size_t k = 0;

	out[0] = '\0';
	/* The first cue after t */
	while (lo < hi) {
		const int mid = (lo + hi) / 2;

		if (l->v[mid].at <= t) lo = mid + 1;
		else hi = mid;
	}
	for (i = lo; i > 0 && t - l->v[i - 1].at <= CUE_LONGEST; i--) ;
	for (; i < lo; i++) {
		const sub_cue *c = &l->v[i];
		const double end = c->end > 0 ? c->end : i + 1 < l->n ? l->v[i + 1].at : c->at + CUE_LONGEST;

		if (t >= end || k + 1 >= n) continue;
		text_addf(out, n, &k, "%s%s", k ? "\n" : "", c->text);
	}
	return out[0] != '\0';
}

/* ---- words out of what carries them -------------------------------------------- */

/* Whether what follows a tag's codes is a drawing, whose lines are written as
 * words are ("m 0 0 l 100 0"): \p1 and up starts one, \p0 ends it. \pos and
 * \pbo are neither. */
static bool drawing(const char *tag, const char *end, bool was)
{
	for (; tag + 2 < end; tag++)
		if (tag[0] == '\\' && tag[1] == 'p' && isdigit((unsigned char)tag[2])) was = tag[2] != '0';
	return was;
}

/* The words alone: tags in <> and {} and drawings dropped, the few names of
 * characters files use (&amp;) as themselves, \N and a line's end as '\n', no
 * spaces at a line's ends and no empty lines */
static void words(const char *s, size_t len, char *out, size_t n)
{
	static const struct { const char *name, *is; } NAMED[] = {
		{ "&amp;", "&" }, { "&lt;", "<" }, { "&gt;", ">" }, { "&nbsp;", " " }, { "&quot;", "\"" },
		{ "&lrm;", "" }, { "&rlm;", "" },
	};
	const char *end = s + len;
	size_t k = 0, e;
	const char *line_end = NULL;
	bool drawn = false, unclosed[2] = { false, false };

	while (s < end && *s && k + 5 < n) {
		if (!line_end || s > line_end) {
			line_end = memchr(s, '\n', (size_t)(end - s));
			if (!line_end) line_end = end;
			unclosed[0] = unclosed[1] = false;
		}
		/* A tag is on one line and starts as one: "<3" and "{ " are words.
		 * Its close is looked for once in a line that has none. */
		if ((*s == '<' || *s == '{') && s + 1 < line_end && !unclosed[*s == '{'] &&
		    (*s == '{' ? s[1] == '\\' : isalpha((unsigned char)s[1]) || s[1] == '/' || isdigit((unsigned char)s[1]))) {
			const char *close = memchr(s, *s == '<' ? '>' : '}', (size_t)(line_end - s));

			if (close) {
				if (*s == '{') drawn = drawing(s, close, drawn);
				s = close + 1;
				continue;
			}
			unclosed[*s == '{'] = true;
		}
		if (drawn) { s++; continue; }
		if (*s == '&') {
			for (e = 0; e < sizeof NAMED / sizeof NAMED[0]; e++) {
				const size_t w = strlen(NAMED[e].name);

				if ((size_t)(end - s) >= w && !strncmp(s, NAMED[e].name, w)) break;
			}
			if (e < sizeof NAMED / sizeof NAMED[0]) {
				text_addf(out, n, &k, "%s", NAMED[e].is);
				s += strlen(NAMED[e].name);
				continue;
			}
		}
		if (*s == '\\' && s + 1 < end && (s[1] == 'N' || s[1] == 'n' || s[1] == 'h')) {
			out[k++] = s[1] == 'h' ? ' ' : '\n';
			s += 2;
			continue;
		}
		if (*s == '\r') { s++; continue; }
		out[k++] = *s == '\t' ? ' ' : *s;
		s++;
	}
	/* Cut inside a character: none of it */
	if (s < end && *s) while (k > 0 && ((unsigned char)*s & 0xC0) == 0x80) { s--; k--; }
	out[k] = '\0';
	/* The lines' ends and the empty ones */
	{
		char *w = out, *p = out;

		while (*p) {
			char *stop = strchr(p, '\n'), *a = p, *b = stop ? stop : p + strlen(p);

			p = stop ? stop + 1 : b;
			while (a < b && *a == ' ') a++;
			while (b > a && b[-1] == ' ') b--;
			if (b == a) continue;
			if (w != out) *w++ = '\n';
			memmove(w, a, (size_t)(b - a));
			w += b - a;
		}
		*w = '\0';
	}
}

bool subs_is_text(const char *codec)
{
	static const char *const TEXT[] = { "subrip", "srt", "text", "webvtt", "mov_text", "ass", "ssa" };
	size_t i;

	for (i = 0; codec && i < sizeof TEXT / sizeof TEXT[0]; i++)
		if (!strcmp(codec, TEXT[i])) return true;
	return false;
}

bool subs_packet(const char *codec, const void *data, size_t size, char *out, size_t n)
{
	const char *s = data;

	out[0] = '\0';
	if (!subs_is_text(codec) || !s) return false;
	if (!strcmp(codec, "mov_text")) {
		/* Its length in two bytes, then the words, then boxes of styles */
		size_t len;

		if (size < 2) return false;
		len = (size_t)(unsigned char)s[0] << 8 | (unsigned char)s[1];
		s += 2;
		size = len < size - 2 ? len : size - 2;
	} else if (!strcmp(codec, "ass") || !strcmp(codec, "ssa")) {
		/* Eight fields before the words: its order, layer, style, name,
		 * three margins and effect */
		int commas = 0;

		while (size && commas < 8) {
			if (*s == ',') commas++;
			s++;
			size--;
		}
		if (commas < 8) return false;
	}
	words(s, size, out, n);
	return out[0] != '\0';
}

/* ---- .srt ------------------------------------------------------------------------ */

static size_t put_utf8(unsigned c, char *o)
{
	if (c < 0x80) { o[0] = (char)c; return 1; }
	if (c < 0x800) { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 0x3F)); return 2; }
	if (c < 0x10000) {
		o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | (c >> 6 & 0x3F)); o[2] = (char)(0x80 | (c & 0x3F));
		return 3;
	}
	o[0] = (char)(0xF0 | c >> 18); o[1] = (char)(0x80 | (c >> 12 & 0x3F));
	o[2] = (char)(0x80 | (c >> 6 & 0x3F)); o[3] = (char)(0x80 | (c & 0x3F));
	return 4;
}

static bool is_utf8(const unsigned char *s, size_t n)
{
	size_t i = 0;

	while (i < n) {
		const int more = s[i] < 0x80 ? 0 : (s[i] & 0xE0) == 0xC0 ? 1 : (s[i] & 0xF0) == 0xE0 ? 2
		               : (s[i] & 0xF8) == 0xF0 ? 3 : -1;
		int k;

		if (more < 0 || i + (size_t)more >= n + (more ? 0 : 1)) return false;
		for (k = 1; k <= more; k++)
			if ((s[i + (size_t)k] & 0xC0) != 0x80) return false;
		i += (size_t)more + 1;
	}
	return true;
}

/* `n` without the last character where the file ends inside it, as one that
 * was not copied whole does: the rest is still what it is. With nothing but
 * ASCII before it, that end is as likely another coding's letter, and stays. */
static size_t whole(const unsigned char *s, size_t n)
{
	size_t i = n, k, more;

	while (i > 0 && n - i < 3 && (s[i - 1] & 0xC0) == 0x80) i--;
	if (!i || s[i - 1] < 0xC0) return n;
	more = s[i - 1] < 0xE0 ? 1 : s[i - 1] < 0xF0 ? 2 : 3;
	if (n - i >= more) return n;
	for (k = 0; k < i - 1; k++) if (s[k] >= 0x80) return i - 1;
	return n;
}

/* The file as UTF-8, ended; NULL with no memory */
static char *as_utf8(const char *buf, size_t n)
{
	/* What Windows-1252 has where Latin-1 has nothing, 0x80 to 0x9F */
	static const unsigned short W[32] = {
		0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152,
		0xFFFD, 0x017D, 0xFFFD, 0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122,
		0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178,
	};
	const unsigned char *s = (const unsigned char *)buf;
	char *out = malloc(n * 3 + 1);
	size_t i, k = 0;

	if (!out) return NULL;
	if (n >= 2 && ((s[0] == 0xFF && s[1] == 0xFE) || (s[0] == 0xFE && s[1] == 0xFF))) {
		const int hi = s[0] == 0xFF;

		for (i = 2; i + 1 < n; i += 2) {
			unsigned c = (unsigned)s[i + (size_t)hi] << 8 | s[i + (size_t)!hi];

			if (c >= 0xD800 && c < 0xDC00 && i + 3 < n) {
				const unsigned low = (unsigned)s[i + 2 + (size_t)hi] << 8 | s[i + 2 + (size_t)!hi];

				if (low >= 0xDC00 && low < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00); i += 2; }
			}
			k += put_utf8(c, out + k);
		}
	} else {
		if (n >= 3 && s[0] == 0xEF && s[1] == 0xBB && s[2] == 0xBF) { s += 3; n -= 3; }
		if (is_utf8(s, whole(s, n))) {
			k = whole(s, n);
			memcpy(out, s, k);
		} else {
			for (i = 0; i < n; i++) k += put_utf8(s[i] >= 0x80 && s[i] < 0xA0 ? W[s[i] - 0x80] : s[i], out + k);
		}
	}
	out[k] = '\0';
	return out;
}

/* A number of a time, the spaces before it too. Not sscanf: it measures the
 * text to its end first, so each line of a file cost the whole rest of it. */
static bool number(const char **p, int *v)
{
	const char *s = *p;
	int n = 0;

	while (*s == ' ' || *s == '\t') s++;
	for (*v = 0; isdigit((unsigned char)*s); s++) {
		if (++n > 6) return false;
		*v = *v * 10 + (*s - '0');
	}
	if (!n) return false;
	*p = s;
	return true;
}

/* "00:01:02,500" (a point for the comma too, and no hours); how many bytes, 0
 * for no time */
static int srt_time(const char *s, double *at)
{
	const char *p = s;
	int v[3], n, ms = 0;

	for (n = 0; n < 3; n++) {
		const char *q = p;

		if (n && *q++ != ':') break;
		if (!number(&q, &v[n])) break;
		p = q;
	}
	if (n < 2) return 0;
	if (*p == ',' || *p == '.') {
		int digits = 0, scale = 100;

		for (p++; isdigit((unsigned char)*p); p++)
			if (digits++ < 3) { ms += (*p - '0') * scale; scale /= 10; }
	}
	*at = (n == 3 ? v[0] * 3600.0 + v[1] * 60.0 + v[2] : v[0] * 60.0 + v[1]) + ms / 1000.0;
	return (int)(p - s);
}

/* A cue's line of times: its two ends */
static bool srt_times(const char *line, double *at, double *end)
{
	const int used = srt_time(line, at);
	const char *p = line + used;

	if (!used) return false;
	while (*p == ' ' || *p == '\t') p++;
	return !strncmp(p, "-->", 3) && srt_time(p + 3, end) > 0;
}

int subs_srt(const char *buf, size_t n, sub_list *out)
{
	char *text = as_utf8(buf, n), *p = text;
	int had = 0;

	if (!text) return 0;
	while (*p) {
		char *line = p, *stop = strchr(p, '\n');
		double at, end;

		p = stop ? stop + 1 : p + strlen(p);
		if (!srt_times(line, &at, &end)) continue;
		/* Its words: to an empty line, or, in a file with none between
		 * two cues, to the next one's times and the number before them */
		{
			char *from = p, *to = p, said[SUB_TEXT];

			while (*p) {
				char *s = p, *e = strchr(p, '\n'), *next = e ? e + 1 : p + strlen(p), *c = s;
				double a, b;

				while (c < next && isspace((unsigned char)*c)) c++;
				if (c == next) { p = next; break; }
				if (srt_times(s, &a, &b)) break;
				/* Digits alone, with times on the next line */
				while (c < next && isdigit((unsigned char)*c)) c++;
				while (c < next && isspace((unsigned char)*c)) c++;
				if (c == next && *next && srt_times(next, &a, &b)) break;
				p = to = next;
			}
			words(from, (size_t)(to - from), said, sizeof said);
			if (subs_put(out, at, end, said)) had++;
		}
	}
	free(text);
	return had;
}

/* ---- languages --------------------------------------------------------------------- */

/* Each in itself where the launcher's fonts have it (Latin, Chinese, Japanese,
 * Korean), else in English; by its two letters, and the three of a file's
 * tracks, the old form too */
static const struct { char two[3], three[4], old[4]; const char *name; } LANGS[] = {
	{ "en", "eng", "",    "English" },    { "pt", "por", "",    "Portugu\xc3\xaas" },
	{ "es", "spa", "",    "Espa\xc3\xb1ol" }, { "fr", "fra", "fre", "Fran\xc3\xa7""ais" },
	{ "de", "deu", "ger", "Deutsch" },    { "it", "ita", "",    "Italiano" },
	{ "ja", "jpn", "",    "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e" },
	{ "ko", "kor", "",    "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4" },
	{ "zh", "zho", "chi", "\xe4\xb8\xad\xe6\x96\x87" },
	{ "vi", "vie", "",    "Ti\xe1\xba\xbfng Vi\xe1\xbb\x87t" }, { "nl", "nld", "dut", "Nederlands" },
	{ "sv", "swe", "",    "Svenska" },    { "da", "dan", "",    "Dansk" },
	{ "no", "nor", "",    "Norsk" },      { "nb", "nob", "",    "Norsk" },
	{ "fi", "fin", "",    "Suomi" },      { "pl", "pol", "",    "Polski" },
	{ "cs", "ces", "cze", "\xc4\x8c""e\xc5\xa1tina" }, { "sk", "slk", "slo", "Sloven\xc4\x8dina" },
	{ "hu", "hun", "",    "Magyar" },     { "ro", "ron", "rum", "Rom\xc3\xa2n\xc4\x83" },
	{ "hr", "hrv", "",    "Hrvatski" },   { "sl", "slv", "",    "Sloven\xc5\xa1\xc4\x8dina" },
	{ "tr", "tur", "",    "T\xc3\xbcrk\xc3\xa7""e" }, { "id", "ind", "",    "Bahasa Indonesia" },
	{ "ms", "msa", "may", "Bahasa Melayu" }, { "tl", "tgl", "fil", "Filipino" },
	{ "ca", "cat", "",    "Catal\xc3\xa0" }, { "eu", "eus", "baq", "Euskara" },
	{ "gl", "glg", "",    "Galego" },     { "is", "isl", "ice", "\xc3\x8dslenska" },
	{ "et", "est", "",    "Eesti" },      { "lv", "lav", "",    "Latvie\xc5\xa1u" },
	{ "lt", "lit", "",    "Lietuvi\xc5\xb3" }, { "la", "lat", "",    "Latina" },
	{ "ru", "rus", "",    "Russian" },    { "uk", "ukr", "",    "Ukrainian" },
	{ "bg", "bul", "",    "Bulgarian" },  { "sr", "srp", "",    "Serbian" },
	{ "el", "ell", "gre", "Greek" },      { "ar", "ara", "",    "Arabic" },
	{ "he", "heb", "",    "Hebrew" },     { "fa", "fas", "per", "Persian" },
	{ "hi", "hin", "",    "Hindi" },      { "th", "tha", "",    "Thai" },
};

/* Its place in LANGS, -1; `rest` where the code goes on ("-BR"), or its end */
static int lang_of(const char *code, const char **rest)
{
	char base[4] = "";
	size_t n = 0, i;

	while (code && isalpha((unsigned char)code[n])) n++;
	if (n < 2 || n > 3 || (code[n] && code[n] != '-' && code[n] != '_')) return -1;
	for (i = 0; i < n; i++) base[i] = (char)tolower((unsigned char)code[i]);
	*rest = code + n;
	for (i = 0; i < sizeof LANGS / sizeof LANGS[0]; i++)
		if (!strcmp(base, LANGS[i].two) || !strcmp(base, LANGS[i].three) || (LANGS[i].old[0] && !strcmp(base, LANGS[i].old)))
			return (int)i;
	return -1;
}

const char *subs_lang_name(const char *code)
{
	const char *rest;
	const int i = lang_of(code, &rest);

	if (i < 0) return NULL;
	/* The two that are written another way */
	if (!strcmp(LANGS[i].two, "zh")) {
		if (!strcasecmp(rest, "-TW") || !strcasecmp(rest, "-HK") || !strcasecmp(rest, "-Hant"))
			return "\xe7\xb9\x81\xe9\xab\x94\xe4\xb8\xad\xe6\x96\x87";
		if (!strcasecmp(rest, "-CN") || !strcasecmp(rest, "-Hans"))
			return "\xe7\xae\x80\xe4\xbd\x93\xe4\xb8\xad\xe6\x96\x87";
	}
	return LANGS[i].name;
}

bool subs_same_lang(const char *a, const char *b)
{
	const char *ra, *rb;
	const int i = lang_of(a, &ra), k = lang_of(b, &rb);

	if (i < 0 || k < 0) return a && b && !strcasecmp(a, b);
	return i == k;
}

static bool has_word(const char *s, const char *word)
{
	for (; s && *s; s++)
		if (!strncasecmp(s, word, strlen(word))) return true;
	return false;
}

bool subs_lang_drawn(const char *code, const char *title)
{
	static const char *const NOT[] = { "el", "ar", "he", "fa", "hi", "th" };
	const char *rest;
	const int i = lang_of(code, &rest);
	size_t k;

	for (k = 0; i >= 0 && k < sizeof NOT / sizeof NOT[0]; k++)
		if (!strcmp(LANGS[i].two, NOT[k])) return false;
	/* The Chinese cut is GB 2312's first level: Simplified */
	if (i >= 0 && !strcmp(LANGS[i].two, "zh"))
		return !has_word(rest, "TW") && !has_word(rest, "HK") && !has_word(rest, "Hant") &&
		       !has_word(title, "Trad") && !has_word(title, "\xe7\xb9\x81");
	return true;
}

/* A part of a file's name that is a language: its code, or its name in
 * English for the ones people write out */
static const char *lang_word(const char *part)
{
	static const struct { const char *name, *code; } WORDS[] = {
		{ "English", "en" }, { "Portuguese", "pt" }, { "Spanish", "es" }, { "French", "fr" }, { "German", "de" },
		{ "Italian", "it" }, { "Japanese", "ja" }, { "Korean", "ko" }, { "Chinese", "zh" }, { "Vietnamese", "vi" },
		{ "Dutch", "nl" }, { "Swedish", "sv" }, { "Danish", "da" }, { "Norwegian", "no" }, { "Finnish", "fi" },
		{ "Polish", "pl" }, { "Czech", "cs" }, { "Turkish", "tr" }, { "Hungarian", "hu" }, { "Romanian", "ro" },
	};
	const char *rest;
	size_t i;

	if (lang_of(part, &rest) >= 0) return part;
	for (i = 0; i < sizeof WORDS / sizeof WORDS[0]; i++)
		if (!strcasecmp(part, WORDS[i].name)) return WORDS[i].code;
	for (i = 0; i < sizeof LANGS / sizeof LANGS[0]; i++)
		if (!strcasecmp(part, LANGS[i].name)) return LANGS[i].two;
	return NULL;
}

bool subs_beside(const char *video, const char *file, char *lang, size_t ln, char *title, size_t tn)
{
	const char *dot = strrchr(video, '.'), *ext = strrchr(file, '.'), *p;
	const size_t base = dot ? (size_t)(dot - video) : strlen(video);
	size_t k = 0;

	lang[0] = title[0] = '\0';
	if (!ext || strcasecmp(ext, ".srt") || (size_t)(ext - file) < base || strncmp(video, file, base)) return false;
	/* What comes after the name is said after a point: another video's name
	 * may start with this one's */
	if (file + base == ext) return true;
	if (file[base] != '.') return false;
	for (p = file + base; p < ext; ) {
		const char *end = strchr(p + 1, '.'), *is;
		char part[64];

		snprintf(part, sizeof part, "%.*s", (int)(end - p - 1), p + 1);
		p = end;
		if (!lang[0] && (is = lang_word(part))) snprintf(lang, ln, "%s", is);
		else if (part[0] && k + 1 < tn) text_addf(title, tn, &k, "%s%s", k ? " " : "", part);
	}
	return true;
}

int subs_choose(const sub_name *v, int n, const char *want, bool loose)
{
	const char *slash = want ? strchr(want, '/') : NULL;
	char lang[32];
	int best = -1, most = 0, i;

	if (!slash) return -1;
	snprintf(lang, sizeof lang, "%.*s", (int)(slash - want), want);
	for (i = 0; i < n; i++) {
		int got = !lang[0] ? (v[i].lang[0] ? 0 : 16) : subs_same_lang(v[i].lang, lang) ? 16 : 0;

		if (!got && loose && (!lang[0] || !v[i].lang[0])) got = 8;
		if (!got) continue;
		if (slash[1] && !strcasecmp(v[i].title, slash + 1)) got += 4;
		if (!strcasecmp(v[i].lang, lang)) got += 2;
		if (!has_word(v[i].title, "forced")) got += 1;
		if (got > most) { most = got; best = i; }
	}
	return best;
}
