/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-zypack, and the command a maker and the catalog's robot run on
 * a manifest:
 *
 *     build-native/zypack-check              the check
 *     build-native/zypack-check FILE         FILE as a zyper.manifest: "OK"
 *                                            and 0, or the reason and 1
 *
 * The check holds the reader of an app pack's zyper.manifest (src/zypack.h)
 * to its header:
 *
 * 1. Manifests it reads, every field compared: the contract's own example
 *    (docs/apps.md), one with nothing but the keys every manifest has, and a
 *    runtime's game written on Windows (CRLF), its keys in another order,
 *    its words not English, with a card folder and a key of a later level.
 * 2. Every limit at its edge: a manifest with each value at its longest or
 *    largest is read, and with any one of them a step over it is refused
 *    with that value named; a line of 255 bytes and a file of 8192, and
 *    each a byte over.
 * 3. Manifests it refuses, each with the line and the words of its reason:
 *    a key left out, a key twice, and each value's own rules.
 * 4. Bytes that are no text: nothing, a NUL, a tab, a control character,
 *    what is not UTF-8 in each way there is, a byte order mark, a character
 *    that turns the text around; a first line of another format, and of
 *    another kind of file.
 * 5. The pieces others use: an id, a card folder (every folder of the
 *    card's own in any case), a path, what an app asks for, and what an
 *    update asks for that the version on the card does not.
 * 6. The reason: whole in ZYPACK_WHY_MAX bytes, cut at a whole character in
 *    fewer, nothing written with no room, and a refused file's struct zero.
 * 7. Six thousand changed copies of a good manifest, the same ones every
 *    run: bits turned, bytes put in and taken out, lines cut, doubled,
 *    moved and removed, the file cut short and doubled. Each is given in a
 *    block of exactly its size, with no NUL after it, and the reason's
 *    block is exact too, so under the address sanitizer a read or a write
 *    one byte past either fails; what is read holds every rule, and what is
 *    refused has a reason.
 * 8. The command: OK for a good file, the reason for a bad one, a key it
 *    does not know refused (to a maker it is a key spelled wrong), a file
 *    too big, a file that is not there. */
#include "zypack.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;

static void check(int ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}

/* ---- two manifests, field by field ---------------------------------------------- */

#define STR(f)                                                                  \
	do {                                                                        \
		if (strcmp(got->f, want->f)) {                                          \
			printf("       %s: \"%s\", not \"%s\"\n", #f, got->f, want->f);     \
			same = 0;                                                           \
		}                                                                       \
	} while (0)
#define NUM(f)                                                                  \
	do {                                                                        \
		if (got->f != want->f) {                                                \
			printf("       %s: %ld, not %ld\n", #f, (long)got->f, (long)want->f); \
			same = 0;                                                           \
		}                                                                       \
	} while (0)

static int same_manifest(const zypack_manifest *got, const zypack_manifest *want)
{
	int same = 1, i;

	NUM(format); STR(id); STR(name); STR(by); STR(kind); STR(what); STR(line); STR(version);
	NUM(build); NUM(api); STR(runtime); STR(exec); STR(license); STR(source);
	NUM(nasks);
	for (i = 0; i < ZYPACK_ASKS; i++) { STR(asks[i].what); STR(asks[i].reason); }
	STR(folder); NUM(memory);
	NUM(ncontrols);
	for (i = 0; i < ZYPACK_CONTROLS; i++) { STR(controls[i].button); STR(controls[i].does); }
	NUM(nneeds);
	for (i = 0; i < ZYPACK_NEEDS; i++) STR(needs[i]);
	NUM(unknown); NUM(unknown_line); STR(unknown_key);
	return same;
}

static const zypack_manifest ZERO;

/* ---- 1. manifests it reads --------------------------------------------------------- */

/* The keys every manifest has, a line each: lines 2 to 14 */
#define REST \
	"name Block Drop\n" \
	"by kaori\n" \
	"kind games\n" \
	"what Puzzle game\n" \
	"line Falling blocks, forty lines, one more try.\n" \
	"version 3.2.0\n" \
	"build 32\n" \
	"api 1\n" \
	"runtime native\n" \
	"exec bin/aarch64/block-drop\n" \
	"license GPL-3.0-or-later\n" \
	"source https://git.example.org/kaori/block-drop\n"
#define LEAST "zyper-pack 1\n" "id block-drop\n" REST
#define LEAST_LINES 14

/* docs/apps.md's example, as it is there */
static const char CONTRACT[] =
	LEAST
	"asks rumble When a line clears\n"
	"asks lights They count your lines\n"
	"memory 192\n"
	"control a Rotate\n"
	"control b Drop\n";

static const char GAME[] =
	"zyper-pack 1\r\n"
	"source https://code.example.net/ana/leitor\r\n"
	"license MIT\r\n"
	"runtime godot-4\r\n"
	"api 3\r\n"
	"build 107\r\n"
	"version 2.0-rc.1+b7\r\n"
	"line L\xc3\xaa mang\xc3\xa1s e quadrinhos do cart\xc3\xa3o.\r\n"
	"what Leitor\r\n"
	"kind apps\r\n"
	"by \xe9\xa6\x99\xe7\xb9\x94\r\n"
	"name Leitor de Mang\xc3\xa1\r\n"
	"id leitor-2\r\n"
	"folder Comic Books\r\n"
	"needs stick\r\n"
	"needs touch-2\r\n"
	"achievement first-page Read a page\r\n"
	"asks internet Para baixar cap\xc3\xadtulos novos\r\n"
	"control dpad Virar a p\xc3\xa1gina\r\n"
	"control lstick Mover\r\n"
	"link-cable\r\n";

static const struct {
	const char *what, *text;
	zypack_manifest want;
} READS[] = {
	{ "the contract's own example, every field", CONTRACT, {
		.format = 1, .id = "block-drop", .name = "Block Drop", .by = "kaori", .kind = "games",
		.what = "Puzzle game", .line = "Falling blocks, forty lines, one more try.",
		.version = "3.2.0", .build = 32, .api = 1, .runtime = "native",
		.exec = "bin/aarch64/block-drop", .license = "GPL-3.0-or-later",
		.source = "https://git.example.org/kaori/block-drop",
		.asks = { { "rumble", "When a line clears" }, { "lights", "They count your lines" } }, .nasks = 2,
		.memory = 192,
		.controls = { { "a", "Rotate" }, { "b", "Drop" } }, .ncontrols = 2,
	} },
	{ "nothing but the keys every manifest has: it asks for nothing", LEAST, {
		.format = 1, .id = "block-drop", .name = "Block Drop", .by = "kaori", .kind = "games",
		.what = "Puzzle game", .line = "Falling blocks, forty lines, one more try.",
		.version = "3.2.0", .build = 32, .api = 1, .runtime = "native",
		.exec = "bin/aarch64/block-drop", .license = "GPL-3.0-or-later",
		.source = "https://git.example.org/kaori/block-drop",
	} },
	{ "a runtime's game with CRLF line ends, its keys in another order, UTF-8 words, a card folder, "
	  "and two keys of a later level read past", GAME, {
		.format = 1, .id = "leitor-2", .name = "Leitor de Mang\xc3\xa1", .by = "\xe9\xa6\x99\xe7\xb9\x94",
		.kind = "apps", .what = "Leitor", .line = "L\xc3\xaa mang\xc3\xa1s e quadrinhos do cart\xc3\xa3o.",
		.version = "2.0-rc.1+b7", .build = 107, .api = 3, .runtime = "godot-4", .exec = "",
		.license = "MIT", .source = "https://code.example.net/ana/leitor",
		.asks = { { "internet", "Para baixar cap\xc3\xadtulos novos" } }, .nasks = 1,
		.folder = "Comic Books",
		.controls = { { "dpad", "Virar a p\xc3\xa1gina" }, { "lstick", "Mover" } }, .ncontrols = 2,
		.needs = { "stick", "touch-2" }, .nneeds = 2,
		.unknown = 2, .unknown_line = 17, .unknown_key = "achievement",
	} },
};

static void reads(void)
{
	size_t i;

	printf("manifests it reads\n");
	for (i = 0; i < sizeof READS / sizeof READS[0]; i++) {
		zypack_manifest m;
		char why[ZYPACK_WHY_MAX];
		int ok = zypack_parse(READS[i].text, strlen(READS[i].text), &m, why, sizeof why);

		if (!ok) printf("       refused: %s\n", why);
		check(ok && why[0] == '\0' && same_manifest(&m, &READS[i].want), READS[i].what);
	}
}

/* ---- 2. every limit at its edge ---------------------------------------------------- */

/* How long or how large each value of a made manifest is */
enum {
	Z_ID, Z_NAME, Z_BY, Z_WHAT, Z_LINE, Z_VERSION, Z_EXEC, Z_LICENSE, Z_SOURCE, Z_REASON, Z_FOLDER, Z_DOES,
	Z_NEED, Z_NEEDS, Z_BUILD, Z_API, Z_MEMORY, Z_COUNT
};
typedef long sizes[Z_COUNT];

static const sizes MOST = {
	[Z_ID] = ZYPACK_ID_MAX, [Z_NAME] = ZYPACK_NAME_CHARS, [Z_BY] = ZYPACK_BY_CHARS, [Z_WHAT] = ZYPACK_WHAT_CHARS,
	[Z_LINE] = ZYPACK_LINE_CHARS, [Z_VERSION] = ZYPACK_VERSION_MAX, [Z_EXEC] = ZYPACK_EXEC_MAX,
	[Z_LICENSE] = ZYPACK_LICENSE_MAX, [Z_SOURCE] = ZYPACK_SOURCE_MAX, [Z_REASON] = ZYPACK_REASON_CHARS,
	[Z_FOLDER] = ZYPACK_FOLDER_MAX, [Z_DOES] = ZYPACK_DOES_CHARS, [Z_NEED] = ZYPACK_NEED_MAX,
	[Z_NEEDS] = ZYPACK_NEEDS, [Z_BUILD] = ZYPACK_BUILD_MAX, [Z_API] = ZYPACK_API_MAX, [Z_MEMORY] = ZYPACK_MEMORY_MAX,
};

static char *put(char *p, const char *s)
{
	size_t n = strlen(s);

	memcpy(p, s, n);
	return p + n;
}

static char *put_times(char *p, const char *s, long times)
{
	while (times-- > 0) p = put(p, s);
	return p;
}

static char *put_number(char *p, const char *before, long n)
{
	char text[64];

	snprintf(text, sizeof text, "%s%ld", before, n);
	return put(p, text);
}

/* A character of four bytes: the longest UTF-8 has */
#define FOUR "\xf0\x9f\x8e\xae"

static const char *const BUTTONS[ZYPACK_CONTROLS] = {
	"a", "b", "x", "y", "l1", "r1", "l2", "r2", "l3", "r3", "start", "select",
	"up", "down", "left", "right", "dpad", "lstick", "rstick",
};

/* A manifest with every key, every permission and every button, each value
 * as long or as large as z says, in characters of four bytes where a value
 * is people's words. A reason's 61st character is one byte, so that the
 * line stays within a line's 255. buf holds 3 * ZYPACK_FILE_MAX. */
static size_t make(char *buf, const sizes z)
{
	static const char *const ASKS[] = { "rumble", "lights", "internet", "card" };
	char *p = buf;
	int i;

	p = put(p, "zyper-pack 1\nid ");
	p = put_times(p, "a", z[Z_ID]);
	p = put(p, "\nname ");
	p = put_times(p, FOUR, z[Z_NAME]);
	p = put(p, "\nby ");
	p = put_times(p, FOUR, z[Z_BY]);
	p = put(p, "\nkind tools\nwhat ");
	p = put_times(p, FOUR, z[Z_WHAT]);
	p = put(p, "\nline ");
	p = put_times(p, FOUR, z[Z_LINE]);
	p = put(p, "\nversion ");
	p = put_times(p, "9", z[Z_VERSION]);
	p = put_number(p, "\nbuild ", z[Z_BUILD]);
	p = put_number(p, "\napi ", z[Z_API]);
	p = put(p, "\nruntime native\nexec bin/");
	p = put_times(p, "x", z[Z_EXEC] - 4);
	p = put(p, "\nlicense ");
	p = put_times(p, "L", z[Z_LICENSE]);
	p = put(p, "\nsource https://");
	p = put_times(p, "h", z[Z_SOURCE] - 8);
	for (i = 0; i < ZYPACK_ASKS; i++) {
		p = put(p, "\nasks ");
		p = put(p, ASKS[i]);
		p = put(p, " ");
		p = put_times(p, FOUR, z[Z_REASON] < ZYPACK_REASON_CHARS ? z[Z_REASON] : ZYPACK_REASON_CHARS);
		p = put_times(p, "!", z[Z_REASON] - ZYPACK_REASON_CHARS);
	}
	p = put(p, "\nfolder B");
	p = put_times(p, "o", z[Z_FOLDER] - 1);
	p = put_number(p, "\nmemory ", z[Z_MEMORY]);
	for (i = 0; i < ZYPACK_CONTROLS; i++) {
		p = put(p, "\ncontrol ");
		p = put(p, BUTTONS[i]);
		p = put(p, " ");
		p = put_times(p, FOUR, z[Z_DOES]);
	}
	for (i = 0; i < z[Z_NEEDS]; i++) {
		char first[2] = { (char)('a' + i), '\0' };

		p = put(p, "\nneeds ");
		p = put(p, first);
		p = put_times(p, "n", z[Z_NEED] - 1);
	}
	p = put(p, "\n");
	return (size_t)(p - buf);
}

static void refused_with(const char *text, size_t len, const char *w1, const char *w2, const char *what);

static void limits(void)
{
	static char buf[3 * ZYPACK_FILE_MAX];
	static const struct {
		const char *what, *w1, *w2;
		int z;
	} OVER[] = {
		{ "an id of 33", "the id", "longer than 32 characters", Z_ID },
		{ "a name of 25 characters", "the name is 25 characters", NULL, Z_NAME },
		{ "a by of 33 characters", "by line", "33 characters", Z_BY },
		{ "a what of 25 characters", "what line", "25 characters", Z_WHAT },
		{ "a line of 61 characters", "line for the store's list", "61 characters", Z_LINE },
		{ "a version of 17", "the version", "is not 1 to 16", Z_VERSION },
		{ "an exec of 128 bytes", "exec", "longer than 127 bytes", Z_EXEC },
		{ "a license of 65", "the license", "SPDX", Z_LICENSE },
		{ "a source of 201 bytes", "source", "200 bytes at most", Z_SOURCE },
		{ "a reason of 61 characters", "the reason is 61 characters", NULL, Z_REASON },
		{ "a folder of 33", "the folder", "longer than 32 characters", Z_FOLDER },
		{ "a control's text of 25 characters", "text of a control", "25 characters", Z_DOES },
		{ "a need of 17", "needs is one word", "16 at most", Z_NEED },
		{ "nine needs lines", "more than 8 needs lines", NULL, Z_NEEDS },
		{ "build 1000000000", "build is a whole number", "\"1000000000\"", Z_BUILD },
		{ "api 1000", "api is a whole number", "\"1000\"", Z_API },
		{ "memory 4097", "memory is a whole number", "\"4097\"", Z_MEMORY },
	};
	zypack_manifest m;
	char why[ZYPACK_WHY_MAX];
	size_t n, i, k;
	int ok;

	printf("every limit at its edge\n");
	n = make(buf, MOST);
	ok = zypack_parse(buf, n, &m, why, sizeof why);
	if (!ok) printf("       refused: %s\n", why);
	check(ok && strlen(m.id) == ZYPACK_ID_MAX && strlen(m.name) == 4 * ZYPACK_NAME_CHARS &&
	      strlen(m.by) == 4 * ZYPACK_BY_CHARS && strlen(m.what) == 4 * ZYPACK_WHAT_CHARS &&
	      strlen(m.line) == 4 * ZYPACK_LINE_CHARS && strlen(m.version) == ZYPACK_VERSION_MAX &&
	      m.build == ZYPACK_BUILD_MAX && m.api == ZYPACK_API_MAX && strlen(m.exec) == ZYPACK_EXEC_MAX &&
	      strlen(m.license) == ZYPACK_LICENSE_MAX && strlen(m.source) == ZYPACK_SOURCE_MAX &&
	      m.nasks == ZYPACK_ASKS && strlen(m.asks[2].reason) == 4 * ZYPACK_REASON_CHARS &&
	      strlen(m.folder) == ZYPACK_FOLDER_MAX && m.memory == ZYPACK_MEMORY_MAX &&
	      m.ncontrols == ZYPACK_CONTROLS && strlen(m.controls[ZYPACK_CONTROLS - 1].does) == 4 * ZYPACK_DOES_CHARS &&
	      m.nneeds == ZYPACK_NEEDS && strlen(m.needs[ZYPACK_NEEDS - 1]) == ZYPACK_NEED_MAX && m.unknown == 0,
	      "every value at its longest or largest, every permission and every button: read whole");
	printf("       it is %lu bytes, its longest line an asks line of 254\n", (unsigned long)n);
	for (i = 0; i < sizeof OVER / sizeof OVER[0]; i++) {
		sizes z;

		memcpy(z, MOST, sizeof z);
		z[OVER[i].z]++;
		n = make(buf, z);
		refused_with(buf, n, OVER[i].w1, OVER[i].w2, OVER[i].what);
	}

	/* A line of 255 bytes and one of 256: a key of a later level, so that
	 * only its length is looked at */
	for (k = ZYPACK_LINE_MAX; k <= ZYPACK_LINE_MAX + 1; k++) {
		char *p = put(buf, LEAST);

		p = put(p, "later ");
		p = put_times(p, "a", (long)k - 6);
		p = put(p, "\n");
		ok = zypack_parse(buf, (size_t)(p - buf), &m, why, sizeof why);
		if (k == ZYPACK_LINE_MAX) check(ok && m.unknown == 1, "a line of 255 bytes is read");
		else check(!ok && strstr(why, "line 15") && strstr(why, "256 bytes long"), "a line of 256 is refused, by its number");
	}

	/* A file of 8192 bytes and one of 8193, filled with such lines */
	for (k = ZYPACK_FILE_MAX; k <= ZYPACK_FILE_MAX + 1; k++) {
		char *p = put(buf, LEAST);
		size_t left = k - strlen(LEAST);

		while (left >= 300) {
			p = put(p, "later ");
			p = put_times(p, "a", 93);
			p = put(p, "\n");
			left -= 100;
		}
		for (i = 0; i < 2; i++) {
			size_t part = i ? left : left / 2;

			p = put(p, "later ");
			p = put_times(p, "a", (long)part - 7);
			p = put(p, "\n");
			left -= part;
		}
		ok = zypack_parse(buf, (size_t)(p - buf), &m, why, sizeof why);
		if (k == ZYPACK_FILE_MAX) check((size_t)(p - buf) == k && ok, "a file of 8192 bytes is read");
		else check((size_t)(p - buf) == k && !ok && strstr(why, "8193 bytes"), "a file of 8193 is refused, by its size");
	}
}

/* ---- 3. manifests it refuses ------------------------------------------------------- */

/* Refused, with these words in the reason, the struct left zero */
static void refused_with(const char *text, size_t len, const char *w1, const char *w2, const char *what)
{
	zypack_manifest m;
	char why[ZYPACK_WHY_MAX] = "";
	int ok = zypack_parse(text, len, &m, why, sizeof why);
	int good = !ok && !strncmp(why, "zyper.manifest", 14) && strstr(why, w1) && (!w2 || strstr(why, w2)) &&
	           same_manifest(&m, &ZERO);

	if (!good) printf("       %s: %s\n", ok ? "read" : "said", ok ? "(no reason)" : why);
	check(good, what);
}

/* LEAST with its line `find` (a whole line, its "\n" too) made `put`; with no
 * `find`, `put` after its last line, which is then line 15 */
static size_t changed(char *buf, const char *find, const char *with)
{
	static const char least[] = LEAST;
	const char *at = find ? strstr(least, find) : least + sizeof least - 1;
	char *p = buf;

	if (!at) { printf("  FAIL the check's own table: no line \"%s\"\n", find); fails++; at = least; find = ""; }
	memcpy(p, least, (size_t)(at - least));
	p += at - least;
	p = put(p, with);
	p = put(p, at + (find ? strlen(find) : 0));
	return (size_t)(p - buf);
}

/* LEAST's lines that the rows below change */
#define L_ID      "id block-drop\n"
#define L_NAME    "name Block Drop\n"
#define L_LINE    "line Falling blocks, forty lines, one more try.\n"
#define L_EXEC    "exec bin/aarch64/block-drop\n"
#define L_LICENSE "license GPL-3.0-or-later\n"
#define L_SOURCE  "source https://git.example.org/kaori/block-drop\n"

static const struct {
	const char *what, *find, *with, *w1, *w2;
} REFUSED[] = {
	/* the id */
	{ "an id with a capital", L_ID, "id Block-Drop\n", "line 2", "capital letter" },
	{ "an id of two", L_ID, "id bd\n", "line 2", "shorter than 3" },
	{ "an id that starts with a digit", L_ID, "id 2048\n", "line 2", "does not start with a letter" },
	{ "an id that starts with a dash", L_ID, "id -rf\n", "line 2", "does not start with a letter" },
	{ "an id with an underscore", L_ID, "id block_drop\n", "\"block_drop\"", "no lower-case letter" },
	{ "an id of two words", L_ID, "id block drop\n", "line 2", "no lower-case letter" },
	{ "an id that is a dot folder's name", L_ID, "id .partial\n", "line 2", "no lower-case letter" },
	{ "an id that is a path", L_ID, "id ../roms\n", "line 2", "no lower-case letter" },
	{ "an id with a letter of another alphabet", L_ID, "id caf\xc3\xa9-drop\n", "line 2", "no lower-case letter" },
	/* the words and the numbers */
	{ "a kind the store has no tab for", "kind games\n", "kind demos\n", "line 5", "games, apps or tools" },
	{ "a kind with a capital", "kind games\n", "kind Games\n", "line 5", "games, apps or tools" },
	{ "a version of two words", "version 3.2.0\n", "version 3.2 beta\n", "line 8", "no space" },
	{ "a version in letters not ASCII", "version 3.2.0\n", "version 3.2\xc2\xb2\n", "line 8", "no space" },
	{ "build 0", "build 32\n", "build 0\n", "line 9", "whole number from 1" },
	{ "a build with a zero in front", "build 32\n", "build 032\n", "line 9", "whole number" },
	{ "a build under zero", "build 32\n", "build -1\n", "line 9", "whole number" },
	{ "a build that is no whole number", "build 32\n", "build 3.5\n", "line 9", "whole number" },
	{ "a build with a plus", "build 32\n", "build +32\n", "line 9", "whole number" },
	{ "a build of twenty digits", "build 32\n", "build 18446744073709551617\n", "line 9", "whole number" },
	{ "a build in hex", "build 32\n", "build 0x20\n", "line 9", "whole number" },
	{ "api 0", "api 1\n", "api 0\n", "line 10", "whole number from 1" },
	{ "an api in words", "api 1\n", "api one\n", "line 10", "whole number" },
	{ "a runtime that is no name", "runtime native\n", "runtime Godot 4\n", "line 11", "runtime is native or" },
	{ "a license of two words", L_LICENSE, "license GPL 3\n", "line 13", "SPDX" },
	{ "a license with a slash", L_LICENSE, "license MIT/X11\n", "line 13", "SPDX" },
	{ "a source over plain http", L_SOURCE, "source http://git.example.org/x\n", "line 14", "https://" },
	{ "a source that is an ssh address", L_SOURCE, "source git@git.example.org:kaori/x\n", "line 14", "https://" },
	{ "a source with no address", L_SOURCE, "source https://\n", "line 14", "https://" },
	{ "a source with a space", L_SOURCE, "source https://git.example.org/my game\n", "line 14", "no space" },
	/* exec */
	{ "exec with \"..\" in front", L_EXEC, "exec ../bin/sh\n", "line 12", "\"..\" part" },
	{ "exec with \"..\" inside", L_EXEC, "exec bin/../../bin/sh\n", "line 12", "\"..\" part" },
	{ "exec with \"..\" at its end", L_EXEC, "exec bin/..\n", "line 12", "\"..\" part" },
	{ "exec from the root", L_EXEC, "exec /bin/sh\n", "line 12", "starts with a slash" },
	{ "exec with two slashes", L_EXEC, "exec bin//block-drop\n", "line 12", "empty part" },
	{ "exec that is a folder", L_EXEC, "exec bin/aarch64/\n", "line 12", "ends with a slash" },
	{ "exec with a \".\" part", L_EXEC, "exec ./block-drop\n", "line 12", "\".\" part" },
	{ "exec with a space", L_EXEC, "exec bin/block drop\n", "line 12", "none of A-Z" },
	{ "exec with a backslash", L_EXEC, "exec bin\\block-drop\n", "line 12", "none of A-Z" },
	{ "exec with a shell's mark", L_EXEC, "exec bin/x;reboot\n", "line 12", "none of A-Z" },
	{ "exec for a runtime's game", "runtime native\n", "runtime godot-4\n", "line 12", "exec is for runtime native alone" },
	{ "runtime native with no exec", L_EXEC, "", "no exec line", "runtime native needs" },
	/* asks */
	{ "asks for a thing no level has", NULL, "asks camera To see you\n", "line 15", "rumble, lights, internet or card" },
	{ "asks with a capital", NULL, "asks Rumble When a line clears\n", "line 15", "rumble, lights, internet or card" },
	{ "asks with no reason", NULL, "asks rumble\n", "line 15", "no reason" },
	{ "asks for the same thing twice", NULL, "asks rumble When a line clears\nasks lights Yes\nasks rumble Again\n",
	  "line 17", "second asks rumble line (the first is line 15)" },
	{ "a card folder on an asks line", NULL, "asks folder Books\n", "line 15", "folder line of its own" },
	{ "asks with two spaces before the reason", NULL, "asks rumble  When\n", "line 15", "two spaces" },
	/* a card folder */
	{ "a dot folder", NULL, "folder .store\n", "line 15", "starts with a dot" },
	{ "a folder inside a folder", NULL, "folder Books/Comics\n", "line 15", "one plain name" },
	{ "a folder above the card", NULL, "folder ..\n", "line 15", "starts with a dot" },
	{ "a folder with a dot inside", NULL, "folder Books.old\n", "line 15", "one plain name" },
	{ "a folder in letters not ASCII", NULL, "folder B\xc3\xbc" "cher\n", "line 15", "one plain name" },
	{ "a folder in lower case", NULL, "folder books\n", "line 15", "Title Case" },
	{ "a folder whose second word is in lower case", NULL, "folder Comic books\n", "line 15", "Title Case" },
	{ "a folder with two spaces inside", NULL, "folder Comic  Books\n", "line 15", "two in a row" },
	{ "a folder Windows cannot open", NULL, "folder Con\n", "line 15", "Windows keeps" },
	{ "another one", NULL, "folder Lpt1\n", "line 15", "Windows keeps" },
	{ "two folder lines", NULL, "folder Books\nfolder Comics\n", "line 16", "second folder line (the first is line 15)" },
	/* memory */
	{ "memory 0", NULL, "memory 0\n", "line 15", "MB from 1 to 4096" },
	{ "memory with its unit", NULL, "memory 192MB\n", "line 15", "whole number of MB" },
	{ "two memory lines", NULL, "memory 64\nmemory 4096\n", "line 16", "second memory line" },
	/* control and needs */
	{ "a control for MENU, which no app gets", NULL, "control menu Pause\n", "line 15", "\"menu\" is no button an app has" },
	{ "a control with the button as printed", NULL, "control A Jump\n", "line 15", "is no button an app has" },
	{ "a control that says nothing", NULL, "control a\n", "line 15", "does not say what the button does" },
	{ "a button twice", NULL, "control a Jump\ncontrol b Run\ncontrol a Fly\n", "line 17", "second control a line" },
	{ "a need of two words", NULL, "needs stick touch\n", "line 15", "needs is one word" },
	{ "a need with a capital", NULL, "needs Stick\n", "line 15", "needs is one word" },
	{ "a need twice", NULL, "needs stick\nneeds stick\n", "line 16", "second needs stick line" },
	/* a line's shape */
	{ "a key with a capital", L_NAME, "Name Block Drop\n", "line 3", "does not start with a key" },
	{ "a line that starts with a space", L_NAME, " name Block Drop\n", "line 3", "starts with a space" },
	{ "a key with a colon, as YAML has", L_NAME, "name: Block Drop\n", "line 3", "after its key \"name\" comes \":\"" },
	{ "a key with an equals sign", "build 32\n", "build=32\n", "line 9", "after its key \"build\" comes \"=\"" },
	{ "a key with no value", L_NAME, "name\n", "line 3", "name line has no value" },
	{ "two spaces after a key", L_NAME, "name  Block Drop\n", "line 3", "two spaces after its key" },
	{ "a space at a line's end", "build 32\n", "build 32 \n", "line 9", "ends with a space" },
	{ "a line of JSON", NULL, "{ \"id\": \"block-drop\" }\n", "line 15", "does not start with a key" },
	{ "a comment", NULL, "# made by hand\n", "line 15", "does not start with a key" },
	{ "the first line again", NULL, "zyper-pack 1\n", "line 15", "second zyper-pack line" },
	{ "an empty line inside", "kind games\n", "kind games\n\n", "line 6", "it is empty" },
	{ "an empty line at the end", NULL, "\n", "line 15", "it is empty" },
	{ "a last line with no line end", L_SOURCE, "source https://git.example.org/kaori/block-drop",
	  "line 14", "does not end with a new line" },
	{ "a file cut inside a line", L_SOURCE, "sour", "line 14", "does not end with a new line" },
	/* the bytes, inside a manifest that is good but for them */
	{ "a tab between a key and its value", L_NAME, "name\tBlock Drop\n", "line 3", "holds a tab" },
	{ "a bell in a name", L_NAME, "name Block\aDrop\n", "line 3", "control character (U+0007)" },
	{ "an escape in a line (a terminal's colors)", L_LINE, "line \x1b[31mFalling\n", "line 7", "control character (U+001B)" },
	{ "a DEL", L_NAME, "name Block\x7f" "Drop\n", "line 3", "control character (U+007F)" },
	{ "a control character of the second set (NEL)", L_NAME, "name Block\xc2\x85" "Drop\n",
	  "line 3", "control character (U+0085)" },
	{ "a CR inside a line", L_NAME, "name Block\rDrop\n", "line 3", "CR that is not at its end" },
	{ "two CRs before the line end", L_NAME, "name Block Drop\r\r\n", "line 3", "CR that is not at its end" },
	{ "a name in Latin-1", L_NAME, "name Caf\xe9\n", "line 3", "not UTF-8 text at its byte 9" },
	{ "a longer form of \"/\" (C0 AF)", L_NAME, "name a\xc0\xaf" "b\n", "line 3", "not UTF-8" },
	{ "a longer form of a NUL (C0 80)", L_NAME, "name a\xc0\x80" "b\n", "line 3", "not UTF-8" },
	{ "a longer form in three bytes (E0 80 AF)", L_NAME, "name a\xe0\x80\xaf" "b\n", "line 3", "not UTF-8" },
	{ "half of a UTF-16 pair (ED A0 80)", L_NAME, "name a\xed\xa0\x80" "b\n", "line 3", "not UTF-8" },
	{ "a character past U+10FFFF (F4 90 80 80)", L_NAME, "name a\xf4\x90\x80\x80" "b\n", "line 3", "not UTF-8" },
	{ "a lead byte of five (F8)", L_NAME, "name a\xf8\x88\x80\x80\x80" "b\n", "line 3", "not UTF-8" },
	{ "a character cut by the line's end (E2 82)", L_NAME, "name a\xe2\x82\n", "line 3", "not UTF-8 text at its byte 7" },
	{ "a continuation byte alone (80)", L_NAME, "name a\x80" "b\n", "line 3", "not UTF-8" },
	{ "a name turned around (U+202E)", L_NAME, "name Block \xe2\x80\xae" "porD\n",
	  "line 3", "turns the text around or breaks the line (U+202E)" },
	{ "an isolate (U+2067)", "by kaori\n", "by \xe2\x81\xa7kaori\n", "line 4", "U+2067" },
	{ "a line separator (U+2028)", "by kaori\n", "by ka\xe2\x80\xa8ori\n", "line 4", "U+2028" },
	{ "a byte order mark inside", "by kaori\n", "by \xef\xbb\xbfkaori\n", "line 4", "U+FEFF" },
};

static void refuses(void)
{
	static const char *const NEEDED[] = {
		"id", "name", "by", "kind", "what", "line", "version", "build", "api", "runtime", "license", "source",
	};
	static const char *const ONCE[] = {
		"id", "name", "by", "kind", "what", "line", "version", "build", "api", "runtime", "exec", "license", "source",
	};
	char buf[2048], line[128], w1[64], w2[64], what[96];
	const char *at, *end;
	size_t i, n;

	printf("manifests it refuses\n");
	for (i = 0; i < sizeof NEEDED / sizeof NEEDED[0]; i++) {
		snprintf(line, sizeof line, "\n%s ", NEEDED[i]);
		at = strstr(LEAST, line) + 1;
		end = strchr(at, '\n') + 1;
		snprintf(line, sizeof line, "%.*s", (int)(end - at), at);
		n = changed(buf, line, "");
		snprintf(w1, sizeof w1, "it has no %s line", NEEDED[i]);
		snprintf(what, sizeof what, "no %s line", NEEDED[i]);
		refused_with(buf, n, w1, NULL, what);
	}
	for (i = 0; i < sizeof ONCE / sizeof ONCE[0]; i++) {
		snprintf(line, sizeof line, "\n%s ", ONCE[i]);
		at = strstr(LEAST, line) + 1;
		end = strchr(at, '\n') + 1;
		snprintf(line, sizeof line, "%.*s", (int)(end - at), at);
		n = changed(buf, NULL, line);
		snprintf(w1, sizeof w1, "line 15: a second %s line", ONCE[i]);
		snprintf(w2, sizeof w2, "(the first is line %d)", (int)i + 2);
		snprintf(what, sizeof what, "two %s lines", ONCE[i]);
		refused_with(buf, n, w1, w2, what);
	}
	for (i = 0; i < sizeof REFUSED / sizeof REFUSED[0]; i++) {
		n = changed(buf, REFUSED[i].find, REFUSED[i].with);
		refused_with(buf, n, REFUSED[i].w1, REFUSED[i].w2, REFUSED[i].what);
	}
}

/* ---- 4. bytes that are no text, and other files ------------------------------------ */

#define RAW(s) s, sizeof(s) - 1
#define NOT_FIRST "first line is not \"zyper-pack 1\""

static void not_text(void)
{
	static const struct {
		const char *what, *text;
		size_t len;
		const char *w1, *w2;
	} ROWS[] = {
		{ "a file of no bytes", RAW(""), "the file is empty", NULL },
		{ "a file of one line end", RAW("\n"), "line 1", "it is empty" },
		{ "a file of one NUL", RAW("\0"), "line 1", "NUL byte" },
		{ "a NUL inside an id", RAW("zyper-pack 1\nid block\0drop\n" REST), "line 2", "NUL byte" },
		{ "a NUL after the last line", RAW(LEAST "\0"), "line 15", "NUL byte" },
		{ "a NUL in the first line", RAW("zyper-pack 1\0\nid block-drop\n" REST), "line 1", "NUL byte" },
		{ "a byte order mark in front", RAW("\xef\xbb\xbf" LEAST), "line 1", "byte order mark" },
		{ "a first line of a later format", RAW("zyper-pack 2\nid block-drop\n" REST),
		  "line 1", "format 2, and this ZyperOS reads format 1" },
		{ "a first line of format 0", RAW("zyper-pack 0\nid block-drop\n" REST), "line 1", NOT_FIRST },
		{ "a first line with a second word", RAW("zyper-pack 1 beta\nid block-drop\n" REST), "line 1", NOT_FIRST },
		{ "a first line with a space after it", RAW("zyper-pack 1 \nid block-drop\n" REST), "line 1", NOT_FIRST },
		{ "no first line: the id comes first", RAW("id block-drop\n" REST), "line 1", NOT_FIRST },
		{ "System Update's list", RAW("zyperos-update 2\nkind system\nversion 1.1.2\nend 0\n"),
		  "line 1", "no manifest of a ZyperOS pack" },
		{ "the catalog's list", RAW("zyper-catalog 1\nseq 1842\napi 1\n"), "line 1", "no manifest of a ZyperOS pack" },
		{ "a squashfs image's first bytes", RAW("hsqs\x07\x00\x00\x00\x9c\x0e\x47\x67\x00\x00\x02\x00"),
		  "line 1", "control character (U+0007)" },
		{ "an ELF program's first bytes", RAW("\x7f" "ELF\x02\x01\x01\x00\x00\x00\x00\x00"),
		  "line 1", "control character (U+007F)" },
		{ "JSON", RAW("{\n  \"id\": \"block-drop\"\n}\n"), "line 1", "first line is not" },
	};
	size_t i;

	printf("bytes that are no text, and other files\n");
	for (i = 0; i < sizeof ROWS / sizeof ROWS[0]; i++)
		refused_with(ROWS[i].text, ROWS[i].len, ROWS[i].w1, ROWS[i].w2, ROWS[i].what);
	{
		zypack_manifest m;
		char why[ZYPACK_WHY_MAX];

		check(!zypack_parse(NULL, 0, &m, why, sizeof why) && strstr(why, "the file is empty"),
		      "no text at all (NULL) is an empty file");
	}
}

/* ---- 5. the pieces others use ------------------------------------------------------ */

static void pieces(void)
{
	static const char *const ID_OK[] = { "abc", "block-drop", "x2048", "a-b-c", "a--b", "abc-" };
	static const char *const ID_NOT[] = {
		"", "ab", "Block", "2048", "-ab", "block_drop", "block drop",
		".partial", ".runtimes", ".store", "..", "a/b", "a\\b", "abc\n", " abc", "abc ", "caf\xc3\xa9",
	};
	static const char *const FOLDER_OK[] = {
		"Books", "Comic Books", "B", "3D Models", "My Books 2", "MP3", "ZyperOSS", "Rom", "Con2", "Comx",
		"Lpt0",
	};
	static const char *const OWN[] = {
		"Roms", "Saves", "Bios", "Music", "Audiobooks", "Videos", "Menu Music", "Save States", "Apps",
		"ZyperOS", "Cheats", "Collections", "Screenshots", "Emulators", "Licenses",
		"Borders", "Overlays", "Developer", "System Volume Information",
		"Ports", "TortOS", "Card", "Card 2",
	};
	static const char *const FOLDER_NOT[] = {
		"", ".", "..", ".store", ".Trashes", "books", "Comic books", " Books", "Books ", "Comic  Books",
		"Books/Comics", "Books\\Comics", "Books.txt", "Books-2", "Books_2", "B\xc3\xbc\x63her",
		"Con", "CON", "Prn", "Aux", "Nul", "Com1", "COM9", "Lpt1", "LPT9",
		"Books\n", "Books\t",
	};
	static const char *const PATH_OK[] = {
		"x", "bin/aarch64/block-drop", "bin/a.out", "a/b/c/d/e", "lib/aarch64/libfoo.so.1", "bin/g++", "...",
		"bin/.hidden", "bin/a..b", "-x",
	};
	static const char *const PATH_NOT[] = {
		"", "/", "/bin/sh", ".", "..", "./x", "../x", "bin/..", "bin/../x", "bin/./x", "bin//x", "bin/", "bin/x/",
		"bin/my game", "bin\\x", "bin/x\n", "bin/x:y", "bin/x;y", "bin/$HOME", "bin/caf\xc3\xa9", "~/x",
	};
	zypack_manifest a, b, hand;
	char why[ZYPACK_WHY_MAX], more[ZYPACK_MORE_MAX], name[64];
	size_t i, n;
	int ok;

	printf("the pieces others use\n");
	ok = !zypack_id_ok(NULL);
	for (i = 0; i < sizeof ID_OK / sizeof ID_OK[0]; i++) ok = ok && zypack_id_ok(ID_OK[i]);
	for (i = 0; i < sizeof ID_NOT / sizeof ID_NOT[0]; i++) {
		if (zypack_id_ok(ID_NOT[i])) { printf("       taken as an id: \"%s\"\n", ID_NOT[i]); ok = 0; }
	}
	memset(name, 'a', sizeof name);
	name[ZYPACK_ID_MAX] = '\0';
	ok = ok && zypack_id_ok(name);
	name[ZYPACK_ID_MAX] = 'a';
	name[ZYPACK_ID_MAX + 1] = '\0';
	ok = ok && !zypack_id_ok(name);
	check(ok, "an id: 3 to 32 of a-z, 0-9 and a dash, the first a letter; no dot folder, no path, no capital");

	ok = !zypack_folder_ok(NULL);
	for (i = 0; i < sizeof FOLDER_OK / sizeof FOLDER_OK[0]; i++) {
		if (!zypack_folder_ok(FOLDER_OK[i])) { printf("       refused as a folder: \"%s\"\n", FOLDER_OK[i]); ok = 0; }
	}
	for (i = 0; i < sizeof FOLDER_NOT / sizeof FOLDER_NOT[0]; i++) {
		if (zypack_folder_ok(FOLDER_NOT[i])) { printf("       taken as a folder: \"%s\"\n", FOLDER_NOT[i]); ok = 0; }
	}
	memset(name, 'o', sizeof name);
	name[0] = 'B';
	name[ZYPACK_FOLDER_MAX] = '\0';
	ok = ok && zypack_folder_ok(name);
	name[ZYPACK_FOLDER_MAX] = 'o';
	name[ZYPACK_FOLDER_MAX + 1] = '\0';
	ok = ok && !zypack_folder_ok(name);
	check(ok, "a card folder: one plain name in Title Case, 32 at most; no dot folder, no path, none Windows keeps");

	/* Each of the card's own as written, in lower case and in capitals: the
	 * card's filesystem holds them to be one folder. Through the reader
	 * too, where the reason names it. */
	ok = 1;
	for (i = 0; i < sizeof OWN / sizeof OWN[0]; i++) {
		char buf[1024], lineb[64];
		size_t k;
		int j;

		for (j = 0; j < 3; j++) {
			snprintf(name, sizeof name, "%s", OWN[i]);
			for (k = 0; name[k]; k++) {
				if (j == 1 && name[k] >= 'A' && name[k] <= 'Z') name[k] = (char)(name[k] + 32);
				if (j == 2 && name[k] >= 'a' && name[k] <= 'z') name[k] = (char)(name[k] - 32);
			}
			if (zypack_folder_ok(name)) { printf("       taken as an app's folder: \"%s\"\n", name); ok = 0; }
		}
		snprintf(lineb, sizeof lineb, "folder %s\n", OWN[i]);
		n = changed(buf, NULL, lineb);
		if (zypack_parse(buf, n, &a, why, sizeof why) || !strstr(why, "line 15") ||
		    !strstr(why, "one of the card's own") || !strstr(why, OWN[i])) {
			printf("       folder %s: %s\n", OWN[i], why);
			ok = 0;
		}
	}
	check(ok, "none of the card's own folders, nor the box's names for the cards, as written, in lower case or in capitals");

	/* The same names for a folder the player picks, which has no rule of
	 * Title Case */
	ok = zypack_card_own(NULL) && zypack_card_own("") && zypack_card_own(".store") && zypack_card_own("..") &&
	     zypack_card_own("roms") && zypack_card_own("ZYPEROS") && zypack_card_own("card 2") &&
	     zypack_card_own("nul") && zypack_card_own("Com3") && zypack_card_own("ZyperOS.next") &&
	     zypack_card_own("zyperos.PREV") && zypack_card_own("ZyperOS.bad") && zypack_card_own("ZyperOS.");
	for (i = 0; i < sizeof OWN / sizeof OWN[0]; i++) ok = ok && zypack_card_own(OWN[i]);
	check(ok && !zypack_card_own("my comics") && !zypack_card_own("Books") && !zypack_card_own("Roms 2") &&
	      !zypack_card_own("fotos de 2024"),
	      "the card's own names in any case, a dot name and no name; a player's folder in any case is not one");

	ok = !zypack_path_ok(NULL);
	for (i = 0; i < sizeof PATH_OK / sizeof PATH_OK[0]; i++) {
		if (!zypack_path_ok(PATH_OK[i])) { printf("       refused as a path: \"%s\"\n", PATH_OK[i]); ok = 0; }
	}
	for (i = 0; i < sizeof PATH_NOT / sizeof PATH_NOT[0]; i++) {
		if (zypack_path_ok(PATH_NOT[i])) { printf("       taken as a path: \"%s\"\n", PATH_NOT[i]); ok = 0; }
	}
	check(ok, "a path inside the pack: no \"..\", \".\" or empty part, no slash at an end, plain characters");

	/* What it asks for */
	ok = zypack_parse(CONTRACT, strlen(CONTRACT), &a, why, sizeof why);
	check(ok && zypack_asks(&a, "rumble") && zypack_asks(&a, "lights") && !zypack_asks(&a, "internet") &&
	      !zypack_asks(&a, "folder") && !zypack_asks(&a, "") && !zypack_asks(&a, "Rumble") &&
	      !zypack_asks(&a, "camera") && !zypack_asks(&a, NULL) && !zypack_asks(NULL, "rumble"),
	      "the example asks for rumble and lights, and for nothing else");
	ok = zypack_parse(GAME, strlen(GAME), &b, why, sizeof why);
	check(ok && zypack_asks(&b, "internet") && zypack_asks(&b, "folder") && !zypack_asks(&b, "rumble") &&
	      !zypack_asks(&b, "Comic Books"),
	      "the reader asks for the internet and a card folder, by the word \"folder\"");
	ok = zypack_parse(LEAST, strlen(LEAST), &hand, why, sizeof why);
	check(ok && !zypack_asks(&hand, "rumble") && !zypack_asks(&hand, "lights") &&
	      !zypack_asks(&hand, "internet") && !zypack_asks(&hand, "folder"), "one with no asks line asks for nothing");

	/* An update that asks for more */
	strcpy(more, "?");
	check(!zypack_asks_more(&a, &a, more, sizeof more) && !more[0], "the same version again asks for nothing more");
	check(zypack_asks_more(&hand, &a, more, sizeof more) && !strcmp(more, "rumble lights"),
	      "an update that begins to ask: \"rumble lights\"");
	check(!zypack_asks_more(&a, &hand, more, sizeof more) && !more[0], "an update that asks for less does not wait");
	check(zypack_asks_more(&a, &b, more, sizeof more) && !strcmp(more, "internet folder"),
	      "one that drops two things and adds two: the two it adds, \"internet folder\"");
	{
		char buf[1024];

		n = changed(buf, NULL, "asks card Your files\nasks internet Scores\nfolder Books\nasks lights L\nasks rumble R\n");
		ok = zypack_parse(buf, n, &b, why, sizeof why);
		check(ok && zypack_asks(&b, "card") && !zypack_asks(&hand, "card") &&
		      zypack_asks_more(&hand, &b, more, sizeof more) &&
		      !strcmp(more, "rumble lights internet card folder") && strlen(more) < ZYPACK_MORE_MAX,
		      "all five, in the order rumble, lights, internet, card, folder whatever the file's; ZYPACK_MORE_MAX holds them");
		a = b;
		a.nasks = 3;
		check(!strcmp(b.asks[0].what, "card") && !strcmp(a.asks[2].what, "lights") &&
		      !zypack_asks_more(&b, &a, more, sizeof more),
		      "the whole card is asked for by the word \"card\"; an update that gives it up does not wait");
		n = changed(buf, NULL, "asks internet Scores\nfolder Books\nasks lights L\nasks rumble R\n");
		ok = zypack_parse(buf, n, &a, why, sizeof why);
		check(ok && zypack_asks_more(&a, &b, more, sizeof more) && !strcmp(more, "card"),
		      "and one that begins to ask for it waits, for \"card\" alone");
		b = a;
		strcpy(more, "????????????????");
		check(zypack_asks_more(&hand, &b, more, 14) && !strcmp(more, "rumble lights"),
		      "room for 13 letters: cut at a whole word, and still true");
		check(zypack_asks_more(&hand, &b, more, 1) && !more[0] && zypack_asks_more(&hand, &b, NULL, 0) &&
		      zypack_asks_more(&hand, &b, more, 0),
		      "no room, or nowhere to write: still true");
		check(zypack_asks_more(NULL, &b, more, sizeof more) && !strcmp(more, "rumble lights internet folder") &&
		      !zypack_asks_more(&b, NULL, more, sizeof more),
		      "nothing on the card yet: everything is new; no update: nothing is");
		a = b;
		strcpy(a.folder, "Comics");
		check(zypack_asks_more(&a, &b, more, sizeof more) && !strcmp(more, "folder"),
		      "a card folder of another name is a new thing to ask");
		strcpy(a.folder, "BOOKS");
		check(!zypack_asks_more(&a, &b, more, sizeof more) && !more[0],
		      "the same folder in another case is the same folder");
		a.folder[0] = '\0';
		check(zypack_asks_more(&a, &b, more, sizeof more) && !strcmp(more, "folder") &&
		      !zypack_asks_more(&b, &a, more, sizeof more),
		      "a folder where there was none is new; one given up is not");
	}
}

/* ---- 6. the reason ----------------------------------------------------------------- */

static int tail(unsigned char c) { return c >= 0x80 && c <= 0xbf; }

/* Well-formed UTF-8 by the Unicode Standard's table of byte ranges (its
 * table 3-7), written apart from the reader's own decoder */
static int utf8_ok(const char *s)
{
	const unsigned char *p = (const unsigned char *)s;

	while (*p) {
		if (p[0] < 0x80) p += 1;
		else if (p[0] >= 0xc2 && p[0] <= 0xdf && tail(p[1])) p += 2;
		else if (p[0] == 0xe0 && p[1] >= 0xa0 && p[1] <= 0xbf && tail(p[2])) p += 3;
		else if (((p[0] >= 0xe1 && p[0] <= 0xec) || p[0] == 0xee || p[0] == 0xef) && tail(p[1]) && tail(p[2])) p += 3;
		else if (p[0] == 0xed && p[1] >= 0x80 && p[1] <= 0x9f && tail(p[2])) p += 3;
		else if (p[0] == 0xf0 && p[1] >= 0x90 && p[1] <= 0xbf && tail(p[2]) && tail(p[3])) p += 4;
		else if (p[0] >= 0xf1 && p[0] <= 0xf3 && tail(p[1]) && tail(p[2]) && tail(p[3])) p += 4;
		else if (p[0] == 0xf4 && p[1] >= 0x80 && p[1] <= 0x8f && tail(p[2]) && tail(p[3])) p += 4;
		else return 0;
	}
	return 1;
}

static void reasons(void)
{
	/* A reason with the maker's own words in it, of two, three and four
	 * bytes a character, and longer than the reason quotes */
	static const char KIND[] =
		"kind \xc3\xa9\xe2\x82\xac\xf0\x9f\x8e\xae\xc3\xa9\xe2\x82\xac\xf0\x9f\x8e\xae\xc3\xa9\xe2\x82\xac\xf0\x9f\x8e\xae"
		"\xc3\xa9\xe2\x82\xac\xf0\x9f\x8e\xae\xc3\xa9\xe2\x82\xac\xf0\x9f\x8e\xae\xc3\xa9\xe2\x82\xac\xf0\x9f\x8e\xae\n";
	char buf[1024], full[ZYPACK_WHY_MAX], *why;
	zypack_manifest m;
	size_t n, len, cap;
	int ok = 1, cut = 0;

	printf("the reason\n");
	n = changed(buf, "kind games\n", KIND);
	check(!zypack_parse(buf, n, &m, full, sizeof full) && strstr(full, "line 5") && strstr(full, "...\"") &&
	      utf8_ok(full) && strlen(full) < ZYPACK_WHY_MAX - 1,
	      "a long word of the maker's is quoted by its start, cut at a whole character");
	len = strlen(full);
	for (cap = 0; cap <= len + 1; cap++) {
		/* A block of exactly cap bytes: a write past it fails the sanitizer */
		why = malloc(cap ? cap : 1);
		if (!why) { ok = 0; break; }
		if (cap) memset(why, '#', cap);
		zypack_parse(buf, n, &m, cap ? why : why + 1, cap);
		if (cap) {
			size_t got = memchr(why, '\0', cap) ? strlen(why) : cap;

			if (got >= cap || strncmp(why, full, got) || !utf8_ok(why) || (cap == len + 1 && got != len) ||
			    got + 3 < cap - 1) {
				printf("       with %lu bytes of room: \"%.*s\"\n", (unsigned long)cap, (int)got, why);
				ok = 0;
			}
			if (got < cap - 1) cut++;
		}
		free(why);
	}
	check(ok && cut > 0, "in every size of room from none to its own: the reason's start, whole characters, never past the room");
	check(!zypack_parse(buf, n, &m, NULL, 0) && !zypack_parse(buf, n, &m, NULL, 99) && same_manifest(&m, &ZERO),
	      "with nowhere to write the reason it is refused the same");
	n = changed(buf, NULL, "asks rumble When a line clears\ncontrol a Rotate\nneeds stick\nfolder Books\nmemory 0\n");
	check(!zypack_parse(buf, n, &m, full, sizeof full) && same_manifest(&m, &ZERO),
	      "refused at its last line, a manifest leaves nothing of its first ones in the struct");
	strcpy(full, "the last reason");
	check(zypack_parse(LEAST, strlen(LEAST), &m, full, sizeof full) && !full[0], "one that is read leaves no reason");
}

/* ---- 7. six thousand changed copies ------------------------------------------------ */

static int in_words(const char *s, const char *const *words, int n)
{
	int i;

	for (i = 0; i < n; i++)
		if (!strcmp(s, words[i])) return 1;
	return 0;
}

static int ended(const char *s, size_t cap) { return memchr(s, '\0', cap) != NULL; }

static int count_chars(const char *s)
{
	int n = 0;

	for (; *s; s++)
		if (!tail((unsigned char)*s)) n++;
	return n;
}

/* A text of people's words: ended in its field, UTF-8, 1 to most characters */
static int words_ok(const char *s, size_t cap, int most)
{
	return ended(s, cap) && s[0] && utf8_ok(s) && count_chars(s) <= most;
}

/* What src/zypack.h says of a manifest that was read, asked of the struct
 * alone. The line of the first promise it breaks; 0 for none. */
static int breaks(const zypack_manifest *m)
{
	static const char *const KINDS[] = { "games", "apps", "tools" };
	static const char *const ASKS[] = { "rumble", "lights", "internet", "card" };
	int i, j, native;

#define HOLD(cond) do { if (!(cond)) return __LINE__; } while (0)
	HOLD(m->format == ZYPACK_FORMAT);
	HOLD(ended(m->id, sizeof m->id) && zypack_id_ok(m->id));
	HOLD(words_ok(m->name, sizeof m->name, ZYPACK_NAME_CHARS));
	HOLD(words_ok(m->by, sizeof m->by, ZYPACK_BY_CHARS));
	HOLD(words_ok(m->what, sizeof m->what, ZYPACK_WHAT_CHARS));
	HOLD(words_ok(m->line, sizeof m->line, ZYPACK_LINE_CHARS));
	HOLD(ended(m->kind, sizeof m->kind) && in_words(m->kind, KINDS, 3));
	HOLD(ended(m->version, sizeof m->version) && m->version[0] && !strchr(m->version, ' '));
	HOLD(m->build >= 1 && m->build <= ZYPACK_BUILD_MAX);
	HOLD(m->api >= 1 && m->api <= ZYPACK_API_MAX);
	HOLD(ended(m->runtime, sizeof m->runtime) && m->runtime[0]);
	native = !strcmp(m->runtime, "native");
	HOLD(ended(m->exec, sizeof m->exec));
	HOLD(native ? zypack_path_ok(m->exec) : !m->exec[0]);
	HOLD(ended(m->license, sizeof m->license) && m->license[0] && !strchr(m->license, ' '));
	HOLD(ended(m->source, sizeof m->source) && !strncmp(m->source, "https://", 8) && m->source[8] &&
	     !strchr(m->source, ' '));
	HOLD(m->nasks >= 0 && m->nasks <= ZYPACK_ASKS);
	for (i = 0; i < ZYPACK_ASKS; i++) {
		HOLD(ended(m->asks[i].what, sizeof m->asks[i].what) && ended(m->asks[i].reason, sizeof m->asks[i].reason));
		if (i >= m->nasks) { HOLD(!m->asks[i].what[0] && !m->asks[i].reason[0]); continue; }
		HOLD(in_words(m->asks[i].what, ASKS, 4));
		HOLD(words_ok(m->asks[i].reason, sizeof m->asks[i].reason, ZYPACK_REASON_CHARS));
		for (j = 0; j < i; j++) HOLD(strcmp(m->asks[i].what, m->asks[j].what));
		HOLD(zypack_asks(m, m->asks[i].what));
	}
	HOLD(ended(m->folder, sizeof m->folder) && (!m->folder[0] || zypack_folder_ok(m->folder)));
	HOLD(zypack_asks(m, "folder") == (m->folder[0] != '\0'));
	HOLD(m->memory >= 0 && m->memory <= ZYPACK_MEMORY_MAX);
	HOLD(m->ncontrols >= 0 && m->ncontrols <= ZYPACK_CONTROLS);
	for (i = 0; i < ZYPACK_CONTROLS; i++) {
		HOLD(ended(m->controls[i].button, sizeof m->controls[i].button) &&
		     ended(m->controls[i].does, sizeof m->controls[i].does));
		if (i >= m->ncontrols) { HOLD(!m->controls[i].button[0] && !m->controls[i].does[0]); continue; }
		HOLD(in_words(m->controls[i].button, BUTTONS, ZYPACK_CONTROLS));
		HOLD(words_ok(m->controls[i].does, sizeof m->controls[i].does, ZYPACK_DOES_CHARS));
		for (j = 0; j < i; j++) HOLD(strcmp(m->controls[i].button, m->controls[j].button));
	}
	HOLD(m->nneeds >= 0 && m->nneeds <= ZYPACK_NEEDS);
	for (i = 0; i < ZYPACK_NEEDS; i++) {
		HOLD(ended(m->needs[i], sizeof m->needs[i]));
		if (i >= m->nneeds) { HOLD(!m->needs[i][0]); continue; }
		HOLD(m->needs[i][0] >= 'a' && m->needs[i][0] <= 'z' && !strchr(m->needs[i], ' '));
		for (j = 0; j < i; j++) HOLD(strcmp(m->needs[i], m->needs[j]));
	}
	HOLD(ended(m->unknown_key, sizeof m->unknown_key));
	HOLD(m->unknown ? m->unknown_line >= 2 && m->unknown_key[0] : !m->unknown_line && !m->unknown_key[0]);
#undef HOLD
	return 0;
}

/* The same numbers on every computer, every run (xorshift32) */
static uint32_t rnd_state = 0x5a59504bu;

static uint32_t rnd(uint32_t below)
{
	rnd_state ^= rnd_state << 13;
	rnd_state ^= rnd_state >> 17;
	rnd_state ^= rnd_state << 5;
	return below ? rnd_state % below : rnd_state;
}

#define CHANGED_MAX (3 * ZYPACK_FILE_MAX)

/* The line that holds byte `at` of buf's n: its start, and its length with
 * its line end */
static size_t line_at(const char *buf, size_t n, size_t at, size_t *len)
{
	size_t a = at, b = at;

	while (a > 0 && buf[a - 1] != '\n') a--;
	while (b < n && buf[b] != '\n') b++;
	if (b < n) b++;
	*len = b - a;
	return a;
}

/* One change to buf's n bytes; the new count */
static size_t change(char *buf, size_t n)
{
	static const char BYTES[] = {
		'\0', '\n', '\r', '\t', ' ', '/', '.', '-', '0', '9', 'A', 'z', '\x7f', '\x80', '\xbf', '\xc0', '\xc2',
		'\xe0', '\xe2', '\xed', '\xef', '\xf0', '\xf4', '\xff',
	};
	static const char *const LINES[] = {
		"exec ../../bin/sh\n", "folder Roms\n", "folder Books\n", "runtime godot-4\n", "asks rumble Again\n",
		"zyper-pack 2\n", "id x\n", "memory 99999999999999999999\n", "needs b\n", "control start Pause\n",
		"\r\n", "later\n", "build 33\r\n", "asks internet \n",
	};
	char line[ZYPACK_LINE_MAX + 2];
	size_t at = n ? rnd((uint32_t)n) : 0, a, len, k;

	switch (rnd(11)) {
	case 0:   /* a bit turned */
		if (n) buf[at] = (char)(buf[at] ^ (1 << rnd(8)));
		break;
	case 1:   /* a byte made one that a parser trips on */
		if (n) buf[at] = BYTES[rnd(sizeof BYTES)];
		break;
	case 2:   /* a byte made any byte */
		if (n) buf[at] = (char)rnd(256);
		break;
	case 3:   /* cut short */
		n = at;
		break;
	case 4:   /* some bytes taken out */
		k = 1 + rnd(16);
		if (at + k > n) k = n - at;
		memmove(buf + at, buf + at + k, n - at - k);
		n -= k;
		break;
	case 5:   /* some bytes put in */
		k = 1 + rnd(4);
		if (n + k > CHANGED_MAX) break;
		memmove(buf + at + k, buf + at, n - at);
		n += k;
		while (k-- > 0) buf[at + k] = rnd(2) ? BYTES[rnd(sizeof BYTES)] : (char)rnd(256);
		break;
	case 6:   /* a line doubled */
		a = line_at(buf, n, at, &len);
		if (len == 0 || len > sizeof line || n + len > CHANGED_MAX) break;
		memcpy(line, buf + a, len);
		memmove(buf + a + len, buf + a, n - a);
		memcpy(buf + a, line, len);
		n += len;
		break;
	case 7:   /* a line moved to the end */
		a = line_at(buf, n, at, &len);
		if (len == 0 || len > sizeof line) break;
		memcpy(line, buf + a, len);
		memmove(buf + a, buf + a + len, n - a - len);
		memcpy(buf + n - len, line, len);
		break;
	case 8:   /* a line removed */
		a = line_at(buf, n, at, &len);
		memmove(buf + a, buf + a + len, n - a - len);
		n -= len;
		break;
	case 9:   /* a line of another manifest put in, before a line of this one */
		a = line_at(buf, n, at, &len);
		k = rnd(sizeof LINES / sizeof LINES[0]);
		len = strlen(LINES[k]);
		if (n + len > CHANGED_MAX) break;
		memmove(buf + a + len, buf + a, n - a);
		memcpy(buf + a, LINES[k], len);
		n += len;
		break;
	default:  /* the whole file twice */
		if (2 * n > CHANGED_MAX) break;
		memcpy(buf + n, buf, n);
		n *= 2;
		break;
	}
	return n;
}

static void changed_copies(void)
{
	static const char GOOD[] =
		LEAST
		"asks rumble When a line clears\n"
		"asks lights They count your lines\n"
		"asks internet For the scores of the day\n"
		"folder Block Drop Levels\n"
		"memory 192\n"
		"control a Rotate\n"
		"control b Drop\n"
		"control dpad Move the block \xe2\x86\x90 \xe2\x86\x92\n"
		"needs stick\n"
		"later-level-key and its value\n";
	static const size_t ROOM[] = { 0, 1, 2, 15, 16, 40, 100, ZYPACK_WHY_MAX };
	static char buf[CHANGED_MAX];
	enum { COPIES = 6000 };
	int read_ = 0, refused = 0, broke = 0, i, c;

	printf("changed copies of a good manifest\n");
	for (i = 0; i < COPIES && broke < 5; i++) {
		size_t n = sizeof GOOD - 1, cap = ROOM[i % (sizeof ROOM / sizeof ROOM[0])];
		zypack_manifest m;
		char *text, *why;
		int ok, line = 0;

		memcpy(buf, GOOD, n);
		for (c = 1 + (int)rnd(3); c > 0; c--) n = change(buf, n);
		/* Blocks of exactly their sizes, the text with no NUL after it */
		text = malloc(n ? n : 1);
		why = malloc(cap ? cap : 1);
		if (!text || !why) { printf("  FAIL out of memory\n"); fails++; free(text); free(why); return; }
		if (n) memcpy(text, buf, n);
		if (cap) memset(why, '#', cap);
		ok = zypack_parse(n ? text : text + 1, n, &m, cap ? why : NULL, cap);
		if (ok) {
			read_++;
			line = breaks(&m);
			if (!line && cap && why[0]) line = __LINE__;
		} else {
			refused++;
			if (!same_manifest(&m, &ZERO)) line = __LINE__;
			else if (cap && !ended(why, cap)) line = __LINE__;
			else if (cap && !utf8_ok(why)) line = __LINE__;
			else if (cap >= 16 && strncmp(why, "zyper.manifest", 14)) line = __LINE__;
			else if (cap == ZYPACK_WHY_MAX && strlen(why) >= ZYPACK_WHY_MAX - 1) line = __LINE__;
		}
		if (line) {
			printf("       copy %d (%lu bytes) breaks the promise at tools/zypack-check.c:%d\n", i, (unsigned long)n, line);
			broke++;
		}
		free(text);
		free(why);
	}
	printf("       %d read, %d refused\n", read_, refused);
	check(!broke && read_ + refused == COPIES, "6000 changed copies: each one read within every rule, or refused with a reason");
	check(read_ >= COPIES / 20 && refused >= COPIES / 2, "the changes reach both: at least 300 read, at least 3000 refused");
}

/* ---- 8. the command ---------------------------------------------------------------- */

/* FILE as a zyper.manifest: what to say, and what to return */
static int file_says(const char *path, char *say, size_t cap)
{
	static char text[ZYPACK_FILE_MAX + 1];
	char why[ZYPACK_WHY_MAX];
	zypack_manifest m;
	unsigned long total;
	size_t n, more;
	FILE *f = fopen(path, "rb");

	if (!f) {
		snprintf(say, cap, "%s: %s", path, strerror(errno));
		return 1;
	}
	n = fread(text, 1, sizeof text, f);
	total = (unsigned long)n;
	if (n == sizeof text) {
		char rest[4096];

		while ((more = fread(rest, 1, sizeof rest, f)) > 0) total += (unsigned long)more;
	}
	if (ferror(f)) {
		snprintf(say, cap, "%s: %s", path, strerror(errno));
		fclose(f);
		return 1;
	}
	fclose(f);
	if (total > ZYPACK_FILE_MAX) {
		snprintf(say, cap, "zyper.manifest: the file is %lu bytes, and a manifest is %d at most", total, ZYPACK_FILE_MAX);
		return 1;
	}
	if (!zypack_parse(text, n, &m, why, sizeof why)) {
		snprintf(say, cap, "%s", why);
		return 1;
	}
	/* A handheld reads past a key it does not know, for a later level's
	 * sake. Here the reader is as new as any key there is, so one it does
	 * not know is a key spelled wrong, and the app would lose it in silence. */
	if (m.unknown) {
		snprintf(say, cap, "zyper.manifest line %d: \"%s\" is no key of a manifest, and a handheld reads past it: "
		         "check its spelling", m.unknown_line, m.unknown_key);
		return 1;
	}
	snprintf(say, cap, "OK");
	return 0;
}

static int write_file(const char *path, const char *text, size_t n)
{
	FILE *f = fopen(path, "wb");
	int ok = f && fwrite(text, 1, n, f) == n;

	if (f) ok = fclose(f) == 0 && ok;
	return ok;
}

static void command(void)
{
	static const char PATH[] = "build-native/zypack-check.manifest";
	static char big[13000];
	char say[512], buf[1024];
	size_t n;

	printf("the command, on a file\n");
	check(write_file(PATH, CONTRACT, strlen(CONTRACT)) && file_says(PATH, say, sizeof say) == 0 && !strcmp(say, "OK"),
	      "the contract's example: OK, 0");
	n = changed(buf, "id block-drop\n", "id Block-Drop\n");
	check(write_file(PATH, buf, n) && file_says(PATH, say, sizeof say) == 1 &&
	      strstr(say, "zyper.manifest line 2: the id \"Block-Drop\" has a capital letter") == say,
	      "an id with a capital: the reason, 1");
	n = changed(buf, NULL, "memroy 192\ncontorl a Rotate\n");
	check(write_file(PATH, buf, n) && file_says(PATH, say, sizeof say) == 1 &&
	      strstr(say, "line 15: \"memroy\" is no key of a manifest") && strstr(say, "check its spelling"),
	      "a key spelled wrong, which a handheld reads past: refused here, by its line, 1");
	memset(big, 'a', sizeof big);
	check(write_file(PATH, big, sizeof big) && file_says(PATH, say, sizeof say) == 1 && strstr(say, "the file is 13000 bytes"),
	      "a file too big: its whole size, 1");
	check(write_file(PATH, "", 0) && file_says(PATH, say, sizeof say) == 1 && strstr(say, "the file is empty"),
	      "an empty file: 1");
	remove(PATH);
	check(file_says(PATH, say, sizeof say) == 1 && strstr(say, PATH), "a file that is not there: its name and why, 1");
}

int main(int argc, char **argv)
{
	if (argc == 2) {
		char say[512];
		int r = file_says(argv[1], say, sizeof say);

		puts(say);
		return r;
	}
	if (argc > 2) {
		fprintf(stderr, "usage: %s [zyper.manifest]\n", argv[0]);
		return 1;
	}
	reads();
	limits();
	refuses();
	not_text();
	pieces();
	reasons();
	changed_copies();
	command();
	printf("zypack: %d failed\n", fails);
	return fails != 0;
}
