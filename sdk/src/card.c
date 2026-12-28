/* SPDX-License-Identifier: MIT */
/* What the system changes on a card for an app with the card permission: a
 * folder made, renamed or removed at a card's top, and a BIOS file put into
 * Bios or taken out (zyper.h, "What the system changes on a card").
 *
 * Both places are read only to an app, so an app asks. On a handheld the
 * system gives it two pipes for that, named by the env ZY_CARD_ASK and
 * ZY_CARD_SAID: a request is one record of ZY__CARD_RECORD bytes written
 * into the first, whole or not at all, and its answer ZY__CARD_SAID bytes
 * read from the second, by zy_poll, whenever it comes. Nothing here waits
 * for the card: a call returns as soon as the record is in the pipe.
 *
 *   0          ZY__CARD_MARK
 *   1          what: ZY__CARD_MAKE, _RENAME, _REMOVE, _BIOS_PUT, _BIOS_REMOVE
 *   2          which card: 0 the system's, 1 the second; for _BIOS_PUT the
 *              card the file to copy is on
 *   3          ZY__CARD_REPLACE, or 0
 *   4..7       the request's number, its low byte first
 *   8..263     a name, and zeros to the end
 *   264..1023  the new name of a rename, or the path of the file to copy
 *              under its card's top; and zeros to the end
 *
 * The answer: ZY__CARD_SAID_MARK, a zy_card_result, two zeros, the number.
 * And while a BIOS file is copied, a few times a second, how far the copy
 * is: ZY__CARD_FAR bytes, ZY__CARD_FAR_MARK, three zeros, the number, the
 * bytes copied and the bytes there are, which zy_poll gives as
 * ZY_EV_CARD_PROGRESS.
 *
 * The system decides, by its own table of names, and what the library
 * knows of that table is written out for it (cardnames.h): the names at a
 * card's top that are the system's, and the file names the systems list as
 * a BIOS. A name the library can refuse at once is refused here, with
 * nothing asked; the system holds every name to the same rules again.
 *
 * On a computer there is no system to ask. The cards are a stand-in beside
 * the program (dirs.c), and the change is done here, by the same rules,
 * with its result still given as the event on a later round of the app's
 * loop, so an app meets one order of things everywhere. A BIOS file is
 * copied there as the system copies one, a piece a round, with the same
 * word on how far it is. The stand-in's folders are read only by their
 * modes where the box has them read only (dirs.c), so each change is made
 * with the write bit given back for it, and the modes set again after. */
#include "internal.h"
#include "cardnames.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define COUNT(list) (sizeof (list) / sizeof (list)[0])

/* The system card's folder of BIOS files */
#define BIOS_DIR "Bios"
/* The name a BIOS file is copied under until it is whole */
#define BIOS_PART ".zyperos-bios.zyperos-new"

/* ---- The names ---- */

static char low(char c)
{
	return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

/* Two names a card holds to be one: any case of an ASCII letter */
static bool same(const char *a, const char *b)
{
	for (; *a && *b; a++, b++)
		if (low(*a) != low(*b)) return false;
	return *a == *b;
}

/* Whether `name` starts as `head` does, in any case */
static bool starts(const char *name, const char *head)
{
	for (; *head; name++, head++)
		if (low(*name) != low(*head)) return false;
	return true;
}

static bool listed(const char *const *list, size_t n, const char *name)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (same(name, list[i])) return true;
	return false;
}

/* A device's name to Windows: CON, PRN, AUX, NUL, COM1 to COM9, LPT1 to LPT9 */
static bool windows_keeps(const char *name)
{
	if (same(name, "CON") || same(name, "PRN") || same(name, "AUX") || same(name, "NUL")) return true;
	return strlen(name) == 4 && name[3] >= '1' && name[3] <= '9' && (starts(name, "COM") || starts(name, "LPT"));
}

/* What a name at a card's top is for an app: the layer the box gives a
 * folder of that name */
static zy_card_top top_kind(const char *name)
{
	size_t i;

	if (!name || !name[0] || name[0] == '.') return ZY_TOP_HIDDEN;
	for (i = 0; i < COUNT(ZY__CARD_STEMS); i++) {
		const size_t n = strlen(ZY__CARD_STEMS[i]);

		if (starts(name, ZY__CARD_STEMS[i]) && (name[n] == '\0' || name[n] == '.')) return ZY_TOP_HIDDEN;
	}
	if (listed(ZY__CARD_HIDDEN, COUNT(ZY__CARD_HIDDEN), name)) return ZY_TOP_HIDDEN;
	if (listed(ZY__CARD_KEPT, COUNT(ZY__CARD_KEPT), name)) return ZY_TOP_KEPT;
	if (listed(ZY__CARD_RUNS, COUNT(ZY__CARD_RUNS), name)) return ZY_TOP_KEPT;
	if (listed(ZY__CARD_GAMES, COUNT(ZY__CARD_GAMES), name)) return ZY_TOP_GAMES;
	return ZY_TOP_OPEN;
}

zy_card_top zy_card_top_kind(zy_app *app, const char *name)
{
	(void)app;
	return top_kind(name);
}

/* A name that is not the player's to take: every one that is not an open
 * folder's, and of those the folders the system makes for the player's
 * files, a computer's own, and the names Windows keeps */
static bool own(const char *name)
{
	return top_kind(name) != ZY_TOP_OPEN || listed(ZY__CARD_SHELF, COUNT(ZY__CARD_SHELF), name) ||
	       listed(ZY__CARD_LITTER, COUNT(ZY__CARD_LITTER), name) || windows_keeps(name);
}

bool zy_card_own(zy_app *app, const char *name)
{
	(void)app;
	return own(name);
}

bool zy_card_litter(zy_app *app, const char *name)
{
	(void)app;
	return name && listed(ZY__CARD_LITTER, COUNT(ZY__CARD_LITTER), name);
}

const char *zy__card_hidden(int i)
{
	if (i < 0) return NULL;
	if ((size_t)i < COUNT(ZY__CARD_STEMS)) return ZY__CARD_STEMS[i];
	i -= (int)COUNT(ZY__CARD_STEMS);
	return (size_t)i < COUNT(ZY__CARD_HIDDEN) ? ZY__CARD_HIDDEN[i] : NULL;
}

bool zy__card_ports(const char *name)
{
	return name && listed(ZY__CARD_PORTS, COUNT(ZY__CARD_PORTS), name);
}

bool zy__card_runs(const char *name)
{
	return name && listed(ZY__CARD_RUNS, COUNT(ZY__CARD_RUNS), name);
}

