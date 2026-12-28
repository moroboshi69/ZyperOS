/* SPDX-License-Identifier: GPL-3.0-only */
/* The reader of an app pack's zyper.manifest. src/zypack.h says the format
 * and every rule; tools/zypack-check.c holds this file to them. */
#include "zypack.h"
#include "cardown.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ---- the reason of a refusal ------------------------------------------------ */

/* A text cut by its buffer, back to a whole character */
static void whole_chars(char *s)
{
	size_t n = strlen(s), i = n;
	unsigned char lead;
	size_t need;

	while (i > 0 && ((unsigned char)s[i - 1] & 0xc0) == 0x80) i--;
	if (i == 0) { s[0] = '\0'; return; }
	lead = (unsigned char)s[i - 1];
	need = lead < 0x80 ? 1 : lead >= 0xf0 ? 4 : lead >= 0xe0 ? 3 : 2;
	if (need != n - (i - 1)) s[i - 1] = '\0';
}

#if defined(__GNUC__)
__attribute__((format(printf, 4, 5)))
#endif
static bool no(char *why, size_t n, int line, const char *fmt, ...)
{
	char what[ZYPACK_WHY_MAX];
	va_list ap;
	int got;

	if (!why || !n) return false;
	va_start(ap, fmt);
	got = vsnprintf(what, sizeof what, fmt, ap);
	va_end(ap);
	if (got < 0) what[0] = '\0';
	else if ((size_t)got >= sizeof what) whole_chars(what);
	if (line > 0) got = snprintf(why, n, "zyper.manifest line %d: %s", line, what);
	else got = snprintf(why, n, "zyper.manifest: %s", what);
	if (got < 0) why[0] = '\0';
	else if ((size_t)got >= n) whole_chars(why);
	return false;
}

/* A maker's own word inside a reason: its first QUOTE bytes, cut at a whole
 * character, with "..." for the rest */
#define QUOTE 40
static const char *quote(char buf[QUOTE + 4], const char *s, size_t n)
{
	size_t m = n > QUOTE ? QUOTE : n;

	while (m > 0 && m < n && ((unsigned char)s[m] & 0xc0) == 0x80) m--;
	memcpy(buf, s, m);
	strcpy(buf + m, m < n ? "..." : "");
	return buf;
}

/* ---- the bytes --------------------------------------------------------------- */

/* One character of UTF-8 at s, of the n bytes there (n at least 1): how
 * many bytes it is, 0 for bytes that are none. A longer form of a shorter
 * character, half of a UTF-16 pair and anything past U+10FFFF are none. */
static int utf8_char(const unsigned char *s, size_t n, uint32_t *cp)
{
	uint32_t c = s[0], least;
	int len, i;

	if (c < 0x80) { *cp = c; return 1; }
	if (c >= 0xc2 && c <= 0xdf) { len = 2; c &= 0x1f; least = 0x80; }
	else if (c >= 0xe0 && c <= 0xef) { len = 3; c &= 0x0f; least = 0x800; }
	else if (c >= 0xf0 && c <= 0xf4) { len = 4; c &= 0x07; least = 0x10000; }
	else return 0;
	if ((size_t)len > n) return 0;
	for (i = 1; i < len; i++) {
		if ((s[i] & 0xc0) != 0x80) return 0;
		c = (c << 6) | (s[i] & 0x3f);
	}
	if (c < least || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) return 0;
	*cp = c;
	return len;
}

/* A line's n bytes, before any of them is taken for text */
static bool bytes_ok(const char *line, size_t n, int lineno, char *why, size_t why_len)
{
	const unsigned char *s = (const unsigned char *)line;
	size_t i = 0;

	while (i < n) {
		uint32_t c;
		int len = utf8_char(s + i, n - i, &c);

		if (!len) return no(why, why_len, lineno, "it is not UTF-8 text at its byte %d", (int)i + 1);
		if (c == 0) return no(why, why_len, lineno, "it holds a NUL byte");
		if (c == '\t')
			return no(why, why_len, lineno, "it holds a tab: a key and its value have one space between them");
		if (c == '\r') return no(why, why_len, lineno, "it holds a CR that is not at its end");
		if (c < 0x20 || (c >= 0x7f && c <= 0x9f))
			return no(why, why_len, lineno, "it holds a control character (U+%04X)", (unsigned)c);
		if (c == 0xfeff && lineno == 1 && i == 0)
			return no(why, why_len, lineno, "the file starts with a byte order mark: save it as UTF-8 with none");
		if (c == 0xfeff || c == 0x2028 || c == 0x2029 || (c >= 0x202a && c <= 0x202e) ||
		    (c >= 0x2066 && c <= 0x2069))
			return no(why, why_len, lineno,
			          "it holds a character nobody sees, which turns the text around or breaks the line (U+%04X)",
			          (unsigned)c);
		i += (size_t)len;
	}
	return true;
}

