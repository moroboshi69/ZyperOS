/* SPDX-License-Identifier: GPL-3.0-only */
/* The reader of the app store's list: its lines, and what the store and an
 * install ask of it. src/appcat.h says the format and every rule;
 * tools/appcat-check.c holds this file to them.
 *
 * Nothing here opens a file or checks a signature, and it needs no library:
 * it is in the launcher's build, as every file of src/ is. The signature and
 * the kept copy need OpenSSL's libcrypto, which the launcher does not link,
 * so they are src/signed/appcat_kept.c's. */
#include "appcat.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ---- the reason of a refusal ------------------------------------------------ */

/* A reason holds no word of the list but an id, a runtime's name or a number
 * that already passed its rule, so it is plain ASCII and can be cut anywhere */
#if defined(__GNUC__)
__attribute__((format(printf, 5, 6)))
#endif
static appcat_result no(appcat_result r, char *why, size_t n, int line, const char *fmt, ...)
{
	char what[APPCAT_WHY_MAX];
	va_list ap;

	if (!why || !n) return r;
	va_start(ap, fmt);
	vsnprintf(what, sizeof what, fmt, ap);
	va_end(ap);
	if (line > 0) snprintf(why, n, "apps list line %d: %s", line, what);
	else snprintf(why, n, "apps list: %s", what);
	return r;
}

/* ---- the values' rules ------------------------------------------------------- */

static const char NONE[] = "";

static bool hex64(const char *s)
{
	int i;

	for (i = 0; i < 64; i++)
		if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return false;
	return s[64] == '\0';
}

/* A list's place in time: 1 to APPCAT_SEQ_MAX, digits alone, the first not 0 */
static bool seq_number(const char *s, long long *out)
{
	long long v = 0;
	int i;

	if (s[0] < '1' || s[0] > '9') return false;
	for (i = 0; s[i]; i++) {
		if (s[i] < '0' || s[i] > '9' || i >= 15) return false;
		v = v * 10 + (s[i] - '0');
	}
	*out = v;
	return true;
}

/* The next word of a line's value, cut off in place; NULL at the value's
 * end. Two spaces in a row give an empty word, which no rule takes. */
static char *word(char **p)
{
	char *s = *p, *e;

	if (!s) return NULL;
	e = strchr(s, ' ');
	if (e) { *e = '\0'; *p = e + 1; }
	else *p = NULL;
	return s;
}

/* A value of people's words, the whole rest of its line: there, not led by
 * a second space, and `most` characters at most. The line's bytes were held
 * to text before any value is looked at. */
static bool text_ok(const char *v, int most)
{
	return v && v[0] != '\0' && v[0] != ' ' && zypack_chars(v, strlen(v)) <= most;
}

/* "<sha256> <size> <https address>" and nothing after */
static bool file_words(char *v, long most, appcat_file *f)
{
	char *sha = word(&v), *size = word(&v), *url = word(&v);

	if (!sha || !size || !url || v) return false;
	if (!hex64(sha) || !zypack_number(size, most, &f->size) || !zypack_https_ok(url, APPCAT_URL_MAX)) return false;
	f->sha256 = sha;
	f->url = url;
	return true;
}

/* A key's id is 16 of 0-9 and a-f. A signature is 64 bytes as OpenSSL writes
 * them in base64: 86 characters of the alphabet and "==". The 86th carries
 * two bits of the last byte and four that nobody reads, which are zero as
 * written: one of A, Q, g and w. With them held to zero there is one text
 * for a signature and no other. */
bool appcat_sign_ok(const char *id, const char *sig, size_t sig_len)
{
	size_t i;

	if (!id || !sig) return false;
	for (i = 0; i < 16; i++)
		if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f'))) return false;
	if (id[16] != '\0' || sig_len != 88 || sig[86] != '=' || sig[87] != '=') return false;
	for (i = 0; i < 86; i++) {
		char c = sig[i];

		if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '/'))
			return false;
	}
	return sig[85] == 'A' || sig[85] == 'Q' || sig[85] == 'g' || sig[85] == 'w';
}

/* ---- the lines --------------------------------------------------------------- */

/* The list's own keywords. One of these inside a record is a record that
 * lost its end-app: never a key to read past (src/appcat.h). */
static bool list_keyword(const char *key)
{
	static const char *const WORDS[] = { "zyper-catalog", "seq", "app", "left", "stop", "end", "sign" };
	size_t i;

	for (i = 0; i < sizeof WORDS / sizeof WORDS[0]; i++)
		if (!strcmp(key, WORDS[i])) return true;
	return false;
}

typedef enum {
	R_NAME, R_BY, R_KIND, R_WHAT, R_LINE, R_API, R_RUNTIME, R_ASKS, R_FOLDER, R_NEEDS, R_SIZE, R_SHA256, R_URL,
	R_ICON, R_SHOT, R_TESTED, R_LICENSE, R_SOURCE, R_BOARD, R_COUNT
} rkey;

