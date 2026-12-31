/* SPDX-License-Identifier: MIT */
/* kinds.c: what a file is by its name's ending, and a size, a date and a
 * count in words. */
#include "files.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

static const struct {
	const char *ext;
	kind_id     k;
	const char *label;
	const char *art;
} KINDS[] = {
	/* Games, where the ending says the system: each wears that system's
	 * design. A disc image (chd) can be of several systems, so it says no
	 * more than that, and its folder is asked (art_wear). */
	{ "gba", K_GAME, "kind.gba", "GBA" }, { "gb", K_GAME, "kind.gb", "GB" },
	{ "gbc", K_GAME, "kind.gbc", "GBC" }, { "sfc", K_GAME, "kind.sfc", "SNES" },
	{ "smc", K_GAME, "kind.sfc", "SNES" }, { "nes", K_GAME, "kind.nes", "NES" },
	{ "nds", K_GAME, "kind.nds", "NDS" }, { "chd", K_GAME, "kind.chd", NULL },
	{ "png", K_PIC, "kind.png", NULL }, { "jpg", K_PIC, "kind.jpg", NULL }, { "jpeg", K_PIC, "kind.jpg", NULL },
	{ "bmp", K_PIC, "kind.bmp", NULL },
	{ "txt", K_TEXT, "kind.txt", NULL }, { "m3u", K_TEXT, "kind.m3u", NULL }, { "cfg", K_TEXT, "kind.cfg", NULL },
	{ "log", K_TEXT, "kind.log", NULL }, { "md", K_TEXT, "kind.txt", NULL },
	{ "mp3", K_MUSIC, "kind.mp3", NULL }, { "flac", K_MUSIC, "kind.flac", NULL }, { "ogg", K_MUSIC, "kind.ogg", NULL },
	{ "wav", K_MUSIC, "kind.wav", NULL }, { "m4a", K_MUSIC, "kind.m4a", NULL }, { "m4b", K_MUSIC, "kind.m4b", NULL },
	{ "mp4", K_VIDEO, "kind.mp4", NULL }, { "mkv", K_VIDEO, "kind.mkv", NULL },
	{ "zip", K_ZIP, "kind.zip", NULL },
	{ "srm", K_SAVE, "kind.srm", NULL }, { "sav", K_SAVE, "kind.srm", NULL },
	{ "epub", K_BOOK, "kind.epub", NULL },
	{ "bin", K_SYS, "kind.bin", NULL },
};

const char *name_dot(const char *name)
{
	const char *dot = strrchr(name, '.');

	/* A dot file's dot is its name's start, not an ending's */
	return dot && dot != name && dot[1] ? dot : "";
}

kind kind_of(const char *name)
{
	const char *dot = name_dot(name);
	kind none = { K_FILE, NULL, NULL };
	size_t i;

	if (!*dot) return none;
	for (i = 0; i < sizeof KINDS / sizeof *KINDS; i++) {
		if (!strcasecmp(dot + 1, KINDS[i].ext)) {
			kind k = { KINDS[i].k, KINDS[i].label, KINDS[i].art };

			return k;
		}
	}
	return none;
}

void kind_label(files *f, const char *name, bool folder, int kept, char *out, size_t room)
{
	const char *dot = name_dot(name);
	kind k = kind_of(name);
	char ext[16];
	size_t i;

	if (folder) {
		snprintf(out, room, "%s", W(f, kept ? "kind.kept" : "kind.folder"));
	} else if (k.label) {
		snprintf(out, room, "%s", W(f, k.label));
	} else if (*dot && strlen(dot + 1) < sizeof ext) {
		/* "XYZ file", for an ending of letters and digits */
		for (i = 0; dot[1 + i]; i++) {
			if (!isalnum((unsigned char)dot[1 + i])) break;
			ext[i] = (char)toupper((unsigned char)dot[1 + i]);
		}
		ext[i] = '\0';
		if (dot[1 + i] || !i) snprintf(out, room, "%s", W(f, "kind.file"));
		else say(out, room, W(f, "kind.ext"), ext, NULL, NULL);
	} else {
		snprintf(out, room, "%s", W(f, "kind.file"));
	}
}