/* How many characters a text that passed bytes_ok is */
static int chars(const char *s)
{
	int n = 0;

	for (; *s; s++)
		if (((unsigned char)*s & 0xc0) != 0x80) n++;
	return n;
}

/* ---- the values' rules ------------------------------------------------------- */

static bool lower(char c) { return c >= 'a' && c <= 'z'; }
static bool upper(char c) { return c >= 'A' && c <= 'Z'; }
static bool digit(char c) { return c >= '0' && c <= '9'; }

/* A word in an id's letters: a-z, 0-9 and "-", the first a letter */
static bool word_ok(const char *s, size_t least, size_t most)
{
	size_t n = strlen(s), i;

	if (n < least || n > most || !lower(s[0])) return false;
	for (i = 1; i < n; i++)
		if (!lower(s[i]) && !digit(s[i]) && s[i] != '-') return false;
	return true;
}

/* What is wrong with an id, as the rest of "the id X ..."; NULL for nothing */
static const char *id_wrong(const char *id)
{
	size_t n = strlen(id), i;

	for (i = 0; i < n; i++) {
		if (upper(id[i])) return "has a capital letter: an id is lower-case letters, digits and dashes";
		if (!lower(id[i]) && !digit(id[i]) && id[i] != '-')
			return "has a character that is no lower-case letter, digit or dash";
	}
	if (n < ZYPACK_ID_MIN) return "is shorter than 3 characters";
	if (n > ZYPACK_ID_MAX) return "is longer than 32 characters";
	if (!lower(id[0])) return "does not start with a letter";
	return NULL;
}

bool zypack_id_ok(const char *id)
{
	return id && !id_wrong(id);
}

/* What is wrong with a card folder's name, as the rest of "the folder X ..." */
static const char *folder_wrong(const char *name)
{
	size_t n = strlen(name), i;

	if (n == 0) return "has no name";
	if (name[0] == '.') return "starts with a dot: dot folders are the system's";
	for (i = 0; i < n; i++) {
		char c = name[i];

		if (!lower(c) && !upper(c) && !digit(c) && c != ' ')
			return "is not one plain name: letters, digits and spaces only";
		if (c == ' ' && (i == 0 || i == n - 1 || name[i - 1] == ' '))
			return "has a space at an end, or two in a row";
		if ((i == 0 || name[i - 1] == ' ') && lower(c))
			return "is not in Title Case: each word starts with a capital letter";
	}
	if (n > ZYPACK_FOLDER_MAX) return "is longer than 32 characters";
	/* The card's own folders at its top, by the one table of them
	 * (src/cardown.h) */
	if (cardown_top(name) != CARDOWN_PLAYER || cardown_shelf(name) || cardown_litter(name))
		return "is one of the card's own, never an app's";
	if (cardown_windows(name)) return "is a name Windows keeps for a device, so the card would not open there";
	return NULL;
}

bool zypack_folder_ok(const char *name)
{
	return name && !folder_wrong(name);
}

bool zypack_card_own(const char *name)
{
	/* The one table (src/cardown.h): what an app's box hides or keeps, a
	 * ZyperOS that System Update staged or set aside among them, the
	 * system's folders of the player's files, and a name Windows keeps */
	return !cardown_free(name);
}