static const struct {
	const char *name;
	bool needed, repeats;
} RKEYS[R_COUNT] = {
	[R_NAME]    = { "name",    true,  false },
	[R_BY]      = { "by",      true,  false },
	[R_KIND]    = { "kind",    true,  false },
	[R_WHAT]    = { "what",    true,  false },
	[R_LINE]    = { "line",    true,  false },
	[R_API]     = { "api",     false, false },
	[R_RUNTIME] = { "runtime", true,  false },
	[R_ASKS]    = { "asks",    false, true  },
	[R_FOLDER]  = { "folder",  false, false },
	[R_NEEDS]   = { "needs",   false, true  },
	[R_SIZE]    = { "size",    true,  false },
	[R_SHA256]  = { "sha256",  true,  false },
	[R_URL]     = { "url",     true,  false },
	[R_ICON]    = { "icon",    false, false },
	[R_SHOT]    = { "shot",    false, true  },
	[R_TESTED]  = { "tested",  false, false },
	[R_LICENSE] = { "license", false, false },
	[R_SOURCE]  = { "source",  false, false },
	[R_BOARD]   = { "board",   false, false },
};

/* How many of each a text has at the most, before any of it is read: the
 * arena's arrays are made this long. A record runs from an app line to its
 * end-app, as the reader has it. */
typedef struct {
	int apps, runtimes, left, stops;
} counts;

static bool starts(const char *line, size_t n, const char *with)
{
	size_t w = strlen(with);

	return n >= w && !memcmp(line, with, w);
}

static void count(const char *text, size_t len, counts *c)
{
	size_t at = 0;
	bool in = false;

	memset(c, 0, sizeof *c);
	while (at < len) {
		const char *line = text + at, *nl = memchr(line, '\n', len - at);
		size_t n = nl ? (size_t)(nl - line) : len - at;

		if (starts(line, n, "app ")) { c->apps++; in = true; }
		else if (n == 7 && !memcmp(line, "end-app", 7)) in = false;
		else if (!in && starts(line, n, "runtime ")) c->runtimes++;
		else if (starts(line, n, "left ")) c->left++;
		else if (starts(line, n, "stop ")) c->stops++;
		at += n + 1;
	}
}

#define ALIGN 16
static size_t arrays_size(const counts *c)
{
	return (size_t)c->apps * sizeof(appcat_app) + (size_t)c->runtimes * sizeof(appcat_runtime) +
	       (size_t)c->stops * sizeof(appcat_stop) + (size_t)c->left * sizeof(char *);
}

static void clip(counts *c)
{
	if (c->apps > APPCAT_APPS_MAX) c->apps = APPCAT_APPS_MAX;
	if (c->runtimes > APPCAT_RUNTIMES_MAX) c->runtimes = APPCAT_RUNTIMES_MAX;
	if (c->left > APPCAT_LEFT_MAX) c->left = APPCAT_LEFT_MAX;
	if (c->stops > APPCAT_STOPS_MAX) c->stops = APPCAT_STOPS_MAX;
}

size_t appcat_arena(const char *text, size_t len)
{
	counts c;

	if (!text || len == 0 || len > APPCAT_FILE_MAX) return 0;
	count(text, len, &c);
	clip(&c);
	return ALIGN - 1 + arrays_size(&c) + len;
}

/* What the reader fills: the same arrays as the list's, not yet const */
typedef struct {
	appcat *cat;
	appcat_app *apps;
	appcat_runtime *runtimes;
	appcat_stop *stops;
	const char **left;
	counts cap;
	char *why;
	size_t why_len;
	int seen[R_COUNT];  /* each key's line in the record being read, 0 before it came */
} reading;

static const appcat_app *find_app(const appcat_app *apps, int n, const char *id)
{
	int i;

	for (i = 0; i < n; i++)
		if (!strcmp(apps[i].id, id)) return &apps[i];
	return NULL;
}

/* "app <id> <build> <version>": a record begins */
static appcat_result app_line(reading *r, char *v, int lineno)
{
	char *id = word(&v), *build = word(&v), *version = word(&v);
	appcat_app *a;
	int i;

	if (!id || !build || !version || v)
		return no(APPCAT_BAD, r->why, r->why_len, lineno, "an app line is app, an id, a build and a version");
	if (!zypack_id_ok(id))
		return no(APPCAT_BAD, r->why, r->why_len, lineno,
		          "the id is not 3 to 32 lower-case letters, digits and dashes, the first a letter");
	if (r->cat->napps >= APPCAT_APPS_MAX || r->cat->napps >= r->cap.apps)
		return no(APPCAT_BAD, r->why, r->why_len, lineno, "more than %d apps", APPCAT_APPS_MAX);
	if (find_app(r->apps, r->cat->napps, id))
		return no(APPCAT_BAD, r->why, r->why_len, lineno, "a second record of %s: an id is there once", id);
	a = &r->apps[r->cat->napps];
	memset(a, 0, sizeof *a);
	memset(r->seen, 0, sizeof r->seen);
	if (!zypack_number(build, ZYPACK_BUILD_MAX, &a->build))
		return no(APPCAT_BAD, r->why, r->why_len, lineno, "the build of %s is no whole number from 1 to %ld",
		          id, ZYPACK_BUILD_MAX);
	if (!zypack_version_ok(version))
		return no(APPCAT_BAD, r->why, r->why_len, lineno,
		          "the version of %s is not 1 to %d printable characters with no space", id, ZYPACK_VERSION_MAX);
	a->id = id;
	a->version = version;
	a->name = a->by = a->kind = a->what = a->line = a->runtime = a->folder = NONE;
	a->sha256 = a->url = a->license = a->source = NONE;
	a->icon.sha256 = a->icon.url = NONE;
	for (i = 0; i < ZYPACK_ASKS; i++) a->asks[i].what = a->asks[i].reason = NONE;
	for (i = 0; i < ZYPACK_NEEDS; i++) a->needs[i] = NONE;
	for (i = 0; i < APPCAT_SHOTS; i++) a->shots[i].sha256 = a->shots[i].url = NONE;
	for (i = 0; i < APPCAT_TESTED; i++) a->tested[i] = NONE;
	r->cat->napps++;
	return APPCAT_OK;
}