const char *zy__card_runs_in(const char *top, int i)
{
	size_t k;

	for (k = 0; top && i >= 0 && k < COUNT(ZY__CARD_RUNS_IN); k++)
		if (same(top, ZY__CARD_RUNS_IN[k].top) && i-- == 0) return ZY__CARD_RUNS_IN[k].folder;
	return NULL;
}

zy_card_in zy_card_in_kind(zy_app *app, const char *top, const char *name)
{
	int i;

	(void)app;
	if (!name || !name[0]) return ZY_IN_PLAIN;
	/* At a card's top, or in a games root: its ports, and the folders of
	 * the systems whose games are programs */
	if (!top || top_kind(top) == ZY_TOP_GAMES) {
		if (zy__card_ports(name)) return ZY_IN_PORTS;
		return zy__card_runs(name) ? ZY_IN_PROGRAMS : ZY_IN_PLAIN;
	}
	/* In a folder of the player's: what such a system loads from there */
	for (i = 0; zy__card_runs_in(top, i); i++)
		if (same(name, zy__card_runs_in(top, i))) return ZY_IN_PROGRAMS;
	return ZY_IN_PLAIN;
}

const char *zy__art_key(const char *key)
{
	size_t i;

	for (i = 0; key && i < COUNT(ZY__ART_KEYS); i++)
		if (same(key, ZY__ART_KEYS[i])) return ZY__ART_KEYS[i];
	return NULL;
}