/* What is wrong with a path inside the pack, as the rest of "exec X ..." */
static const char *path_wrong(const char *p)
{
	size_t n = strlen(p), i, part = 0;

	if (n == 0) return "is empty";
	if (n > ZYPACK_EXEC_MAX) return "is longer than 127 bytes";
	if (p[0] == '/') return "starts with a slash: it is a path inside the pack";
	for (i = 0; i <= n; i++) {
		char c = p[i];

		if (c == '/' || c == '\0') {
			size_t len = i - part;

			if (len == 0) return c ? "has an empty part (two slashes)" : "ends with a slash";
			if (len == 1 && p[part] == '.') return "has a \".\" part";
			if (len == 2 && p[part] == '.' && p[part + 1] == '.')
				return "has a \"..\" part: it stays inside the pack";
			part = i + 1;
		} else if (!lower(c) && !upper(c) && !digit(c) && c != '.' && c != '_' && c != '+' && c != '-') {
			return "has a character that is none of A-Z a-z 0-9 . _ + - and /";
		}
	}
	return NULL;
}

bool zypack_path_ok(const char *path)
{
	return path && !path_wrong(path);
}

static bool license_ok(const char *s)
{
	size_t n = strlen(s), i;

	if (n == 0 || n > ZYPACK_LICENSE_MAX) return false;
	for (i = 0; i < n; i++)
		if (!lower(s[i]) && !upper(s[i]) && !digit(s[i]) && s[i] != '.' && s[i] != '+' && s[i] != '-') return false;
	return lower(s[0]) || upper(s[0]) || digit(s[0]);
}

/* Printable ASCII with no space, n at most */
static bool ascii_word(const char *s, size_t most)
{
	size_t n = strlen(s), i;

	if (n == 0 || n > most) return false;
	for (i = 0; i < n; i++)
		if (s[i] < 0x21 || s[i] > 0x7e) return false;
	return true;
}

/* A whole number from 1 to most (999999999 at most), as people write one:
 * digits alone, the first not 0 */
static bool number(const char *s, long most, long *out)
{
	long v = 0;
	int i;

	if (s[0] < '1' || s[0] > '9') return false;
	for (i = 0; s[i]; i++) {
		if (!digit(s[i]) || i >= 9) return false;
		v = v * 10 + (s[i] - '0');
	}
	if (v > most) return false;
	*out = v;
	return true;
}

/* ---- the keys ---------------------------------------------------------------- */

typedef enum {
	K_ID, K_NAME, K_BY, K_KIND, K_WHAT, K_LINE, K_VERSION, K_BUILD, K_API, K_RUNTIME, K_EXEC,
	K_LICENSE, K_SOURCE, K_ASKS, K_FOLDER, K_MEMORY, K_CONTROL, K_NEEDS, K_COUNT
} zkey;

/* In the contract's order, which is the order a missing one is named in.
 * exec is needed or refused by the runtime, so it is neither here. */
static const struct {
	const char *name;
	bool needed, repeats;
} KEYS[K_COUNT] = {
	[K_ID]      = { "id",      true,  false },
	[K_NAME]    = { "name",    true,  false },
	[K_BY]      = { "by",      true,  false },
	[K_KIND]    = { "kind",    true,  false },
	[K_WHAT]    = { "what",    true,  false },
	[K_LINE]    = { "line",    true,  false },
	[K_VERSION] = { "version", true,  false },
	[K_BUILD]   = { "build",   true,  false },
	[K_API]     = { "api",     true,  false },
	[K_RUNTIME] = { "runtime", true,  false },
	[K_EXEC]    = { "exec",    false, false },
	[K_LICENSE] = { "license", true,  false },
	[K_SOURCE]  = { "source",  true,  false },
	[K_ASKS]    = { "asks",    false, true  },
	[K_FOLDER]  = { "folder",  false, false },
	[K_MEMORY]  = { "memory",  false, false },
	[K_CONTROL] = { "control", false, true  },
	[K_NEEDS]   = { "needs",   false, true  },
};

static const char *const ASKS[ZYPACK_ASKS] = { "rumble", "lights", "internet", "card" };

/* The buttons an app is given (docs/apps.md, "What an app can use"), by the
 * words the launcher's own tables have for them (src/inmodel.h,
 * src/controls.c), and the two sticks. MENU, the volume keys, brightness and
 * POWER never reach an app, so they are no control of one. */