/* One line of the record being read: its key, and its value into the record */
static appcat_result record_line(reading *r, appcat_app *a, const char *key, char *v, int lineno)
{
	char *why = r->why;
	size_t why_len = r->why_len;
	char *w, *rest;
	long num;
	int k, i;

	for (k = 0; k < R_COUNT; k++)
		if (!strcmp(key, RKEYS[k].name)) break;
	if (k == R_COUNT) {
		/* A later level's key: read past, and counted */
		a->unknown++;
		if (!r->cat->unknown_line) r->cat->unknown_line = lineno;
		return APPCAT_OK;
	}
	if (!v) return no(APPCAT_BAD, why, why_len, lineno, "the %s line of %s has no value", key, a->id);
	if (!RKEYS[k].repeats && r->seen[k])
		return no(APPCAT_BAD, why, why_len, lineno, "a second %s line in the record of %s (the first is line %d)",
		          key, a->id, r->seen[k]);
	r->seen[k] = lineno;

	switch ((rkey)k) {
	case R_NAME:
		if (!text_ok(v, ZYPACK_NAME_CHARS))
			return no(APPCAT_BAD, why, why_len, lineno, "the name of %s is not 1 to %d characters", a->id,
			          ZYPACK_NAME_CHARS);
		a->name = v;
		return APPCAT_OK;
	case R_BY:
		if (!text_ok(v, ZYPACK_BY_CHARS))
			return no(APPCAT_BAD, why, why_len, lineno, "the by line of %s is not 1 to %d characters", a->id,
			          ZYPACK_BY_CHARS);
		a->by = v;
		return APPCAT_OK;
	case R_WHAT:
		if (!text_ok(v, ZYPACK_WHAT_CHARS))
			return no(APPCAT_BAD, why, why_len, lineno, "the what line of %s is not 1 to %d characters", a->id,
			          ZYPACK_WHAT_CHARS);
		a->what = v;
		return APPCAT_OK;
	case R_LINE:
		if (!text_ok(v, ZYPACK_LINE_CHARS))
			return no(APPCAT_BAD, why, why_len, lineno, "the line of %s for the store's list is not 1 to %d characters",
			          a->id, ZYPACK_LINE_CHARS);
		a->line = v;
		return APPCAT_OK;
	case R_KIND:
		if (!zypack_kind_ok(v))
			return no(APPCAT_BAD, why, why_len, lineno, "the kind of %s is not games, apps or tools", a->id);
		a->kind = v;
		return APPCAT_OK;
	case R_API:
		if (!zypack_number(v, r->cat->api, &num))
			return no(APPCAT_BAD, why, why_len, lineno,
			          "the api of %s is no level from 1 to the list's own, %d", a->id, r->cat->api);
		a->api = (int)num;
		return APPCAT_OK;
	case R_RUNTIME:
		if (!zypack_word_ok(v, ZYPACK_ID_MAX))
			return no(APPCAT_BAD, why, why_len, lineno,
			          "the runtime of %s is not native or a runtime's name in lower-case letters, digits and dashes", a->id);
		a->runtime = v;
		return APPCAT_OK;
	case R_ASKS:
		rest = v;
		w = word(&rest);
		if (!zypack_ask_ok(w))
			return no(APPCAT_BAD, why, why_len, lineno, "asks is rumble, lights, internet or card, then the reason (%s)", a->id);
		for (i = 0; i < a->nasks; i++)
			if (!strcmp(a->asks[i].what, w))
				return no(APPCAT_BAD, why, why_len, lineno, "a second asks %s line in the record of %s", w, a->id);
		if (!text_ok(rest, ZYPACK_REASON_CHARS))
			return no(APPCAT_BAD, why, why_len, lineno, "the reason %s asks for %s with is not 1 to %d characters",
			          a->id, w, ZYPACK_REASON_CHARS);
		a->asks[a->nasks].what = w;
		a->asks[a->nasks++].reason = rest;
		return APPCAT_OK;
	case R_FOLDER:
		if (!zypack_folder_ok(v))
			return no(APPCAT_BAD, why, why_len, lineno,
			          "the folder of %s is no card folder an app may name (plain words in Title Case, never the card's own)",
			          a->id);
		a->folder = v;
		return APPCAT_OK;
	case R_NEEDS:
		if (!zypack_word_ok(v, ZYPACK_NEED_MAX))
			return no(APPCAT_BAD, why, why_len, lineno,
			          "needs is one word in lower-case letters, digits and dashes, %d at most (%s)", ZYPACK_NEED_MAX, a->id);
		for (i = 0; i < a->nneeds; i++)
			if (!strcmp(a->needs[i], v))
				return no(APPCAT_BAD, why, why_len, lineno, "a second needs %s line in the record of %s", v, a->id);
		if (a->nneeds == ZYPACK_NEEDS)
			return no(APPCAT_BAD, why, why_len, lineno, "more than %d needs lines in the record of %s", ZYPACK_NEEDS, a->id);
		a->needs[a->nneeds++] = v;
		return APPCAT_OK;
	case R_SIZE:
		rest = v;
		w = word(&rest);
		if (!rest || strchr(rest, ' ') || !zypack_number(w, APPCAT_SIZE_MAX, &a->size) ||
		    !zypack_number(rest, APPCAT_SIZE_MAX, &a->on_card))
			return no(APPCAT_BAD, why, why_len, lineno,
			          "the size of %s is not two whole numbers from 1 to %ld: the pack's bytes, then its bytes on the card",
			          a->id, APPCAT_SIZE_MAX);
		return APPCAT_OK;
	case R_SHA256:
		if (!hex64(v))
			return no(APPCAT_BAD, why, why_len, lineno, "the sha256 of %s is not 64 hex digits (0-9, a-f)", a->id);
		a->sha256 = v;
		return APPCAT_OK;
	case R_URL:
		if (!zypack_https_ok(v, APPCAT_URL_MAX))
			return no(APPCAT_BAD, why, why_len, lineno,
			          "the url of %s is no address a pack comes from: https://, no space, %d bytes at most",
			          a->id, APPCAT_URL_MAX);
		a->url = v;
		return APPCAT_OK;
	case R_ICON:
		if (!file_words(v, APPCAT_PICTURE_MAX, &a->icon))
			return no(APPCAT_BAD, why, why_len, lineno,
			          "the icon of %s is not a sha256 of 64 hex digits, a size from 1 to %ld and an https:// address",
			          a->id, APPCAT_PICTURE_MAX);
		return APPCAT_OK;
	case R_SHOT:
		if (a->nshots == APPCAT_SHOTS)
			return no(APPCAT_BAD, why, why_len, lineno, "more than %d shot lines in the record of %s", APPCAT_SHOTS, a->id);
		if (!file_words(v, APPCAT_PICTURE_MAX, &a->shots[a->nshots])) {
			a->shots[a->nshots].sha256 = a->shots[a->nshots].url = NONE;
			return no(APPCAT_BAD, why, why_len, lineno,
			          "a shot of %s is not a sha256 of 64 hex digits, a size from 1 to %ld and an https:// address",
			          a->id, APPCAT_PICTURE_MAX);
		}
		a->nshots++;
		return APPCAT_OK;
	case R_TESTED:
		rest = v;
		while ((w = word(&rest))) {
			if (!zypack_word_ok(w, APPCAT_TESTED_MAX))
				return no(APPCAT_BAD, why, why_len, lineno,
				          "tested is the ids of handhelds, each in lower-case letters, digits and dashes (%s)", a->id);
			for (i = 0; i < a->ntested; i++)
				if (!strcmp(a->tested[i], w))
					return no(APPCAT_BAD, why, why_len, lineno, "%s is twice on the tested line of %s", w, a->id);
			if (a->ntested == APPCAT_TESTED)
				return no(APPCAT_BAD, why, why_len, lineno, "more than %d handhelds on the tested line of %s",
				          APPCAT_TESTED, a->id);
			a->tested[a->ntested++] = w;
		}
		return APPCAT_OK;
	case R_LICENSE:
		if (!zypack_license_ok(v))
			return no(APPCAT_BAD, why, why_len, lineno, "the license of %s is no SPDX name", a->id);
		a->license = v;
		return APPCAT_OK;
	case R_SOURCE:
		if (!zypack_https_ok(v, ZYPACK_SOURCE_MAX))
			return no(APPCAT_BAD, why, why_len, lineno,
			          "the source of %s is no repository's address: https://, no space, %d bytes at most",
			          a->id, ZYPACK_SOURCE_MAX);
		a->source = v;
		return APPCAT_OK;
	case R_BOARD:
		if (!zypack_number(v, ZYPACK_BUILD_MAX, &a->board))
			return no(APPCAT_BAD, why, why_len, lineno, "the board item of %s is no whole number from 1", a->id);
		return APPCAT_OK;
	case R_COUNT:
		break;
	}
	return APPCAT_BAD;
}