/* Whether the `n` bytes at `s` are whole UTF-8 */
static bool utf8(const unsigned char *s, size_t n)
{
	size_t i = 0, k;

	while (i < n) {
		const unsigned char c = s[i];
		unsigned long cp;
		size_t more;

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

/* The shape of the short name FAT keeps beside a long one (DEVELO~1,
 * ZYPERO~1.NEX): eight bytes at the most, a "~" and digits at their end,
 * three at the most after a dot */
static bool short_twin(const char *name)
{
	const char *dot = strrchr(name, '.');
	const size_t n = strlen(name), base = dot ? (size_t)(dot - name) : n;
	size_t i = base;

	if (base < 2 || base > 8 || (dot && n - base - 1 > 3)) return false;
	while (i > 0 && name[i - 1] >= '0' && name[i - 1] <= '9') i--;
	return i < base && i > 0 && name[i - 1] == '~';
}

zy_card_result zy__card_name_there(const char *name)
{
	const size_t n = name ? strlen(name) : 0;

	if (n < 1 || n > ZY__CARD_NAME_MAX || strchr(name, '/')) return ZY_CARD_BAD_NAME;
	return own(name) ? ZY_CARD_OWN : ZY_CARD_DONE;
}

zy_card_result zy__card_name_new(const char *name)
{
	const size_t n = name ? strlen(name) : 0;
	size_t i;

	if (n < 1 || n > ZY__CARD_NAME_MAX || !utf8((const unsigned char *)name, n)) return ZY_CARD_BAD_NAME;
	for (i = 0; i < n; i++) {
		const unsigned char c = (unsigned char)name[i];

		if (c < 0x20 || c == 0x7f || strchr("\"*/:<>?\\|", c)) return ZY_CARD_BAD_NAME;
	}
	if (name[0] == '.') return ZY_CARD_OWN;
	if (name[0] == ' ' || name[n - 1] == ' ' || name[n - 1] == '.' || short_twin(name)) return ZY_CARD_BAD_NAME;
	return own(name) ? ZY_CARD_OWN : ZY_CARD_DONE;
}

/* Which of the BIOS names `name` is, in any case; -1 for none, and for
 * one in a place of Bios the system runs programs from */
static int bios(const char *name)
{
	size_t i;

	if (!name) return -1;
	for (i = 0; i < COUNT(ZY__BIOS_RUNS); i++)
		if (starts(name, ZY__BIOS_RUNS[i])) return -1;
	for (i = 0; i < COUNT(ZY__BIOS); i++)
		if (same(name, ZY__BIOS[i].name)) return (int)i;
	return -1;
}

bool zy_card_bios_known(zy_app *app, const char *name, const char **system)
{
	const int i = bios(name);

	(void)app;
	if (system) *system = i < 0 ? NULL : ZY__BIOS[i].system;
	return i >= 0;
}

bool zy_card_bios_optional(zy_app *app, const char *name)
{
	const int i = bios(name);

	(void)app;
	return i >= 0 && ZY__BIOS[i].optional;
}

const char *zy_card_result_text(zy_card_result result)
{
	switch (result) {
	case ZY_CARD_DONE: return "done";
	case ZY_CARD_OWN: return "the name is ZyperOS's";
	case ZY_CARD_BAD_NAME: return "not a name a card takes";
	case ZY_CARD_EXISTS: return "the name is taken";
	case ZY_CARD_NOT_THERE: return "nothing there by that name";
	case ZY_CARD_NOT_EMPTY: return "the folder is not empty";
	case ZY_CARD_NOT_PLAIN: return "a link, or neither a folder nor a plain file";
	case ZY_CARD_NOT_BIOS: return "not a BIOS name a system lists";
	case ZY_CARD_TOO_LARGE: return "too large for a BIOS";
	case ZY_CARD_NO_ROOM: return "the card is full";
	case ZY_CARD_NO_SOURCE: return "the file to copy cannot be read";
	case ZY_CARD_GONE: return "the card went away";
	case ZY_CARD_BUSY: return "another change is at work";
	case ZY_CARD_FAILED: return "the card refused the change";
	case ZY_CARD_NOT_ALLOWED: return "no card permission";
	}
	return "no result";
}

/* ---- A folder's own list ---- */

/* The entry of the folder `dir` that is `name`, letter for letter or else
 * in another case: its own spelling into `real`. 0 for none, 1 for one, 2
 * for several in other cases and none letter for letter, -1 where the
 * folder cannot be read. */
static int entry(const char *dir, const char *name, char real[ZY__CARD_A_ROOM])
{
	DIR *list = opendir(dir);
	struct dirent *e;
	int twins = 0;

	real[0] = '\0';
	if (!list) return -1;
	while ((e = readdir(list)) != NULL) {
		if (strlen(e->d_name) > ZY__CARD_NAME_MAX || !same(e->d_name, name)) continue;
		if (strcmp(e->d_name, name) == 0) {
			twins = 1;
			strcpy(real, name);
			break;
		}
		twins++;
		strcpy(real, e->d_name);
	}
	closedir(list);
	return twins > 2 ? 2 : twins;
}

/* `dir`/`name` into `path`, whole or not at all */
static bool in(char *path, size_t room, const char *dir, const char *name)
{
	const int n = snprintf(path, room, "%s/%s", dir, name);

	return n > 0 && (size_t)n < room;
}

/* What a change that failed with `e` is */
static zy_card_result of_errno(int e)
{
	switch (e) {
	case EEXIST: return ZY_CARD_EXISTS;
	case ENOTEMPTY: return ZY_CARD_NOT_EMPTY;
	case ENOENT: return ZY_CARD_NOT_THERE;
	case ELOOP:
	case ENOTDIR: return ZY_CARD_NOT_PLAIN;
	case ENOSPC:
#ifdef EDQUOT
	case EDQUOT:
#endif
		return ZY_CARD_NO_ROOM;
	case EIO:
	case ENODEV:
	case ENXIO: return ZY_CARD_GONE;
	}
	return ZY_CARD_FAILED;
}

/* ---- The stand-in: the change done here ---- */

static zy_card_result here_make(const char *top, const char *name)
{
	char real[ZY__CARD_A_ROOM], path[1200];
	const int r = entry(top, name, real);

	if (r != 0) return r < 0 ? ZY_CARD_FAILED : ZY_CARD_EXISTS;
	if (!in(path, sizeof path, top, name)) return ZY_CARD_BAD_NAME;
	return mkdir(path, 0755) == 0 ? ZY_CARD_DONE : of_errno(errno);
}

/* What a rename of `from` to `to` at `top` would come to, with nothing
 * changed: ZY_CARD_DONE for one to make, the entry's own spelling into
 * `real` */
/* A name that is one of the system's own, a dash and more: what the system
 * writes at a card's top as a plain file (src/cardown.h's
 * cardown_system_file) */
static bool system_file(const char *name)
{
	size_t i;

	for (i = 0; i < COUNT(ZY__CARD_STEMS); i++) {
		const size_t n = strlen(ZY__CARD_STEMS[i]);

		if (starts(name, ZY__CARD_STEMS[i]) && name[n] == '-') return true;
	}
	return false;
}

static zy_card_result rename_look(const char *top, const char *from, const char *to, char real[ZY__CARD_A_ROOM])
{
	char twin[ZY__CARD_A_ROOM], a[1200];
	struct stat st;
	int r = entry(top, from, real);

	if (r != 1) return r == 0 ? ZY_CARD_NOT_THERE : ZY_CARD_FAILED;
	if (!in(a, sizeof a, top, real)) return ZY_CARD_BAD_NAME;
	if (lstat(a, &st) != 0 || (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode))) return ZY_CARD_NOT_PLAIN;
	/* A plain file the system wrote at the top under its own name (the
	 * system's rule, src/carddo.c): its name stays */
	if (S_ISREG(st.st_mode) && system_file(real)) return ZY_CARD_OWN;
	if (strcmp(real, to) == 0) return ZY_CARD_DONE;
	/* The new name is free, or is this entry's own in another case */
	r = entry(top, to, twin);
	if (r < 0 || r > 1 || (r == 1 && strcmp(twin, real) != 0)) return r < 0 ? ZY_CARD_FAILED : ZY_CARD_EXISTS;
	return ZY_CARD_DONE;
}

/* The stand-in's name aside for a rename to other capitals: a dot name,
 * which no app is shown */
#define HERE_ASIDE ".zyper-aside"

static zy_card_result here_rename(const char *top, const char *from, const char *to)
{
	char real[ZY__CARD_A_ROOM], a[1200], b[1200];
	const zy_card_result why = rename_look(top, from, to, real);

	if (why != ZY_CARD_DONE || strcmp(real, to) == 0) return why;
	if (!in(a, sizeof a, top, real) || !in(b, sizeof b, top, to)) return ZY_CARD_BAD_NAME;
	{
		/* Its own name in another case, on a disk that holds the two to be
		 * one entry: Linux answers a rename of an entry to itself with
		 * done and changes nothing, so the spelling would stay. It goes
		 * by a name aside, as the system does it at a card's top
		 * (src/carddo.c), and back where the second step fails. */
		char aside[1200];
		struct stat sa, sb;

		if (lstat(a, &sa) == 0 && lstat(b, &sb) == 0 && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino) {
			if (!in(aside, sizeof aside, top, HERE_ASIDE)) return ZY_CARD_BAD_NAME;
			if (lstat(aside, &sb) == 0) return ZY_CARD_FAILED;
			if (rename(a, aside) != 0) return of_errno(errno);
			if (rename(aside, b) != 0) {
				const zy_card_result failed = of_errno(errno);

				(void)rename(aside, a);
				return failed;
			}
			return ZY_CARD_DONE;
		}
	}
	return rename(a, b) == 0 ? ZY_CARD_DONE : of_errno(errno);
}

static zy_card_result here_remove(const char *top, const char *name)
{
	char real[ZY__CARD_A_ROOM], path[1200];
	struct stat st;
	const int r = entry(top, name, real);

	if (r != 1) return r == 0 ? ZY_CARD_NOT_THERE : ZY_CARD_FAILED;
	if (!in(path, sizeof path, top, real) || lstat(path, &st) != 0) return ZY_CARD_NOT_THERE;
	if (S_ISREG(st.st_mode) && system_file(real)) return ZY_CARD_OWN;
	if (S_ISREG(st.st_mode)) return unlink(path) == 0 ? ZY_CARD_DONE : of_errno(errno);
	if (!S_ISDIR(st.st_mode)) return ZY_CARD_NOT_PLAIN;
	if (rmdir(path) == 0) return ZY_CARD_DONE;
	return errno == EEXIST ? ZY_CARD_NOT_EMPTY : of_errno(errno);
}

/* The folder a BIOS file named as the list spells it goes to or is in,
 * into `dir`: Bios at the card's top, or the one folder of it the name
 * has, each by the spelling the card has it under and never a link; made
 * where missing and `make` says so. Where its own name starts in *file. */
static zy_card_result bios_folder(const char *top, const char *spelled, bool make, char *dir, size_t room,
                                  const char **file)
{
	const char *slash = strchr(spelled, '/');
	char real[ZY__CARD_A_ROOM], sub[ZY__CARD_A_ROOM], at[1200];
	struct stat st;
	int r, step;

	*file = slash ? slash + 1 : spelled;
	snprintf(at, sizeof at, "%s", top);
	for (step = 0; step < (slash ? 2 : 1); step++) {
		const char *name = BIOS_DIR;

		if (step == 1) {
			memcpy(sub, spelled, (size_t)(slash - spelled));
			sub[slash - spelled] = '\0';
			name = sub;
		}
		r = entry(at, name, real);
		if (r < 0 || r > 1) return ZY_CARD_FAILED;
		if (!in(dir, room, at, r == 1 ? real : name)) return ZY_CARD_FAILED;
		if (r == 0) {
			if (!make) return ZY_CARD_NOT_THERE;
			if (mkdir(dir, 0755) != 0) return of_errno(errno);
		}
		if (lstat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) return ZY_CARD_NOT_PLAIN;
		snprintf(at, sizeof at, "%s", dir);
	}
	return ZY_CARD_DONE;
}

/* The copy at work ended, its files closed and, where it did not come to
 * its name, its part gone */
static void job_end(struct zy_card *c, bool part_too)
{
	char part[1300];

	if (c->job.src >= 0) close(c->job.src);
	if (c->job.dst >= 0) close(c->job.dst);
	if (part_too && in(part, sizeof part, c->job.dir, BIOS_PART)) unlink(part);
	memset(&c->job, 0, sizeof c->job);
	c->job.src = c->job.dst = -1;
}

/* A BIOS file's copy begun: every refusal that needs no byte copied said
 * now, and ZY_CARD_DONE for a copy that here_put_step goes on with */
static zy_card_result here_put_begin(struct zy_card *c, const char *top, const char *from, int which, bool replace)
{
	char part[1300], to[1500];
	zy_card_result why;
	const char *file;
	struct stat st;
	int src, dst, r;

	/* The file itself, a plain one: never what a link leads to */
	if ((src = open(from, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC)) < 0) return ZY_CARD_NO_SOURCE;
	if (fstat(src, &st) != 0 || !S_ISREG(st.st_mode)) {
		close(src);
		return ZY_CARD_NO_SOURCE;
	}
	if ((unsigned long long)st.st_size > ZY__BIOS_MOST) {
		close(src);
		return ZY_CARD_TOO_LARGE;
	}
	c->total = (unsigned long long)st.st_size;
	c->done = 0;
	c->job.old[0] = '\0';
	why = bios_folder(top, ZY__BIOS[which].name, true, c->job.dir, sizeof c->job.dir, &file);
	if (why == ZY_CARD_DONE) {
		r = entry(c->job.dir, file, c->job.old);
		if (r < 0 || r > 1) {
			why = ZY_CARD_FAILED;
		} else if (r == 1) {
			if (!in(to, sizeof to, c->job.dir, c->job.old) || lstat(to, &st) != 0 || !S_ISREG(st.st_mode)) why = ZY_CARD_NOT_PLAIN;
			else if (!replace) why = ZY_CARD_EXISTS;
		}
	}
	if (why != ZY_CARD_DONE || !in(part, sizeof part, c->job.dir, BIOS_PART)) {
		close(src);
		return why != ZY_CARD_DONE ? why : ZY_CARD_FAILED;
	}
	unlink(part);
	if ((dst = open(part, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644)) < 0) {
		why = of_errno(errno);
		close(src);
		return why;
	}
	c->job.on = true;
	c->job.replace = replace;
	c->job.src = src;
	c->job.dst = dst;
	snprintf(c->job.file, sizeof c->job.file, "%s", file);
	return ZY_CARD_DONE;
}

/* The copy whole: written out, then under its name. One name for a BIOS
 * file: the one it takes the place of goes where the card told its
 * spelling apart. */
static zy_card_result here_put_finish(struct zy_card *c)
{
	char part[1300], to[1500], twin[1500];
	struct stat was, st;
	int r;

	if (fsync(c->job.dst) != 0) return of_errno(errno);
	r = close(c->job.dst);
	c->job.dst = -1;
	if (r != 0) return of_errno(errno);
	if (!in(part, sizeof part, c->job.dir, BIOS_PART) || !in(to, sizeof to, c->job.dir, c->job.file)) return ZY_CARD_FAILED;
	if (rename(part, to) != 0) return of_errno(errno);
	if (c->job.old[0] && strcmp(c->job.old, c->job.file) != 0 && in(twin, sizeof twin, c->job.dir, c->job.old) &&
	    lstat(twin, &was) == 0 && lstat(to, &st) == 0 && (was.st_ino != st.st_ino || was.st_dev != st.st_dev))
		unlink(twin);
	return ZY_CARD_DONE;
}

/* One more piece of it: true while it goes on, false with its result in
 * *result once it has ended. A copy that fails leaves nothing behind. */
static bool here_put_step(struct zy_card *c, zy_card_result *result)
{
	static unsigned char piece[64 * 1024];
	zy_card_result why = ZY_CARD_DONE;
	unsigned long long turn = 0;
	bool whole = false;
	ssize_t n;

	while (why == ZY_CARD_DONE && !whole && turn < ZY__CARD_PIECE) {
		ssize_t at = 0, w;

		n = read(c->job.src, piece, sizeof piece);
		if (n < 0 && errno == EINTR) continue;
		if (n < 0) why = ZY_CARD_NO_SOURCE;
		else if (n == 0) whole = true;
		/* It grew under the copy */
		else if ((c->done += (unsigned long long)n) > ZY__BIOS_MOST) why = ZY_CARD_TOO_LARGE;
		while (why == ZY_CARD_DONE && !whole && at < n) {
			w = write(c->job.dst, piece + at, (size_t)(n - at));
			if (w < 0 && errno == EINTR) continue;
			if (w <= 0) why = w < 0 ? of_errno(errno) : ZY_CARD_FAILED;
			else at += w;
		}
		if (n > 0) turn += (unsigned long long)n;
	}
	if (why == ZY_CARD_DONE && !whole) return true;
	if (why == ZY_CARD_DONE) why = here_put_finish(c);
	job_end(c, why != ZY_CARD_DONE);
	*result = why;
	return false;
}

static zy_card_result here_bios_remove(const char *top, int which)
{
	char dir[1200], real[ZY__CARD_A_ROOM], path[1500];
	const char *file;
	struct stat st;
	const zy_card_result why = bios_folder(top, ZY__BIOS[which].name, false, dir, sizeof dir, &file);
	int r;

	if (why != ZY_CARD_DONE) return why;
	r = entry(dir, file, real);
	if (r != 1) return r == 0 ? ZY_CARD_NOT_THERE : ZY_CARD_FAILED;
	if (!in(path, sizeof path, dir, real) || lstat(path, &st) != 0) return ZY_CARD_NOT_THERE;
	if (!S_ISREG(st.st_mode)) return ZY_CARD_NOT_PLAIN;
	return unlink(path) == 0 ? ZY_CARD_DONE : of_errno(errno);
}

bool zy_card_bios_list(zy_app *app, int i, const char **name, const char **system, bool *on_card)
{
	char dir[1200], real[ZY__CARD_A_ROOM], path[1500];
	const char *top = app ? zy_dir(app, ZY_DIR_CARD) : NULL, *file;
	struct stat st;

	if (name) *name = NULL;
	if (system) *system = NULL;
	if (on_card) *on_card = false;
	if (i < 0 || (size_t)i >= COUNT(ZY__BIOS)) return false;
	if (name) *name = ZY__BIOS[i].name;
	if (system) *system = ZY__BIOS[i].system;
	/* Bios is read by an app as any kept folder is; only a plain file by
	 * that name is the BIOS */
	if (on_card && top && app->dirs.whole &&
	    bios_folder(top, ZY__BIOS[i].name, false, dir, sizeof dir, &file) == ZY_CARD_DONE &&
	    entry(dir, file, real) == 1 && in(path, sizeof path, dir, real) && lstat(path, &st) == 0)
		*on_card = S_ISREG(st.st_mode);
	return true;
}

/* ---- A request ---- */

bool zy__card_record(unsigned char record[ZY__CARD_RECORD], int what, int card, bool replace, unsigned id,
                     const char *a, const char *b)
{
	const size_t na = a ? strlen(a) : 0, nb = b ? strlen(b) : 0;

	memset(record, 0, ZY__CARD_RECORD);
	if (na < 1 || na > ZY__CARD_NAME_MAX || nb >= ZY__CARD_B_ROOM || !id) return false;
	record[0] = ZY__CARD_MARK;
	record[1] = (unsigned char)what;
	record[2] = (unsigned char)card;
	record[3] = replace ? ZY__CARD_REPLACE : 0;
	record[4] = (unsigned char)(id & 0xff);
	record[5] = (unsigned char)(id >> 8 & 0xff);
	record[6] = (unsigned char)(id >> 16 & 0xff);
	record[7] = (unsigned char)(id >> 24 & 0xff);
	memcpy(record + ZY__CARD_A, a, na);
	if (nb) memcpy(record + ZY__CARD_B, b, nb);
	return true;
}

void zy__card_open(zy_app *app)
{
	memset(&app->card, 0, sizeof app->card);
	app->card.ask = app->card.said = -1;
	app->card.job.src = app->card.job.dst = -1;
}

/* How long a move's record waits for room in a pipe that is full. The
 * system reads as fast as an app says, and the pipe holds 32 moves, so the
 * wait is met only where the system is held by something else for a
 * moment; a move not said costs the app all of this run's moves, so the
 * wait is long before it is given up. */
#define MOVED_WAIT_MS 2000

static bool pipes(struct zy_card *c);

/* The time that only goes on, in milliseconds */
static long mono_ms(void)
{
	struct timespec t = { 0, 0 };

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* A record into the pipe, with that short wait where the pipe is full. A
 * record is under PIPE_BUF: it is written whole or not at all. */
static bool put_wait(struct zy_card *c, const unsigned char *record, size_t n)
{
	struct pollfd room = { c->ask, POLLOUT, 0 };
	const long t0 = mono_ms();
	int r, left;

	if (zy__pipe_put(c->ask, record, n)) return true;
	/* Another fault than a full pipe (its reader has gone) is its own */
	if (errno != EAGAIN) return false;
	/* A signal that ends the wait early is no "no room": the time that
	 * is left is waited */
	do {
		left = MOVED_WAIT_MS - (int)(mono_ms() - t0);
		r = left > 0 ? poll(&room, 1, left) : 0;
	} while (r < 0 && errno == EINTR);
	if (r <= 0) {
		errno = EAGAIN;
		return false;
	}
	return zy__pipe_put(c->ask, record, n);
}

/* A move could not be said. The system must know that much, since a list
 * of moves that lacks one says a false thing of the others: it is told as
 * soon as the pipe takes a record (a first record whose two texts are
 * "!"), and says nothing of this run's moves then. */
static void moves_owed(struct zy_card *c)
{
	unsigned char record[ZY__CARD_RECORD];
	unsigned id;

	if (!c->moves_owed || c->ask < 0) return;
	id = ++c->next ? c->next : ++c->next;
	if (zy__card_record(record, ZY__CARD_MOVED_FROM, 0, false, id, "!", "!") && zy__pipe_put(c->ask, record, sizeof record))
		c->moves_owed = false;
}

void zy__card_close(zy_app *app)
{
	/* A copy the stand-in had not ended leaves no part of a file */
	if (app->card.job.on) job_end(&app->card, true);
	/* A move that could not be said: the last time to tell the system so */
	if (app->card.moves_owed && app->card.ask >= 0) {
		struct pollfd room = { app->card.ask, POLLOUT, 0 };

		if (poll(&room, 1, MOVED_WAIT_MS) > 0) moves_owed(&app->card);
	}
	if (app->card.ask >= 0) close(app->card.ask);
	if (app->card.said >= 0) close(app->card.said);
	app->card.ask = app->card.said = -1;
}

static unsigned no(zy_app *app, zy_card_result why)
{
	app->card.refused = why;
	return 0;
}

/* Whether the app may ask for a change on `card` now: 0 or 1 for which
 * card it is, -1 with the reason kept and said */
static int may(zy_app *app, zy_dir_id card, const char *doing)
{
	if (!app) return -1;
	app->card.refused = ZY_CARD_DONE;
	if (!app->dirs.whole) {
		zy__refuse("%s: the app has no card permission (`asks card`, and the player's yes)", doing);
		no(app, ZY_CARD_NOT_ALLOWED);
		return -1;
	}
	if ((card != ZY_DIR_CARD && card != ZY_DIR_CARD2) || !zy_dir(app, card)) {
		zy__refuse("%s: no such card now", doing);
		no(app, ZY_CARD_GONE);
		return -1;
	}
	if (app->card.pending) {
		zy__refuse("%s: the change asked before is still at work (its ZY_EV_CARD_DONE has not come)", doing);
		no(app, ZY_CARD_BUSY);
		return -1;
	}
	return card == ZY_DIR_CARD2 ? 1 : 0;
}

/* A name the library refuses at once */
static unsigned bad_name(zy_app *app, zy_card_result why, const char *doing, const char *name)
{
	zy__refuse("%s: \"%.80s\": %s", doing, name ? name : "", zy_card_result_text(why));
	return no(app, why);
}

/* The system's two pipes, opened at the first request: whether they are there */
static bool pipes(struct zy_card *c)
{
	if (!c->opened) {
		const char *ask = getenv("ZY_CARD_ASK"), *said = getenv("ZY_CARD_SAID");

		c->opened = true;
		if (ask && *ask && said && *said) {
			c->ask = open(ask, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
			c->said = open(said, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		}
	}
	return c->ask >= 0 && c->said >= 0;
}

bool zy__card_send(zy_app *app, const char *const *paths, int n)
{
	struct zy_card *c = &app->card;
	unsigned char record[ZY__CARD_RECORD];
	char count[8];
	unsigned id;
	int i;

	/* One request at a time on these pipes, a card's change or a send */
	if (c->pending) {
		zy__refuse("zy_send: a change of the card asked before is still at work (its ZY_EV_CARD_DONE has not come)");
		return false;
	}
	if (!pipes(c)) {
		zy__fail("zy_send: the system gave this app no way to ask (no ZY_CARD_ASK and ZY_CARD_SAID)");
		return false;
	}
	id = ++c->next ? c->next : ++c->next;
	/* Each record is one write, whole or not at all. Where one is not
	 * taken the list is cut: the system holds a list to its request's
	 * count and its number, so a part of one is never sent, and the next
	 * list, which has another number, starts clean. */
	for (i = 0; i < n; i++)
		if (!zy__card_record(record, ZY__CARD_SEND_PATH, 0, false, id, "+", paths[i]) ||
		    !zy__pipe_put(c->ask, record, sizeof record)) {
			zy__fail("zy_send: the system did not take the list (%s)", strerror(errno));
			return false;
		}
	snprintf(count, sizeof count, "%d", n);
	if (!zy__card_record(record, ZY__CARD_SEND, 0, false, id, count, NULL) || !zy__pipe_put(c->ask, record, sizeof record)) {
		zy__fail("zy_send: the system did not take the request (%s)", strerror(errno));
		return false;
	}
	c->pending = id;
	c->sending = true;
	c->putting = false;
	return true;
}

void zy__card_move_missing(zy_app *app)
{
	if (app->dirs.standin || !pipes(&app->card)) return;
	app->card.moves_owed = true;
	moves_owed(&app->card);
}

bool zy__card_moved(zy_app *app, const char *from, const char *to, bool dir)
{
	struct zy_card *c = &app->card;
	unsigned char first[ZY__CARD_RECORD], second[ZY__CARD_RECORD];
	unsigned id;

	if (app->dirs.standin) return true;
	if (!pipes(c)) {
		zy__fail("zy_moved: the system gave this app no way to say it (no ZY_CARD_ASK and ZY_CARD_SAID)");
		return false;
	}
	moves_owed(c);
	/* A move of this run could not be said before: its list is void, and
	 * the system follows none of its moves, whatever is said now. So this
	 * one waits for nothing: an app that moves hundreds of files in a row
	 * must not stand still for each. */
	if (c->moves_void) {
		zy__fail("zy_moved: the system did not take a move before this one; it follows none of this run's moves");
		return false;
	}
	/* A number of its own for the two, from the requests' row: it joins
	 * them at the system, and nothing is answered to it. Not the pending
	 * one: a move is said while a change of the card is still at work. */
	id = ++c->next ? c->next : ++c->next;
	/* What the system's reader takes in a record of this kind: 511 bytes
	 * under a card, behind the card's own name */
	if (strlen(from) > ZY__CARD_PATH_MAX || strlen(to) > ZY__CARD_PATH_MAX ||
	    !zy__card_record(first, ZY__CARD_MOVED_FROM, 0, false, id, "+", from) ||
	    !zy__card_record(second, ZY__CARD_MOVED, 0, false, id, dir ? "d" : "f", to)) {
		/* A move that was made and cannot be said at all */
		c->moves_owed = true;
		moves_owed(c);
		zy__refuse("zy_moved: a path is longer than the system takes (511 bytes under a card)");
		return false;
	}
	/* Each record is one write, whole or not at all. The system reads them
	 * as fast as an app says them; where it is behind for longer than a
	 * short wait, this move is not said, and the system is told that one
	 * is missing (moves_owed). A first record with no second is no pair
	 * at the system. */
	if (!put_wait(c, first, sizeof first) || !put_wait(c, second, sizeof second)) {
		c->moves_owed = c->moves_void = true;
		zy__fail("zy_moved: the system did not take the move (%s); it follows none of this run's moves", strerror(errno));
		return false;
	}
	return true;
}

/* The request sent, or on a computer done: its number */
static unsigned start(zy_app *app, const char *doing, int what, int which, bool replace, const char *a,
                      const char *b, zy_card_result here)
{
	struct zy_card *c = &app->card;
	unsigned char record[ZY__CARD_RECORD];
	unsigned id = ++c->next ? c->next : ++c->next;

	c->putting = what == ZY__CARD_BIOS_PUT;
	c->far_said = false;
	if (app->dirs.standin) {
		c->here = true;
		c->here_result = here;
		c->here_round = app->rounds;
		c->far_ms = zy__ms(app);
		/* What the box has read only is read only again, but for a copy
		 * that goes on: its folder until it has ended */
		if (!c->job.on) zy__standin_modes(app);
		return c->pending = id;
	}
	c->done = c->total = 0;
	if (!pipes(c)) {
		zy__fail("%s: the system gave this app no way to ask (no ZY_CARD_ASK and ZY_CARD_SAID)", doing);
		return no(app, ZY_CARD_FAILED);
	}
	if (!zy__card_record(record, what, which, replace, id, a, b)) {
		zy__refuse("%s: a name or a path too long to ask with", doing);
		return no(app, ZY_CARD_BAD_NAME);
	}
	if (!zy__pipe_put(c->ask, record, sizeof record)) {
		zy__fail("%s: the system did not take the request (%s)", doing, strerror(errno));
		return no(app, ZY_CARD_FAILED);
	}
	return c->pending = id;
}

unsigned zy_card_top_make(zy_app *app, zy_dir_id card, const char *name)
{
	const int which = may(app, card, "zy_card_top_make");
	zy_card_result why;

	if (which < 0) return 0;
	if ((why = zy__card_name_new(name)) != ZY_CARD_DONE) return bad_name(app, why, "zy_card_top_make", name);
	if (app->dirs.standin) zy__standin_free(app);
	return start(app, "zy_card_top_make", ZY__CARD_MAKE, which, false, name, NULL,
	             app->dirs.standin ? here_make(zy_dir(app, card), name) : ZY_CARD_DONE);
}

unsigned zy_card_top_rename(zy_app *app, zy_dir_id card, const char *from, const char *to)
{
	const int which = may(app, card, "zy_card_top_rename");
	zy_card_result why;

	if (which < 0) return 0;
	if ((why = zy__card_name_there(from)) != ZY_CARD_DONE) return bad_name(app, why, "zy_card_top_rename", from);
	if ((why = zy__card_name_new(to)) != ZY_CARD_DONE) return bad_name(app, why, "zy_card_top_rename", to);
	if (app->dirs.standin) zy__standin_free(app);
	return start(app, "zy_card_top_rename", ZY__CARD_RENAME, which, false, from, to,
	             app->dirs.standin ? here_rename(zy_dir(app, card), from, to) : ZY_CARD_DONE);
}

unsigned zy_card_top_remove(zy_app *app, zy_dir_id card, const char *name)
{
	const int which = may(app, card, "zy_card_top_remove");
	zy_card_result why;

	if (which < 0) return 0;
	if ((why = zy__card_name_there(name)) != ZY_CARD_DONE) return bad_name(app, why, "zy_card_top_remove", name);
	if (app->dirs.standin) zy__standin_free(app);
	return start(app, "zy_card_top_remove", ZY__CARD_REMOVE, which, false, name, NULL,
	             app->dirs.standin ? here_remove(zy_dir(app, card), name) : ZY_CARD_DONE);
}

/* `from` as a path under one of the app's cards: which card into *which,
 * and where the path under its top starts; NULL for a file that is on
 * neither, or whose path steps up or stands still on the way */
static const char *under_card(zy_app *app, const char *from, int *which)
{
	static const zy_dir_id cards[] = { ZY_DIR_CARD, ZY_DIR_CARD2 };
	size_t i;

	for (i = 0; from && i < COUNT(cards); i++) {
		const char *top = zy_dir(app, cards[i]), *rel, *part;
		const size_t n = top ? strlen(top) : 0;

		if (!n || strncmp(from, top, n) != 0 || from[n] != '/') continue;
		rel = from + n + 1;
		if (!*rel) return NULL;
		for (part = rel; part; part = part[strcspn(part, "/")] ? part + strcspn(part, "/") + 1 : NULL) {
			const size_t len = strcspn(part, "/");

			if (len == 0 || len > ZY__CARD_NAME_MAX || (len == 1 && part[0] == '.') ||
			    (len == 2 && part[0] == '.' && part[1] == '.'))
				return NULL;
		}
		*which = (int)i;
		return rel;
	}
	return NULL;
}

unsigned zy_card_bios_put(zy_app *app, const char *from, const char *name, bool replace)
{
	int which = may(app, ZY_DIR_CARD, "zy_card_bios_put"), known;
	const char *rel;

	if (which < 0) return 0;
	if ((known = bios(name)) < 0) return bad_name(app, ZY_CARD_NOT_BIOS, "zy_card_bios_put", name);
	if (!(rel = under_card(app, from, &which)) || strlen(rel) >= ZY__CARD_B_ROOM) {
		zy__refuse("zy_card_bios_put: the file to copy is a path under one of the app's cards, %d bytes at the most",
		         ZY__CARD_B_ROOM - 1);
		return no(app, ZY_CARD_NO_SOURCE);
	}
	if (app->dirs.standin) zy__standin_free(app);
	return start(app, "zy_card_bios_put", ZY__CARD_BIOS_PUT, which, replace, ZY__BIOS[known].name, rel,
	             app->dirs.standin ? here_put_begin(&app->card, zy_dir(app, ZY_DIR_CARD), from, known, replace) : ZY_CARD_DONE);
}

unsigned zy_card_bios_remove(zy_app *app, const char *name)
{
	const int which = may(app, ZY_DIR_CARD, "zy_card_bios_remove");
	int known;

	if (which < 0) return 0;
	if ((known = bios(name)) < 0) return bad_name(app, ZY_CARD_NOT_BIOS, "zy_card_bios_remove", name);
	if (app->dirs.standin) zy__standin_free(app);
	return start(app, "zy_card_bios_remove", ZY__CARD_BIOS_REMOVE, 0, false, ZY__BIOS[known].name, NULL,
	             app->dirs.standin ? here_bios_remove(zy_dir(app, ZY_DIR_CARD), known) : ZY_CARD_DONE);
}

zy_card_result zy_card_refused(zy_app *app)
{
	return app ? app->card.refused : ZY_CARD_NOT_ALLOWED;
}

/* ---- A name looked at, with nothing changed ---- */

/* The card's top for a look, or why there is none to look at */
static zy_card_result top_for(zy_app *app, zy_dir_id card, const char **top)
{
	if (!app || !app->dirs.whole) return ZY_CARD_NOT_ALLOWED;
	if ((card != ZY_DIR_CARD && card != ZY_DIR_CARD2) || !(*top = zy_dir(app, card))) return ZY_CARD_GONE;
	return ZY_CARD_DONE;
}

zy_card_result zy_card_top_check(zy_app *app, zy_dir_id card, const char *name)
{
	char real[ZY__CARD_A_ROOM];
	const char *top = NULL;
	zy_card_result why = top_for(app, card, &top);
	int r;

	if (why != ZY_CARD_DONE || (why = zy__card_name_new(name)) != ZY_CARD_DONE) return why;
	r = entry(top, name, real);
	return r < 0 ? ZY_CARD_FAILED : r ? ZY_CARD_EXISTS : ZY_CARD_DONE;
}

zy_card_result zy_card_top_check_rename(zy_app *app, zy_dir_id card, const char *from, const char *to)
{
	char real[ZY__CARD_A_ROOM];
	const char *top = NULL;
	zy_card_result why = top_for(app, card, &top);

	if (why != ZY_CARD_DONE || (why = zy__card_name_there(from)) != ZY_CARD_DONE ||
	    (why = zy__card_name_new(to)) != ZY_CARD_DONE)
		return why;
	return rename_look(top, from, to, real);
}

bool zy_card_progress(zy_app *app, unsigned id, unsigned long long *done, unsigned long long *total)
{
	const bool at_work = app && id && app->card.pending == id && app->card.putting;

	if (done) *done = at_work ? app->card.done : 0;
	if (total) *total = at_work ? app->card.total : 0;
	return at_work;
}

unsigned zy__card_pending(zy_app *app)
{
	return app->card.putting ? app->card.pending : 0;
}

const char *zy_card_bios_dir(zy_app *app)
{
	char real[ZY__CARD_A_ROOM];
	const char *top = NULL;
	int r;

	if (top_for(app, ZY_DIR_CARD, &top) != ZY_CARD_DONE) return NULL;
	/* As the card spells it where it is there (BIOS, bios), and as the
	 * system makes it where it is not yet */
	r = entry(top, BIOS_DIR, real);
	if (!in(app->card.bios_dir, sizeof app->card.bios_dir, top, r == 1 ? real : BIOS_DIR)) return NULL;
	return app->card.bios_dir;
}

/* ---- The design a folder wears ---- */

static const char *shelf_art(const char *name, size_t n)
{
	size_t i;

	for (i = 0; i < COUNT(ZY__ART_SHELF); i++)
		if (strlen(ZY__ART_SHELF[i].folder) == n && starts(name, ZY__ART_SHELF[i].folder)) return ZY__ART_SHELF[i].art;
	return NULL;
}

static bool games_root(const char *name, size_t n)
{
	size_t i;

	for (i = 0; i < COUNT(ZY__CARD_GAMES); i++)
		if (strlen(ZY__CARD_GAMES[i]) == n && starts(name, ZY__CARD_GAMES[i])) return true;
	return false;
}

const char *zy_card_art(zy_app *app, zy_dir_id card, const char *path)
{
	const char *top = NULL, *a, *b = NULL, *art;
	char real[ZY__CARD_A_ROOM];
	size_t n, an, bn = 0, i;

	if (!path || top_for(app, card, &top) != ZY_CARD_DONE) return NULL;
	n = strlen(top);
	if (strncmp(path, top, n) != 0 || path[n] != '/') return NULL;
	/* One folder at the card's top, or one folder in that */
	a = path + n + 1;
	an = strcspn(a, "/");
	if (a[an] == '/' && a[an + 1]) {
		b = a + an + 1;
		bn = strcspn(b, "/");
		if (b[bn] == '/' && b[bn + 1]) return NULL;
	}
	if (!an || (b && !bn) || (an == 1 && a[0] == '.') || (an == 2 && a[0] == '.' && a[1] == '.') ||
	    (bn == 1 && b[0] == '.') || (bn == 2 && b[0] == '.' && b[1] == '.'))
		return NULL;
	if (b) {
		/* A system's folder: in a games root on either card, and on the
		 * system card in each of its folders that holds one a system
		 * (Save States) */
		if (games_root(a, an)) return shelf_art(b, bn);
		for (i = 0; card == ZY_DIR_CARD && i < COUNT(ZY__ART_TOP); i++)
			if (ZY__ART_TOP[i].systems && strlen(ZY__ART_TOP[i].folder) == an && starts(a, ZY__ART_TOP[i].folder))
				return shelf_art(b, bn);
		return NULL;
	}
	for (i = 0; i < COUNT(ZY__ART_TOP); i++) {
		/* The card's own folders are the system card's; the games root is
		 * a games root on either */
		if (strlen(ZY__ART_TOP[i].folder) != an || !starts(a, ZY__ART_TOP[i].folder)) continue;
		if (card == ZY_DIR_CARD || games_root(a, an)) return ZY__ART_TOP[i].art;
	}
	/* The second card's top is its games root where it has no folder of
	 * that name, as the shelves read it */
	if (card != ZY_DIR_CARD2 || !(art = shelf_art(a, an))) return NULL;
	for (i = 0; i < COUNT(ZY__CARD_GAMES); i++)
		if (entry(top, ZY__CARD_GAMES[i], real) != 0) return NULL;
	return art;
}

/* ---- The answers ---- */

/* An answer for zy_poll to give. With more waiting than fit, the oldest
 * goes: an app that reads its events loses none. */
static void answer(struct zy_card *c, unsigned id, zy_card_result result)
{
	if (c->count == ZY__CARD_ANSWERS) {
		c->head = (c->head + 1) % ZY__CARD_ANSWERS;
		c->count--;
	}
	c->answer[(c->head + c->count) % ZY__CARD_ANSWERS].id = id;
	c->answer[(c->head + c->count) % ZY__CARD_ANSWERS].result = result;
	c->count++;
}

zy_event_type zy__card_tick(zy_app *app)
{
	struct zy_card *c = &app->card;

	moves_owed(c);
	if (!c->pending) return ZY_EV_NONE;
	if (c->here) {
		/* Done already, or a copy that goes on a piece a round whoever
		 * has the screen; said once the round it was asked in is over */
		if (app->rounds == c->here_round) return ZY_EV_NONE;
		if (c->job.on && here_put_step(c, &c->here_result)) {
			const unsigned now = zy__ms(app);

			if (app->modals || now - c->far_ms < ZY__CARD_FAR_MS) return ZY_EV_NONE;
			c->far_ms = now;
			return ZY_EV_CARD_PROGRESS;
		}
		/* A question or the keyboard is open: the answer is the app's, after it */
		if (app->modals) return ZY_EV_NONE;
		zy__standin_modes(app);
		answer(c, c->pending, c->here_result);
		c->here = false;
		c->pending = 0;
		c->putting = false;
		return ZY_EV_CARD_DONE;
	}
	if (app->modals) return ZY_EV_NONE;
	while (c->said >= 0) {
		/* What a record's first byte says it is says how long it is */
		const size_t need = !c->npart ? 1 : c->part[0] == ZY__CARD_FAR_MARK ? ZY__CARD_FAR :
		                    c->part[0] == ZY__CARD_SAID_MARK ? ZY__CARD_SAID : 1;
		ssize_t n;
		unsigned id;

		if ((size_t)c->npart < need) {
			n = read(c->said, c->part + c->npart, need - (size_t)c->npart);
			if (n < 0 && errno == EINTR) continue;
			if (n <= 0) break;
			c->npart += (int)n;
			continue;
		}
		c->npart = 0;
		id = (unsigned)c->part[4] | (unsigned)c->part[5] << 8 | (unsigned)c->part[6] << 16 | (unsigned)c->part[7] << 24;
		if (c->part[0] == ZY__CARD_FAR_MARK) {
			/* Only of the copy that was asked for */
			if (id != c->pending || !c->putting) continue;
			c->done = (unsigned)c->part[8] | (unsigned)c->part[9] << 8 | (unsigned)c->part[10] << 16 | (unsigned long long)c->part[11] << 24;
			c->total = (unsigned)c->part[12] | (unsigned)c->part[13] << 8 | (unsigned)c->part[14] << 16 | (unsigned long long)c->part[15] << 24;
			return ZY_EV_CARD_PROGRESS;
		}
		/* Only the answer to what was asked is one */
		if (c->part[0] != ZY__CARD_SAID_MARK || id != c->pending) continue;
		if (c->sending) {
			/* A send's end: all, some, none; anything else the system
			 * says of it (busy, a result of a card's change) is no send */
			app->send.end = c->part[1] == ZY_CARD_DONE ? ZY_SEND_SENT : c->part[1] == ZY__SEND_PART ? ZY_SEND_PART :
			                c->part[1] == ZY__SEND_NONE ? ZY_SEND_NONE : ZY_SEND_REFUSED;
			app->send.told = true;
			c->pending = 0;
			c->sending = false;
			return ZY_EV_SEND_DONE;
		}
		if (c->part[1] > ZY_CARD_FAILED) continue;
		answer(c, id, (zy_card_result)c->part[1]);
		c->pending = 0;
		c->putting = false;
		return ZY_EV_CARD_DONE;
	}
	return ZY_EV_NONE;
}

void zy__card_take(zy_app *app, unsigned *id, zy_card_result *result)
{
	struct zy_card *c = &app->card;

	*id = 0;
	*result = ZY_CARD_FAILED;
	if (!c->count) return;
	*id = c->answer[c->head].id;
	*result = c->answer[c->head].result;
	c->head = (c->head + 1) % ZY__CARD_ANSWERS;
	c->count--;
}