static const char *const BUTTONS[ZYPACK_CONTROLS] = {
	"a", "b", "x", "y", "l1", "r1", "l2", "r2", "l3", "r3", "start", "select",
	"up", "down", "left", "right", "dpad", "lstick", "rstick",
};

/* Which of `list`'s n words the first w bytes of s are; -1 for none */
static int word_in(const char *const *list, int n, const char *s, size_t w)
{
	int i;

	for (i = 0; i < n; i++)
		if (strlen(list[i]) == w && !memcmp(s, list[i], w)) return i;
	return -1;
}

/* A value of people's words into its field, held to its count of characters */
static bool put_text(char *dst, size_t cap, const char *v, int most, const char *key,
                     int lineno, char *why, size_t why_len)
{
	int n = chars(v);

	if (n > most)
		return no(why, why_len, lineno, "the %s is %d characters, and the most is %d", key, n, most);
	snprintf(dst, cap, "%s", v);
	return true;
}

/* The first line: this format, another one, or no manifest at all */
static bool first_line(const char *line, char *why, size_t why_len)
{
	long other;

	if (!strcmp(line, "zyper-pack 1")) return true;
	if (!strncmp(line, "zyper-pack ", 11) && number(line + 11, ZYPACK_BUILD_MAX, &other))
		return no(why, why_len, 1, "the pack is format %ld, and this ZyperOS reads format %d: it is for a newer ZyperOS",
		          other, ZYPACK_FORMAT);
	return no(why, why_len, 1, "the first line is not \"zyper-pack %d\": this is no manifest of a ZyperOS pack",
	          ZYPACK_FORMAT);
}

/* One line after the first: its key, and its value into the struct. seen
 * has the line each key was on and ask_line the line each permission was
 * asked on, for "a second ... line"; a button there twice is found in the
 * struct. */