/* "end-app": the record is whole, or it is none */
static appcat_result record_ends(reading *r, appcat_app *a, int lineno)
{
	int k;

	for (k = 0; k < R_COUNT; k++)
		if (RKEYS[k].needed && !r->seen[k])
			return no(APPCAT_BAD, r->why, r->why_len, lineno, "the record of %s has no %s line, and every record has one",
			          a->id, RKEYS[k].name);
	if (!r->seen[R_API]) a->api = r->cat->api;
	return APPCAT_OK;
}

/* A line outside a record, after the first three */
static appcat_result list_line(reading *r, const char *key, char *v, int lineno)
{
	appcat *cat = r->cat;
	char *why = r->why;
	size_t why_len = r->why_len;
	int i;

	if (!strcmp(key, "runtime")) {
		appcat_runtime *rt = &r->runtimes[cat->nruntimes];
		char *name = word(&v);

		if (cat->nruntimes >= APPCAT_RUNTIMES_MAX || cat->nruntimes >= r->cap.runtimes)
			return no(APPCAT_BAD, why, why_len, lineno, "more than %d shared runtimes", APPCAT_RUNTIMES_MAX);
		if (!zypack_word_ok(name, ZYPACK_ID_MAX) || !strcmp(name, "native"))
			return no(APPCAT_BAD, why, why_len, lineno,
			          "a shared runtime's name is lower-case letters, digits and dashes, and never native");
		for (i = 0; i < cat->nruntimes; i++)
			if (!strcmp(r->runtimes[i].name, name))
				return no(APPCAT_BAD, why, why_len, lineno, "a second runtime %s line", name);
		if (!file_words(v, APPCAT_SIZE_MAX, &rt->file))
			return no(APPCAT_BAD, why, why_len, lineno,
			          "the runtime %s is not a sha256 of 64 hex digits, a size from 1 to %ld and an https:// address",
			          name, APPCAT_SIZE_MAX);
		rt->name = name;
		cat->nruntimes++;
		return APPCAT_OK;
	}
	if (!strcmp(key, "left")) {
		if (!zypack_id_ok(v)) return no(APPCAT_BAD, why, why_len, lineno, "left is followed by one app's id");
		if (cat->nleft >= APPCAT_LEFT_MAX || cat->nleft >= r->cap.left)
			return no(APPCAT_BAD, why, why_len, lineno, "more than %d left lines", APPCAT_LEFT_MAX);
		for (i = 0; i < cat->nleft; i++)
			if (!strcmp(r->left[i], v)) return no(APPCAT_BAD, why, why_len, lineno, "a second left %s line", v);
		r->left[cat->nleft++] = v;
		return APPCAT_OK;
	}
	if (!strcmp(key, "stop")) {
		appcat_stop *s = &r->stops[cat->nstops];
		char *id = word(&v), *build = word(&v);

		if (cat->nstops >= APPCAT_STOPS_MAX || cat->nstops >= r->cap.stops)
			return no(APPCAT_BAD, why, why_len, lineno, "more than %d stop lines", APPCAT_STOPS_MAX);
		if (!zypack_id_ok(id) || !build || !zypack_number(build, ZYPACK_BUILD_MAX, &s->build))
			return no(APPCAT_BAD, why, why_len, lineno, "a stop line is stop, an app's id, a build and the reason");
		for (i = 0; i < cat->nstops; i++)
			if (!strcmp(r->stops[i].id, id))
				return no(APPCAT_BAD, why, why_len, lineno,
				          "a second stop line for %s: one line an app, its build the newest that must not start", id);
		if (!text_ok(v, APPCAT_STOP_CHARS))
			return no(APPCAT_BAD, why, why_len, lineno, "the reason %s is stopped for is not 1 to %d characters",
			          id, APPCAT_STOP_CHARS);
		s->id = id;
		s->reason = v;
		cat->nstops++;
		return APPCAT_OK;
	}
	if (!strcmp(key, "end-app")) return no(APPCAT_BAD, why, why_len, lineno, "end-app with no app line before it");
	if (!strcmp(key, "sign")) return no(APPCAT_BAD, why, why_len, lineno, "a sign line before the end line");
	if (!strcmp(key, "zyper-catalog") || !strcmp(key, "seq") || !strcmp(key, "api"))
		return no(APPCAT_BAD, why, why_len, lineno, "a second %s line: it is one of the first three and no other", key);
	/* A later level's line: read past, and counted */
	cat->unknown++;
	if (!cat->unknown_line) cat->unknown_line = lineno;
	return APPCAT_OK;
}