void size_whole_gb(files *f, long long bytes, char *out, size_t room)
{
	/* A gigabyte is 1000 x 1000 x 1000 bytes, as a card's size is printed
	 * on it and as the system counts one (zy_size_text) */
	const long long gb = 1000LL * 1000 * 1000;
	char number[32];

	snprintf(number, sizeof number, "%lld", (bytes + gb / 2) / gb);
	say(out, room, W(f, "size.gb"), number, NULL, NULL);
}

void date_words(files *f, long long when, char *out, size_t room)
{
	static const char *const MONTH[] = {
		"month.1", "month.2", "month.3", "month.4", "month.5", "month.6",
		"month.7", "month.8", "month.9", "month.10", "month.11", "month.12",
	};
	time_t t = (time_t)when;
	struct tm tm;
	char day[8], year[8];

	if (!localtime_r(&t, &tm)) {
		snprintf(out, room, "%s", "");
		return;
	}
	snprintf(day, sizeof day, "%d", tm.tm_mday);
	snprintf(year, sizeof year, "%d", tm.tm_year + 1900);
	say(out, room, W(f, "date"), day, W(f, MONTH[tm.tm_mon]), year);
}

void items_words(files *f, long n, char *out, size_t room)
{
	char count[24];

	snprintf(count, sizeof count, "%ld", n);
	say(out, room, W(f, n == 1 ? "items.one" : "items.many"), count, NULL, NULL);
}

/* The bytes of the first `chars` characters of a UTF-8 text */
static size_t chars_bytes(const char *s, int chars)
{
	size_t at = 0;

	while (s[at] && chars > 0) {
		at++;
		while (((unsigned char)s[at] & 0xC0) == 0x80) at++;
		chars--;
	}
	return at;
}

static int chars_of(const char *s)
{
	int n = 0;

	for (; *s; s++) n += ((unsigned char)*s & 0xC0) != 0x80;
	return n;
}

void short_name(const char *name, int most, char *out, size_t room)
{
	const int n = chars_of(name);
	size_t head, tail;

	if (n <= most || most < 14) {
		snprintf(out, room, "%s", name);
		return;
	}
	/* Its start, and its last ten characters: the ending is among them */
	head = chars_bytes(name, most - 12);
	tail = chars_bytes(name, n - 10);
	snprintf(out, room, "%.*s\xe2\x80\xa6%s", (int)head, name, name + tail);
}

bool has_words(const char *text, const char *needle)
{
	const size_t n = strlen(needle);

	if (!n) return true;
	for (; *text; text++)
		if (!strncasecmp(text, needle, n)) return true;
	return false;
}

int name_cmp(const char *a, const char *b)
{
	const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;

	while (*x && *y) {
		if (isdigit(*x) && isdigit(*y)) {
			/* Two numbers: the longer one, zeros at the front aside, is
			 * the greater; of two as long, the first digit that differs */
			const unsigned char *xs, *ys;
			size_t xn, yn;

			while (*x == '0') x++;
			while (*y == '0') y++;
			xs = x;
			ys = y;
			while (isdigit(*x)) x++;
			while (isdigit(*y)) y++;
			xn = (size_t)(x - xs);
			yn = (size_t)(y - ys);
			if (xn != yn) return xn < yn ? -1 : 1;
			if (xn && memcmp(xs, ys, xn)) return memcmp(xs, ys, xn);
			continue;
		}
		if (tolower(*x) != tolower(*y)) return tolower(*x) < tolower(*y) ? -1 : 1;
		x++;
		y++;
	}
	if (*x || *y) return *x ? 1 : -1;
	/* The same but for capitals: one order, always */
	return strcmp(a, b);
}