static bool one_line(const char *line, size_t n, int lineno, zypack_manifest *out,
                     int seen[K_COUNT], int ask_line[ZYPACK_ASKS], char *why, size_t why_len)
{
	char q[QUOTE + 4], q2[QUOTE + 4];
	const char *v;
	size_t k = 0, w;
	long num;
	int key, i, j;

	if (line[0] == ' ') return no(why, why_len, lineno, "it starts with a space");
	while (lower(line[k]) || digit(line[k]) || line[k] == '-') k++;
	if (k == 0 || !lower(line[0]))
		return no(why, why_len, lineno, "it does not start with a key: a key is lower-case letters, digits and dashes");
	if (line[k] != ' ' && line[k] != '\0') {
		uint32_t c;
		int len = utf8_char((const unsigned char *)line + k, n - k, &c);

		return no(why, why_len, lineno, "after its key \"%s\" comes \"%s\" and not a space",
		          quote(q, line, k), quote(q2, line + k, (size_t)len));
	}
	if (line[n - 1] == ' ') return no(why, why_len, lineno, "it ends with a space");

	if (k == 10 && !memcmp(line, "zyper-pack", 10))
		return no(why, why_len, lineno, "a second zyper-pack line: it is the first line and no other");
	for (key = 0; key < K_COUNT; key++)
		if (strlen(KEYS[key].name) == k && !memcmp(line, KEYS[key].name, k)) break;
	if (key == K_COUNT) {
		/* A later level's key, or one spelled wrong: read past, and counted */
		if (!out->unknown++) {
			out->unknown_line = lineno;
			memcpy(out->unknown_key, line, k < sizeof out->unknown_key ? k : sizeof out->unknown_key - 1);
		}
		return true;
	}

	if (line[k] == '\0') return no(why, why_len, lineno, "the %s line has no value", KEYS[key].name);
	v = line + k + 1;
	if (v[0] == ' ') return no(why, why_len, lineno, "the %s line has two spaces after its key", KEYS[key].name);
	if (!KEYS[key].repeats && seen[key])
		return no(why, why_len, lineno, "a second %s line (the first is line %d)", KEYS[key].name, seen[key]);
	seen[key] = lineno;
	n -= k + 1;

	switch ((zkey)key) {
	case K_ID: {
		const char *wrong = id_wrong(v);

		if (wrong) return no(why, why_len, lineno, "the id \"%s\" %s", quote(q, v, n), wrong);
		snprintf(out->id, sizeof out->id, "%s", v);
		return true;
	}
	case K_NAME:
		return put_text(out->name, sizeof out->name, v, ZYPACK_NAME_CHARS, "name", lineno, why, why_len);
	case K_BY:
		return put_text(out->by, sizeof out->by, v, ZYPACK_BY_CHARS, "by line's name", lineno, why, why_len);
	case K_WHAT:
		return put_text(out->what, sizeof out->what, v, ZYPACK_WHAT_CHARS, "what line's text", lineno, why, why_len);
	case K_LINE:
		return put_text(out->line, sizeof out->line, v, ZYPACK_LINE_CHARS, "line for the store's list",
		            lineno, why, why_len);
	case K_KIND:
		if (!zypack_kind_ok(v))
			return no(why, why_len, lineno, "kind is games, apps or tools, and not \"%s\"", quote(q, v, n));
		snprintf(out->kind, sizeof out->kind, "%s", v);
		return true;
	case K_VERSION:
		if (!ascii_word(v, ZYPACK_VERSION_MAX))
			return no(why, why_len, lineno,
			          "the version \"%s\" is not 1 to %d letters, digits and marks with no space",
			          quote(q, v, n), ZYPACK_VERSION_MAX);
		snprintf(out->version, sizeof out->version, "%s", v);
		return true;
	case K_BUILD:
		if (!number(v, ZYPACK_BUILD_MAX, &num))
			return no(why, why_len, lineno, "build is a whole number from 1 to %ld, and not \"%s\"",
			          ZYPACK_BUILD_MAX, quote(q, v, n));
		out->build = num;
		return true;
	case K_API:
		if (!number(v, ZYPACK_API_MAX, &num))
			return no(why, why_len, lineno, "api is a whole number from 1 to %d, and not \"%s\"",
			          ZYPACK_API_MAX, quote(q, v, n));
		out->api = (int)num;
		return true;
	case K_RUNTIME:
		if (!word_ok(v, 1, ZYPACK_ID_MAX))
			return no(why, why_len, lineno,
			          "runtime is native or a runtime's name in lower-case letters, digits and dashes, and not \"%s\"",
			          quote(q, v, n));
		snprintf(out->runtime, sizeof out->runtime, "%s", v);
		return true;
	case K_EXEC: {
		const char *wrong = path_wrong(v);

		if (wrong) return no(why, why_len, lineno, "exec \"%s\" %s", quote(q, v, n), wrong);
		snprintf(out->exec, sizeof out->exec, "%s", v);
		return true;
	}
	case K_LICENSE:
		if (!license_ok(v))
			return no(why, why_len, lineno,
			          "the license \"%s\" is no SPDX name: 1 to %d letters, digits, dots, dashes and \"+\"",
			          quote(q, v, n), ZYPACK_LICENSE_MAX);
		snprintf(out->license, sizeof out->license, "%s", v);
		return true;
	case K_SOURCE:
		if (!zypack_https_ok(v, ZYPACK_SOURCE_MAX))
			return no(why, why_len, lineno,
			          "source is the repository's address: https://, no space, %d bytes at most", ZYPACK_SOURCE_MAX);
		snprintf(out->source, sizeof out->source, "%s", v);
		return true;
	case K_ASKS:
		w = strcspn(v, " ");
		i = word_in(ASKS, ZYPACK_ASKS, v, w);
		if (i < 0 && w == 6 && !memcmp(v, "folder", 6))
			return no(why, why_len, lineno, "a card folder is named on a folder line of its own, not on an asks line");
		if (i < 0)
			return no(why, why_len, lineno, "asks is rumble, lights, internet or card, then the reason: \"%s\" is none of them",
			          quote(q, v, w));
		if (ask_line[i])
			return no(why, why_len, lineno, "a second asks %s line (the first is line %d)", ASKS[i], ask_line[i]);
		if (v[w] == '\0')
			return no(why, why_len, lineno, "asks %s has no reason after it: the handheld shows it", ASKS[i]);
		if (v[w + 1] == ' ') return no(why, why_len, lineno, "asks %s has two spaces before its reason", ASKS[i]);
		ask_line[i] = lineno;
		snprintf(out->asks[out->nasks].what, sizeof out->asks[0].what, "%s", ASKS[i]);
		return put_text(out->asks[out->nasks++].reason, sizeof out->asks[0].reason, v + w + 1,
		            ZYPACK_REASON_CHARS, "reason", lineno, why, why_len);
	case K_FOLDER: {
		const char *wrong = folder_wrong(v);

		if (wrong) return no(why, why_len, lineno, "the folder \"%s\" %s", quote(q, v, n), wrong);
		snprintf(out->folder, sizeof out->folder, "%s", v);
		return true;
	}
	case K_MEMORY:
		if (!number(v, ZYPACK_MEMORY_MAX, &num))
			return no(why, why_len, lineno, "memory is a whole number of MB from 1 to %d, and not \"%s\"",
			          ZYPACK_MEMORY_MAX, quote(q, v, n));
		out->memory = (int)num;
		return true;
	case K_CONTROL:
		w = strcspn(v, " ");
		i = word_in(BUTTONS, ZYPACK_CONTROLS, v, w);
		if (i < 0)
			return no(why, why_len, lineno,
			          "\"%s\" is no button an app has: a b x y l1 r1 l2 r2 l3 r3 start select up down left right "
			          "dpad lstick rstick", quote(q, v, w));
		for (j = 0; j < out->ncontrols; j++)
			if (!strcmp(out->controls[j].button, BUTTONS[i]))
				return no(why, why_len, lineno, "a second control %s line: a button is there once", BUTTONS[i]);
		if (v[w] == '\0') return no(why, why_len, lineno, "control %s does not say what the button does", BUTTONS[i]);
		if (v[w + 1] == ' ') return no(why, why_len, lineno, "control %s has two spaces after the button", BUTTONS[i]);
		snprintf(out->controls[out->ncontrols].button, sizeof out->controls[0].button, "%s", BUTTONS[i]);
		return put_text(out->controls[out->ncontrols++].does, sizeof out->controls[0].does, v + w + 1,
		            ZYPACK_DOES_CHARS, "text of a control", lineno, why, why_len);
	case K_NEEDS:
		if (!word_ok(v, 1, ZYPACK_NEED_MAX))
			return no(why, why_len, lineno,
			          "needs is one word in lower-case letters, digits and dashes, %d at most, and not \"%s\"",
			          ZYPACK_NEED_MAX, quote(q, v, n));
		for (i = 0; i < out->nneeds; i++)
			if (!strcmp(out->needs[i], v)) return no(why, why_len, lineno, "a second needs %s line", v);
		if (out->nneeds == ZYPACK_NEEDS)
			return no(why, why_len, lineno, "more than %d needs lines", ZYPACK_NEEDS);
		snprintf(out->needs[out->nneeds++], sizeof out->needs[0], "%s", v);
		return true;
	case K_COUNT:
		break;
	}
	return false;
}