/* What only the whole list can say */
static appcat_result whole(reading *r)
{
	appcat *cat = r->cat;
	int i, j;

	for (i = 0; i < cat->napps; i++) {
		const appcat_app *a = &r->apps[i];

		if (!strcmp(a->runtime, "native")) continue;
		for (j = 0; j < cat->nruntimes; j++)
			if (!strcmp(r->runtimes[j].name, a->runtime)) break;
		if (j == cat->nruntimes)
			return no(APPCAT_BAD, r->why, r->why_len, 0, "%s runs on the runtime %s, and the list has no such runtime",
			          a->id, a->runtime);
	}
	for (i = 0; i < cat->nleft; i++)
		if (find_app(r->apps, cat->napps, r->left[i]))
			return no(APPCAT_BAD, r->why, r->why_len, 0, "%s has a record and a left line: it is offered, or it left",
			          r->left[i]);
	for (i = 0; i < cat->nstops; i++)
		for (j = 0; j < cat->napps; j++)
			if (!strcmp(r->apps[j].id, r->stops[i].id) && r->apps[j].build <= r->stops[i].build)
				r->apps[j].stopped = true;
	return APPCAT_OK;
}

/* The list in buf, which is cut into its strings where it lies; the arrays
 * go into room. buf's last byte is a newline. */
