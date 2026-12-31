/* SPDX-License-Identifier: GPL-3.0-only */
/* What an app asks the system to change on a card: the request read, the
 * names held to their rules, the list of BIOS names (src/cardask.h says
 * why) */
#include "cardask.h"
#include "cardbios.h"
#include "cardown.h"

#include <string.h>

_Static_assert(CARDASK_A + CARDASK_A_ROOM == CARDASK_B && CARDASK_B + CARDASK_B_ROOM == CARDASK_RECORD,
               "a request's two texts fill it");
_Static_assert(CARDASK_NAME_MAX < CARDASK_A_ROOM && CARDASK_NAME_MAX < CARDASK_B_ROOM, "a name fits either text");
_Static_assert(CARDBIOS_LARGEST <= CARDASK_BIOS_MOST, "every BIOS a system lists is under the most one may be");

const char *cardask_result_text(int result)
{
	switch (result) {
	case CARDASK_DONE: return "done";
	case CARDASK_OWN: return "the name is ZyperOS's";
	case CARDASK_BAD_NAME: return "not a name a card takes";
	case CARDASK_EXISTS: return "the name is taken";
	case CARDASK_NOT_THERE: return "nothing there by that name";
	case CARDASK_NOT_EMPTY: return "the folder is not empty";
	case CARDASK_NOT_PLAIN: return "a link, or neither a folder nor a plain file";
	case CARDASK_NOT_BIOS: return "not a BIOS name a system lists";
	case CARDASK_TOO_LARGE: return "too large for a BIOS";
	case CARDASK_NO_ROOM: return "the card is full";
	case CARDASK_NO_SOURCE: return "the file to copy cannot be read";
	case CARDASK_GONE: return "the card went away";
	case CARDASK_BUSY: return "another request is at work";
	case CARDASK_FAILED: return "the card refused the change";
	case CARDASK_SEND_PART: return "some were sent";
	case CARDASK_SEND_NONE: return "none was sent";
	case CARDASK_SEND_REFUSED: return "the send was refused";
	}
	return "no result";
}

/* One of a record's texts: its bytes up to the first zero and zeros from
 * there to its end. Its length, or -1 for one with no zero or with a byte
 * after it. */
static long text_len(const unsigned char *t, size_t room)
{
	const unsigned char *end = memchr(t, '\0', room);
	size_t n, i;

	if (!end) return -1;
	n = (size_t)(end - t);
	for (i = n; i < room; i++)
		if (t[i]) return -1;
	return (long)n;
}

/* What a request is, as far as its shape goes: which texts it has */
static bool shape_ok(int what, int card, unsigned flags, uint32_t id, long na, long nb)
{
	if (what < CARDASK_MAKE || what > CARDASK_MOVED) return false;
	if (card != 0 && card != 1) return false;
	if (flags & ~(unsigned)CARDASK_REPLACE) return false;
	if (flags && what != CARDASK_BIOS_PUT) return false;
	if (id == 0) return false;
	if (na < 1 || na > CARDASK_NAME_MAX || nb < 0) return false;
	/* A send's two: no card of their own, `a` of one or two bytes (its
	 * digits are read by cardask_send_count) */
	if (what == CARDASK_SEND_PATH) return card == 0 && na == 1 && nb >= 1 && nb <= CARDASK_SEND_PATH_MAX;
	if (what == CARDASK_SEND) return card == 0 && na <= 2 && nb == 0;
	/* A move's two: a path each, as long as a send's may be */
	if (what == CARDASK_MOVED_FROM || what == CARDASK_MOVED) return card == 0 && na == 1 && nb >= 1 && nb <= CARDASK_SEND_PATH_MAX;
	switch (what) {
	case CARDASK_RENAME: return nb >= 1 && nb <= CARDASK_NAME_MAX;
	case CARDASK_BIOS_PUT: return nb >= 1;
	case CARDASK_BIOS_REMOVE: return nb == 0 && card == 0;
	}
	return nb == 0;
}

int cardask_send_count(const struct cardask *ask)
{
	int n = 0;
	const char *p;

	if (ask->what != CARDASK_SEND || !ask->a[0]) return 0;
	for (p = ask->a; *p; p++) {
		if (*p < '0' || *p > '9') return 0;
		n = n * 10 + (*p - '0');
	}
	/* No "07": one way to write a number */
	return ask->a[0] != '0' && n <= CARDASK_SEND_MOST ? n : 0;
}