static bool parse(const char *text, size_t len, zypack_manifest *out, char *why, size_t why_len)
{
	int seen[K_COUNT] = { 0 }, ask_line[ZYPACK_ASKS] = { 0 };
	size_t at = 0;
	int lineno = 0, key;

	if (!text || len == 0) return no(why, why_len, 0, "the file is empty");
	if (len > ZYPACK_FILE_MAX)
		return no(why, why_len, 0, "the file is %lu bytes, and a manifest is %d at most",
		          (unsigned long)len, ZYPACK_FILE_MAX);
	while (at < len) {
		char line[ZYPACK_LINE_MAX + 1];
		const char *end = memchr(text + at, '\n', len - at);
		size_t n = end ? (size_t)(end - (text + at)) : len - at;

		lineno++;
		/* CRLF is a line end too: a manifest written on Windows reads the same */
		if (end && n > 0 && text[at + n - 1] == '\r') n--;
		if (n > ZYPACK_LINE_MAX)
			return no(why, why_len, lineno, "it is %lu bytes long, and a line is %d at most",
			          (unsigned long)n, ZYPACK_LINE_MAX);
		memcpy(line, text + at, n);
		line[n] = '\0';
		if (!bytes_ok(line, n, lineno, why, why_len)) return false;
		if (!end)
			return no(why, why_len, lineno, "the last line does not end with a new line: the file may be cut short");
		at = (size_t)(end - text) + 1;
		if (n == 0) return no(why, why_len, lineno, "it is empty: a manifest has no empty line");
		if (lineno == 1) {
			if (!first_line(line, why, why_len)) return false;
			out->format = ZYPACK_FORMAT;
		} else if (!one_line(line, n, lineno, out, seen, ask_line, why, why_len)) {
			return false;
		}
	}

	for (key = 0; key < K_COUNT; key++)
		if (KEYS[key].needed && !seen[key])
			return no(why, why_len, 0, "it has no %s line, and every manifest has one", KEYS[key].name);
	if (!strcmp(out->runtime, "native") && !seen[K_EXEC])
		return no(why, why_len, 0, "it has no exec line, and runtime native needs the program's path");
	if (strcmp(out->runtime, "native") && seen[K_EXEC])
		return no(why, why_len, seen[K_EXEC], "exec is for runtime native alone: %s starts its own games", out->runtime);
	return true;
}