static appcat_result read_list(char *buf, size_t len, int level, char *room, size_t room_len,
                               appcat *cat, char *why, size_t why_len)
{
	enum { BODY, IN_APP, ENDED, SIGNED } state = BODY;
	appcat_result res;
	appcat_app *a = NULL;
	reading r;
	size_t at = 0, pad;
	int lineno = 0;
	long num;

	memset(&r, 0, sizeof r);
	r.cat = cat;
	r.why = why;
	r.why_len = why_len;
	count(buf, len, &r.cap);
	if (r.cap.apps > APPCAT_APPS_MAX) return no(APPCAT_BAD, why, why_len, 0, "more than %d apps", APPCAT_APPS_MAX);
	if (r.cap.left > APPCAT_LEFT_MAX) return no(APPCAT_BAD, why, why_len, 0, "more than %d left lines", APPCAT_LEFT_MAX);
	if (r.cap.stops > APPCAT_STOPS_MAX) return no(APPCAT_BAD, why, why_len, 0, "more than %d stop lines", APPCAT_STOPS_MAX);
	if (r.cap.runtimes > APPCAT_RUNTIMES_MAX)
		return no(APPCAT_BAD, why, why_len, 0, "more than %d shared runtimes", APPCAT_RUNTIMES_MAX);
	pad = (ALIGN - ((uintptr_t)room & (ALIGN - 1))) & (ALIGN - 1);
	if (room_len < pad || room_len - pad < arrays_size(&r.cap))
		return no(APPCAT_ROOM, why, why_len, 0, "the block given to read it into is too small");
	r.apps = (appcat_app *)(void *)(room + pad);
	r.runtimes = (appcat_runtime *)(void *)(r.apps + r.cap.apps);
	r.stops = (appcat_stop *)(void *)(r.runtimes + r.cap.runtimes);
	r.left = (const char **)(void *)(r.stops + r.cap.stops);

	while (at < len) {
		char *line = buf + at, *nl = memchr(line, '\n', len - at), *v;
		size_t n = (size_t)(nl - line), k;

		lineno++;
		at += n + 1;
		if (n > APPCAT_LINE_MAX)
			return no(APPCAT_BAD, why, why_len, lineno, "it is %lu bytes long, and a line is %d at most",
			          (unsigned long)n, APPCAT_LINE_MAX);
		if (memchr(line, '\0', n)) return no(APPCAT_BAD, why, why_len, lineno, "it holds a NUL byte");
		if (memchr(line, '\r', n))
			return no(APPCAT_BAD, why, why_len, lineno, "it holds a CR: the list's lines end in LF alone");
		if (zypack_chars(line, n) < 0)
			return no(APPCAT_BAD, why, why_len, lineno,
			          "it holds bytes that are no text: not UTF-8, a control character, or one that turns the text around");
		if (n == 0) return no(APPCAT_BAD, why, why_len, lineno, "it is empty: the list has no empty line");
		if (line[0] == ' ' || line[n - 1] == ' ')
			return no(APPCAT_BAD, why, why_len, lineno, "it starts or ends with a space");
		*nl = '\0';
		if (state == SIGNED) return no(APPCAT_BAD, why, why_len, lineno, "text after the signature: sign is the last line");

		/* The first three lines, which say what the rest is */
		if (lineno == 1) {
			if (!strcmp(line, "zyper-catalog 1")) { cat->format = APPCAT_FORMAT; continue; }
			if (!strncmp(line, "zyper-catalog ", 14) && zypack_number(line + 14, ZYPACK_BUILD_MAX, &num))
				return no(APPCAT_NEWER, why, why_len, 1, "the list is format %ld, and this ZyperOS reads format %d: "
				          "it needs a newer ZyperOS", num, APPCAT_FORMAT);
			return no(APPCAT_BAD, why, why_len, 1,
			          "the first line is not \"zyper-catalog %d\": this is no list of the app store",
			          APPCAT_FORMAT);
		}
		if (lineno == 2) {
			if (strncmp(line, "seq ", 4) || !seq_number(line + 4, &cat->seq))
				return no(APPCAT_BAD, why, why_len, 2,
				          "the second line is not seq and a whole number from 1, 15 digits at most");
			continue;
		}
		if (lineno == 3) {
			if (strncmp(line, "api ", 4) || !zypack_number(line + 4, ZYPACK_API_MAX, &num))
				return no(APPCAT_BAD, why, why_len, 3, "the third line is not api and a level from 1 to %d", ZYPACK_API_MAX);
			if (num > level)
				return no(APPCAT_NEWER, why, why_len, 3, "the list is for API level %ld, and this ZyperOS has level %d: "
				          "it needs a newer ZyperOS", num, level);
			if (num < level)
				return no(APPCAT_BAD, why, why_len, 3, "the list is for API level %ld, and this ZyperOS reads level %d's: "
				          "another level's list lacks this one's stop lines", num, level);
			cat->api = (int)num;
			continue;
		}

		/* A keyword, then its value after one space */
		for (k = 0; k < n; k++) {
			char c = line[k];

			if (!((c >= 'a' && c <= 'z') || (k > 0 && ((c >= '0' && c <= '9') || c == '-')))) break;
		}
		if (k == 0 || (k < n && line[k] != ' '))
			return no(APPCAT_BAD, why, why_len, lineno,
			          "it does not start with a keyword: lower-case letters, digits and dashes, then a space");
		v = k < n ? line + k + 1 : NULL;
		line[k] = '\0';

		switch (state) {
		case ENDED:
			if (strcmp(line, "sign"))
				return no(APPCAT_BAD, why, why_len, lineno, "after the end line comes the sign line alone");
			{
				char *id = word(&v), *sig = word(&v);

				if (!id || !sig || v || !appcat_sign_ok(id, sig, strlen(sig)))
					return no(APPCAT_BAD, why, why_len, lineno,
					          "a sign line is sign, a key's id of 16 hex digits and a signature of 88 base64 characters");
				memcpy(cat->keyid, id, sizeof cat->keyid);
			}
			state = SIGNED;
			break;
		case IN_APP:
			if (!strcmp(line, "end-app")) {
				if (v) return no(APPCAT_BAD, why, why_len, lineno, "end-app stands alone on its line");
				if ((res = record_ends(&r, a, lineno)) != APPCAT_OK) return res;
				state = BODY;
				break;
			}
			if (list_keyword(line))
				return no(APPCAT_BAD, why, why_len, lineno, "the record of %s has no end-app before this %s line", a->id,
				          line);
			if ((res = record_line(&r, a, line, v, lineno)) != APPCAT_OK) return res;
			break;
		case BODY:
			if (!strcmp(line, "app")) {
				if ((res = app_line(&r, v, lineno)) != APPCAT_OK) return res;
				a = &r.apps[cat->napps - 1];
				state = IN_APP;
			} else if (!strcmp(line, "end")) {
				if (!v || (strcmp(v, "0") && !zypack_number(v, APPCAT_APPS_MAX, &num)))
					return no(APPCAT_BAD, why, why_len, lineno, "the end line is end and how many apps the list has");
				if (!strcmp(v, "0")) num = 0;
				if (num != cat->napps)
					return no(APPCAT_BAD, why, why_len, lineno, "the end line counts %ld apps, and the list has %d records",
					          num, cat->napps);
				state = ENDED;
			} else if ((res = list_line(&r, line, v, lineno)) != APPCAT_OK) {
				return res;
			}
			break;
		case SIGNED:
			break;
		}
	}
	if (lineno < 3)
		return no(APPCAT_BAD, why, why_len, 0, "it is cut short: a list starts with its format, its seq and its api");
	if (state == IN_APP)
		return no(APPCAT_BAD, why, why_len, 0, "the record of %s has no end-app: the list is cut short", a->id);
	if (state == BODY) return no(APPCAT_BAD, why, why_len, 0, "it has no end line: the list is cut short");
	if (state == ENDED) return no(APPCAT_BAD, why, why_len, 0, "it has no sign line after its end line: it is not signed");
	if ((res = whole(&r)) != APPCAT_OK) return res;
	cat->apps = r.apps;
	cat->runtimes = r.runtimes;
	cat->stops = r.stops;
	cat->left = r.left;
	return APPCAT_OK;
}