bool cardask_read(const unsigned char record[CARDASK_RECORD], struct cardask *out)
{
	const long na = text_len(record + CARDASK_A, CARDASK_A_ROOM);
	const long nb = text_len(record + CARDASK_B, CARDASK_B_ROOM);
	const uint32_t id = (uint32_t)record[4] | (uint32_t)record[5] << 8 | (uint32_t)record[6] << 16 |
	                    (uint32_t)record[7] << 24;

	memset(out, 0, sizeof *out);
	if (record[0] != CARDASK_MARK || !shape_ok(record[1], record[2], record[3], id, na, nb)) return false;
	out->what = record[1];
	out->card = record[2];
	out->replace = (record[3] & CARDASK_REPLACE) != 0;
	out->id = id;
	memcpy(out->a, record + CARDASK_A, (size_t)na);
	memcpy(out->b, record + CARDASK_B, (size_t)nb);
	return true;
}

bool cardask_write(const struct cardask *ask, unsigned char record[CARDASK_RECORD])
{
	const void *za = memchr(ask->a, '\0', sizeof ask->a), *zb = memchr(ask->b, '\0', sizeof ask->b);
	const long na = za ? (long)((const char *)za - ask->a) : -1, nb = zb ? (long)((const char *)zb - ask->b) : -1;

	memset(record, 0, CARDASK_RECORD);
	if (!shape_ok(ask->what, ask->card, ask->replace ? CARDASK_REPLACE : 0, ask->id, na, nb)) return false;
	record[0] = CARDASK_MARK;
	record[1] = (unsigned char)ask->what;
	record[2] = (unsigned char)ask->card;
	record[3] = ask->replace ? CARDASK_REPLACE : 0;
	record[4] = (unsigned char)(ask->id & 0xff);
	record[5] = (unsigned char)(ask->id >> 8 & 0xff);
	record[6] = (unsigned char)(ask->id >> 16 & 0xff);
	record[7] = (unsigned char)(ask->id >> 24 & 0xff);
	memcpy(record + CARDASK_A, ask->a, (size_t)na);
	memcpy(record + CARDASK_B, ask->b, (size_t)nb);
	return true;
}

void cardask_said(unsigned char said[CARDASK_SAID], uint32_t id, int result)
{
	said[0] = CARDASK_SAID_MARK;
	said[1] = (unsigned char)result;
	said[2] = said[3] = 0;
	said[4] = (unsigned char)(id & 0xff);
	said[5] = (unsigned char)(id >> 8 & 0xff);
	said[6] = (unsigned char)(id >> 16 & 0xff);
	said[7] = (unsigned char)(id >> 24 & 0xff);
}

bool cardask_said_read(const unsigned char said[CARDASK_SAID], uint32_t *id, int *result)
{
	if (said[0] != CARDASK_SAID_MARK || said[1] >= CARDASK_RESULTS || said[2] || said[3]) return false;
	*result = said[1];
	*id = (uint32_t)said[4] | (uint32_t)said[5] << 8 | (uint32_t)said[6] << 16 | (uint32_t)said[7] << 24;
	return *id != 0;
}

static void put32(unsigned char *at, uint32_t v)
{
	at[0] = (unsigned char)(v & 0xff);
	at[1] = (unsigned char)(v >> 8 & 0xff);
	at[2] = (unsigned char)(v >> 16 & 0xff);
	at[3] = (unsigned char)(v >> 24 & 0xff);
}