bool zypack_parse(const char *text, size_t len, zypack_manifest *out, char *why, size_t why_len)
{
	if (why && why_len) why[0] = '\0';
	memset(out, 0, sizeof *out);
	if (parse(text, len, out, why, why_len)) return true;
	/* Half a manifest is none: nothing of a refused file is left to use */
	memset(out, 0, sizeof *out);
	return false;
}

/* ---- what it asks for -------------------------------------------------------- */

bool zypack_asks(const zypack_manifest *m, const char *what)
{
	int i;

	if (!m || !what) return false;
	if (!strcmp(what, "folder")) return m->folder[0] != '\0';
	for (i = 0; i < m->nasks && i < ZYPACK_ASKS; i++)
		if (!strcmp(m->asks[i].what, what)) return true;
	return false;
}

bool zypack_asks_more(const zypack_manifest *on_card, const zypack_manifest *update,
                      char *more, size_t more_len)
{
	static const char *const THINGS[] = { "rumble", "lights", "internet", "card", "folder" };
	size_t used = 0, i;
	bool any = false, full = false;

	if (more && more_len) more[0] = '\0';
	for (i = 0; i < sizeof THINGS / sizeof THINGS[0]; i++) {
		size_t w = strlen(THINGS[i]);

		if (!zypack_asks(update, THINGS[i])) continue;
		if (zypack_asks(on_card, THINGS[i]) &&
		    (i != 4 || cardown_same(on_card->folder, update->folder)))
			continue;
		any = true;
		if (!more || full || used + (used ? 1 : 0) + w + 1 > more_len) { full = true; continue; }
		if (used) more[used++] = ' ';
		memcpy(more + used, THINGS[i], w + 1);
		used += w;
	}
	return any;
}

/* ---- one value each, for the catalog's list ---------------------------------- */

long zypack_chars(const char *s, size_t n)
{
	size_t i = 0;
	long count = 0;

	if (!s) return -1;
	while (i < n) {
		uint32_t c;
		int len = utf8_char((const unsigned char *)s + i, n - i, &c);

		if (!len || c < 0x20 || (c >= 0x7f && c <= 0x9f) || c == 0xfeff || c == 0x2028 || c == 0x2029 ||
		    (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069))
			return -1;
		i += (size_t)len;
		count++;
	}
	return count;
}

bool zypack_word_ok(const char *s, size_t most)
{
	return s && word_ok(s, 1, most);
}

bool zypack_number(const char *s, long most, long *out)
{
	return s && out && number(s, most, out);
}

bool zypack_kind_ok(const char *kind)
{
	return kind && (!strcmp(kind, "games") || !strcmp(kind, "apps") || !strcmp(kind, "tools"));
}

bool zypack_ask_ok(const char *what)
{
	return what && word_in(ASKS, ZYPACK_ASKS, what, strlen(what)) >= 0;
}

bool zypack_version_ok(const char *version)
{
	return version && ascii_word(version, ZYPACK_VERSION_MAX);
}

bool zypack_license_ok(const char *license)
{
	return license && license_ok(license);
}

bool zypack_https_ok(const char *url, size_t most)
{
	return url && !strncmp(url, "https://", 8) && url[8] != '\0' && url[8] != '/' && ascii_word(url, most);
}