/* What every list is held to before a byte of it is copied or read */
static appcat_result sized(const char *text, size_t len, char *why, size_t why_len)
{
	if (!text || len == 0) return no(APPCAT_BAD, why, why_len, 0, "it is empty");
	if (len > APPCAT_FILE_MAX)
		return no(APPCAT_BAD, why, why_len, 0, "it is %lu bytes, and a list is %u at most",
		          (unsigned long)len, (unsigned)APPCAT_FILE_MAX);
	if (text[len - 1] != '\n')
		return no(APPCAT_BAD, why, why_len, 0, "its last line does not end with a new line: the list is cut short");
	return APPCAT_OK;
}

/* The list in buf into out, its arrays in room; a refused one leaves nothing */
static appcat_result read_whole(char *buf, size_t len, int level, char *room, size_t room_len,
                                appcat *out, char *why, size_t why_len)
{
	appcat_result res;

	memset(out, 0, sizeof *out);
	if (level < 1 || level > ZYPACK_API_MAX)
		return no(APPCAT_BAD, why, why_len, 0, "the handheld's API level is not 1 to %d", ZYPACK_API_MAX);
	res = read_list(buf, len, level, room, room_len, out, why, why_len);
	/* Half a list is none: nothing of a refused one is left to use */
	if (res != APPCAT_OK) memset(out, 0, sizeof *out);
	return res;
}