static uint32_t get32(const unsigned char *at)
{
	return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

void cardask_far(unsigned char record[CARDASK_FAR], uint32_t id, uint32_t done, uint32_t total)
{
	record[0] = CARDASK_FAR_MARK;
	record[1] = record[2] = record[3] = 0;
	put32(record + 4, id);
	put32(record + 8, done);
	put32(record + 12, total);
}

bool cardask_far_read(const unsigned char record[CARDASK_FAR], uint32_t *id, uint32_t *done, uint32_t *total)
{
	if (record[0] != CARDASK_FAR_MARK || record[1] || record[2] || record[3]) return false;
	*id = get32(record + 4);
	*done = get32(record + 8);
	*total = get32(record + 12);
	return *id != 0 && *done <= *total;
}

/* ---- The names ---- */

/* Whether the `n` bytes at `s` are whole UTF-8: each character in its
 * shortest form, none above U+10FFFF, no half of a UTF-16 pair */
static bool utf8_whole(const unsigned char *s, size_t n)
{
	size_t i = 0;

	while (i < n) {
		const unsigned char c = s[i];
		unsigned long cp;
		size_t more, k;

		if (c < 0x80) {
			i++;
			continue;
		}
		if (c >= 0xc2 && c <= 0xdf) more = 1;
		else if (c >= 0xe0 && c <= 0xef) more = 2;
		else if (c >= 0xf0 && c <= 0xf4) more = 3;
		else return false;
		if (i + more >= n) return false;
		cp = c & (0xffu >> (more + 2));
		for (k = 1; k <= more; k++) {
			if ((s[i + k] & 0xc0) != 0x80) return false;
			cp = cp << 6 | (s[i + k] & 0x3f);
		}
		if ((more == 2 && cp < 0x800) || (more == 3 && cp < 0x10000) || cp > 0x10ffff) return false;
		if (cp >= 0xd800 && cp <= 0xdfff) return false;
		i += more + 1;
	}
	return true;
}

bool cardask_short_twin(const char *name)
{
	const char *dot = strrchr(name, '.');
	const size_t n = strlen(name), base = dot ? (size_t)(dot - name) : n;
	size_t i = base;

	/* Eight at the most before the dot, three after it */
	if (base < 2 || base > 8 || (dot && n - base - 1 > 3)) return false;
	while (i > 0 && name[i - 1] >= '0' && name[i - 1] <= '9') i--;
	return i < base && i > 0 && name[i - 1] == '~';
}

enum cardask_name cardask_name_there(const char *name)
{
	const size_t n = name ? strlen(name) : 0;

	if (n < 1 || n > CARDASK_NAME_MAX || strchr(name, '/')) return CARDASK_NAME_BAD;
	return cardown_free(name) ? CARDASK_NAME_OK : CARDASK_NAME_OWN;
}

enum cardask_name cardask_name_new(const char *name)
{
	const size_t n = name ? strlen(name) : 0;
	size_t i;

	if (n < 1 || n > CARDASK_NAME_MAX) return CARDASK_NAME_BAD;
	if (!utf8_whole((const unsigned char *)name, n)) return CARDASK_NAME_BAD;
	for (i = 0; i < n; i++) {
		const unsigned char c = (unsigned char)name[i];

		if (c < 0x20 || c == 0x7f || strchr("\"*/:<>?\\|", c)) return CARDASK_NAME_BAD;
	}
	/* A dot name is the system's, said as that and not as a bad name */
	if (name[0] == '.') return CARDASK_NAME_OWN;
	if (name[0] == ' ' || name[n - 1] == ' ' || name[n - 1] == '.') return CARDASK_NAME_BAD;
	if (cardask_short_twin(name)) return CARDASK_NAME_BAD;
	return cardown_free(name) ? CARDASK_NAME_OK : CARDASK_NAME_OWN;
}

/* ---- Bios ---- */

#define NBIOS ((int)(sizeof CARDBIOS / sizeof CARDBIOS[0]))

int cardask_bios_count(void)
{
	return NBIOS;
}

const char *cardask_bios_name(int i)
{
	return i >= 0 && i < NBIOS ? CARDBIOS[i].name : NULL;
}

const char *cardask_bios_system(int i)
{
	return i >= 0 && i < NBIOS ? CARDBIOS[i].system : NULL;
}

bool cardask_bios_runs(const char *name)
{
#define X(n) n,
	static const char *const runs[] = { CARDASK_BIOS_RUNS(X) };
#undef X
	size_t i, k;

	for (i = 0; name && i < sizeof runs / sizeof runs[0]; i++) {
		char head[32];

		for (k = 0; runs[i][k] && name[k] && k < sizeof head - 1; k++) head[k] = name[k];
		head[k] = '\0';
		if (cardown_same(head, runs[i])) return true;
	}
	return false;
}

int cardask_bios(const char *name)
{
	int i;

	if (!name || cardask_bios_runs(name)) return -1;
	for (i = 0; i < NBIOS; i++)
		if (cardown_same(name, CARDBIOS[i].name)) return i;
	return -1;
}

bool cardask_path_ok(const char *path)
{
	const size_t n = path ? strlen(path) : 0;
	size_t i, part = 0;

	if (n < 1 || n >= CARDASK_B_ROOM || path[0] == '/' || path[n - 1] == '/') return false;
	for (i = 0; i <= n; i++) {
		if (i < n && path[i] != '/') continue;
		if (i == part) return false;
		if (i - part == 1 && path[part] == '.') return false;
		if (i - part == 2 && path[part] == '.' && path[part + 1] == '.') return false;
		if (i - part > CARDASK_NAME_MAX) return false;
		part = i + 1;
	}
	return true;
}