appcat_result appcat_parse(const char *text, size_t len, int level, void *arena, size_t arena_len,
                           appcat *out, char *why, size_t why_len)
{
	appcat_result res;
	char *copy;

	if (why && why_len) why[0] = '\0';
	if (!out) return APPCAT_BAD;
	memset(out, 0, sizeof *out);
	if ((res = sized(text, len, why, why_len)) != APPCAT_OK) return res;
	if (!arena || arena_len < len)
		return no(APPCAT_ROOM, why, why_len, 0, "the block given to read it into is too small");
	/* The text at the block's end, where it is cut into its strings, and
	 * the arrays before it */
	copy = (char *)arena + (arena_len - len);
	memcpy(copy, text, len);
	return read_whole(copy, len, level, arena, arena_len - len, out, why, why_len);
}

appcat_result appcat_parse_in(void *arena, size_t len, size_t arena_len, int level,
                              appcat *out, char *why, size_t why_len)
{
	appcat_result res;

	if (why && why_len) why[0] = '\0';
	if (!out) return APPCAT_BAD;
	memset(out, 0, sizeof *out);
	if (!arena || arena_len < len)
		return no(APPCAT_ROOM, why, why_len, 0, "the block given to read it into is too small");
	if ((res = sized(arena, len, why, why_len)) != APPCAT_OK) return res;
	return read_whole(arena, len, level, (char *)arena + len, arena_len - len, out, why, why_len);
}

long long appcat_seq(const char *text, size_t len, int level)
{
	static const char FIRST[] = "zyper-catalog 1\nseq ";
	char number[20], api[16];
	const char *s, *nl;
	long long seq;
	long num;
	size_t n;

	if (!text || len < sizeof FIRST - 1 || memcmp(text, FIRST, sizeof FIRST - 1)) return 0;
	s = text + sizeof FIRST - 1;
	len -= sizeof FIRST - 1;
	nl = memchr(s, '\n', len);
	if (!nl || (n = (size_t)(nl - s)) >= sizeof number) return 0;
	memcpy(number, s, n);
	number[n] = '\0';
	if (strlen(number) != n || !seq_number(number, &seq)) return 0;
	s = nl + 1;
	len -= n + 1;
	nl = memchr(s, '\n', len);
	if (!nl || (n = (size_t)(nl - s)) < 5 || n - 4 >= sizeof api || memcmp(s, "api ", 4)) return 0;
	memcpy(api, s + 4, n - 4);
	api[n - 4] = '\0';
	if (strlen(api) != n - 4 || !zypack_number(api, ZYPACK_API_MAX, &num) || num != level) return 0;
	return seq;
}

/* ---- what the store and an install ask of a list ----------------------------- */

const appcat_app *appcat_find(const appcat *cat, const char *id)
{
	return cat && id ? find_app(cat->apps, cat->napps, id) : NULL;
}

const appcat_runtime *appcat_runtime_of(const appcat *cat, const char *name)
{
	int i;

	if (!cat || !name) return NULL;
	for (i = 0; i < cat->nruntimes; i++)
		if (!strcmp(cat->runtimes[i].name, name)) return &cat->runtimes[i];
	return NULL;
}

bool appcat_stopped(const appcat *cat, const char *id, long build, const char **reason)
{
	int i;

	if (reason) *reason = NONE;
	if (!cat || !id) return false;
	for (i = 0; i < cat->nstops; i++)
		if (!strcmp(cat->stops[i].id, id) && build <= cat->stops[i].build) {
			if (reason) *reason = cat->stops[i].reason;
			return true;
		}
	return false;
}

bool appcat_left(const appcat *cat, const char *id)
{
	int i;

	if (!cat || !id) return false;
	for (i = 0; i < cat->nleft; i++)
		if (!strcmp(cat->left[i], id)) return true;
	return false;
}

const appcat_app *appcat_update_for(const appcat *cat, const char *id, long installed_build)
{
	const appcat_app *a = appcat_find(cat, id);

	return a && a->build > installed_build && !a->stopped ? a : NULL;
}

bool appcat_fits(const appcat_app *app, int level, const char *const *has, int nhas)
{
	int i, j;

	if (!app || app->stopped || app->api > level) return false;
	for (i = 0; i < app->nneeds; i++) {
		for (j = 0; j < nhas; j++)
			if (has && has[j] && !strcmp(app->needs[i], has[j])) break;
		if (j >= nhas) return false;
	}
	return true;
}
