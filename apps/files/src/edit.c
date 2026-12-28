/* SPDX-License-Identifier: MIT */
/* edit.c: see edit.h. */
#include "edit.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

/* What goes to the card in one write, and between two of a check's ticks */
#define PIECE (32 * 1024)
/* The old files the ledger remembers: the newest of them */
#define LEDGER_MOST 256

enum { STEP_SET, STEP_INSERT, STEP_REMOVE };

struct edit_step {
	int   op, i;
	char *text;                /* the text before (set), or the line taken out (remove) */
	unsigned char eol;         /* a line taken out: its end */
	unsigned char other_eol;   /* the end the line beside it had, where the step changed it */
	bool  other;               /* ...and whether it did */
	bool  changed, added;      /* the line's marks before the step */
	bool  counted;             /* a line taken out that the card has: one of doc->removed */
	bool  joined;              /* one step with the step before it */
	unsigned rev;              /* the text's state before the step */
};

static unsigned crc_of(const char *bytes, size_t n);

/* ---- The text ---- */

static bool utf8(const unsigned char *s, size_t n)
{
	size_t i = 0, k;

	while (i < n) {
		const unsigned char c = s[i];
		size_t more;

		if (!c) return false;
		if (c < 0x80) { i++; continue; }
		if (c >= 0xC2 && c <= 0xDF) more = 1;
		else if (c >= 0xE0 && c <= 0xEF) more = 2;
		else if (c >= 0xF0 && c <= 0xF4) more = 3;
		else return false;
		if (i + more >= n) return false;
		for (k = 1; k <= more; k++)
			if ((s[i + k] & 0xC0) != 0x80) return false;
		i += more + 1;
	}
	return true;
}

static bool grow(edit_doc *doc)
{
	edit_line *l;

	if (doc->n < doc->room) return true;
	l = realloc(doc->line, sizeof *l * (size_t)(doc->room ? doc->room * 2 : 64));
	if (!l) return false;
	doc->line = l;
	doc->room = doc->room ? doc->room * 2 : 64;
	return true;
}

static char *copy_of(const char *s, size_t n)
{
	char *out = malloc(n + 1);

	if (!out) return NULL;
	memcpy(out, s, n);
	out[n] = '\0';
	return out;
}

static edit_err read_whole(const char *path, size_t most, char **out, size_t *n, mode_t *mode)
{
	struct stat st;
	char *buf;
	ssize_t got;
	size_t have = 0;
	int fd = open(path, O_RDONLY | O_CLOEXEC);

	*out = NULL;
	*n = 0;
	if (fd < 0) return errno == ENOENT || errno == ENOTDIR ? EDIT_E_GONE : EDIT_E_IO;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode)) { close(fd); return EDIT_E_IO; }
	if (mode) *mode = st.st_mode & 0777;
	if ((size_t)st.st_size > most) { close(fd); return EDIT_E_LARGE; }
	if (!(buf = malloc(most + 1))) { close(fd); return EDIT_E_MEMORY; }
	/* Every byte, or no text at all: a read that fails is never the
	 * file's end, or a save would put a part of the file in its place */
	while (have <= most) {
		got = read(fd, buf + have, most + 1 - have);
		if (got < 0 && errno == EINTR) continue;
		if (got < 0) {
			close(fd);
			free(buf);
			return EDIT_E_IO;
		}
		if (!got) break;
		have += (size_t)got;
	}
	/* And as many as the file has now: one that changed while it was read
	 * is read again by whoever asked, not taken half */
	if (have <= most && (fstat(fd, &st) || (size_t)st.st_size != have)) {
		close(fd);
		free(buf);
		return EDIT_E_IO;
	}
	close(fd);
	if (have > most) { free(buf); return EDIT_E_LARGE; }
	*out = buf;
	*n = have;
	return EDIT_OK;
}

/* The `n` bytes at `buf` as lines, as a file that has them would be */
static edit_err lines_of(const char *buf, size_t n, edit_doc **out)
{
	edit_doc *doc;
	size_t at = 0;

	*out = NULL;
	if (!(doc = calloc(1, sizeof *doc))) return EDIT_E_MEMORY;
	/* The file as the card has it now: what a save later looks for */
	doc->card_n = n;
	doc->card_sum = crc_of(buf, n);
	if (n >= 3 && !memcmp(buf, "\xEF\xBB\xBF", 3)) {
		doc->bom = true;
		at = 3;
	}
	for (;;) {
		unsigned char eol = EDIT_EOL_NONE;
		size_t end = at;

		while (end < n && buf[end] != '\n' && buf[end] != '\r') end++;
		if (end < n) eol = buf[end] == '\n' ? EDIT_EOL_LF : end + 1 < n && buf[end + 1] == '\n' ? EDIT_EOL_CRLF : EDIT_EOL_CR;
		/* What is after the last line's end is no line; a file with
		 * nothing in it is one empty line */
		if (eol == EDIT_EOL_NONE && at == n && doc->n > 0) break;
		if (!grow(doc) || !(doc->line[doc->n].text = copy_of(buf + at, end - at))) {
			edit_free(doc);
			return EDIT_E_MEMORY;
		}
		doc->line[doc->n].eol = eol;
		doc->line[doc->n].changed = doc->line[doc->n].added = false;
		doc->n++;
		if (eol == EDIT_EOL_NONE) break;
		at = end + (eol == EDIT_EOL_CRLF ? 2 : 1);
	}
	doc->eol = doc->line[0].eol != EDIT_EOL_NONE ? doc->line[0].eol : EDIT_EOL_LF;
	*out = doc;
	return EDIT_OK;
}

edit_err edit_load(const char *path, edit_doc **out)
{
	edit_err err;
	char *buf;
	size_t n;

	*out = NULL;
	if ((err = read_whole(path, EDIT_MOST, &buf, &n, NULL)) != EDIT_OK) return err;
	err = utf8((const unsigned char *)buf, n) ? lines_of(buf, n, out) : EDIT_E_NOT_TEXT;
	free(buf);
	return err;
}

static void steps_free(edit_doc *doc)
{
	for (int i = 0; i < doc->nundo; i++) free(doc->undo[i].text);
	free(doc->undo);
	doc->undo = NULL;
	doc->nundo = 0;
}

void edit_free(edit_doc *doc)
{
	if (!doc) return;
	for (int i = 0; i < doc->n; i++) free(doc->line[i].text);
	free(doc->line);
	steps_free(doc);
	free(doc);
}

/* A step for Undo; the oldest goes where there are too many */
static edit_step *step(edit_doc *doc, int op, int i)
{
	edit_step *s;

	if (doc->nundo == EDIT_UNDO_MOST) {
		free(doc->undo[0].text);
		memmove(doc->undo, doc->undo + 1, sizeof *doc->undo * (size_t)(doc->nundo - 1));
		doc->nundo--;
		/* What was one step with it stands alone now */
		doc->undo[0].joined = false;
	}
	s = realloc(doc->undo, sizeof *s * (size_t)(doc->nundo + 1));
	if (!s) return NULL;
	doc->undo = s;
	s = &doc->undo[doc->nundo++];
	memset(s, 0, sizeof *s);
	s->op = op;
	s->i = i;
	s->rev = doc->rev;
	doc->rev = ++doc->next_rev;
	return s;
}

bool edit_set(edit_doc *doc, int i, const char *text)
{
	edit_line *l;
	edit_step *s;
	char *now;

	if (i < 0 || i >= doc->n || !strcmp(doc->line[i].text, text) || !(now = copy_of(text, strlen(text)))) return false;
	if (!(s = step(doc, STEP_SET, i))) { free(now); return false; }
	l = &doc->line[i];
	s->text = l->text;
	s->changed = l->changed;
	s->added = l->added;
	l->text = now;
	l->changed = true;
	return true;
}

bool edit_insert(edit_doc *doc, int i, const char *text)
{
	edit_step *s;
	edit_line *l;
	char *now;

	if (i < 0 || i > doc->n || !(now = copy_of(text, strlen(text)))) return false;
	if (!grow(doc) || !(s = step(doc, STEP_INSERT, i))) { free(now); return false; }
	memmove(doc->line + i + 1, doc->line + i, sizeof *doc->line * (size_t)(doc->n - i));
	doc->n++;
	l = &doc->line[i];
	l->text = now;
	l->eol = doc->eol;
	l->changed = l->added = true;
	/* After a last line that had no end: that line gets one, and the new
	 * last line has none, as the file's had */
	if (i == doc->n - 1 && i > 0 && doc->line[i - 1].eol == EDIT_EOL_NONE) {
		s->other = true;
		s->other_eol = EDIT_EOL_NONE;
		doc->line[i - 1].eol = doc->eol;
		l->eol = EDIT_EOL_NONE;
	}
	return true;
}

bool edit_remove(edit_doc *doc, int i)
{
	edit_step *s;
	edit_line gone;

	if (i < 0 || i >= doc->n) return false;
	if (doc->n == 1) return edit_set(doc, 0, "");
	if (!(s = step(doc, STEP_REMOVE, i))) return false;
	gone = doc->line[i];
	s->text = gone.text;
	s->eol = gone.eol;
	s->changed = gone.changed;
	s->added = gone.added;
	s->counted = !gone.added;
	if (s->counted) doc->removed++;
	memmove(doc->line + i, doc->line + i + 1, sizeof *doc->line * (size_t)(doc->n - i - 1));
	doc->n--;
	/* The last line taken out of a file with no end after it: the last
	 * line of now has none */
	if (i == doc->n && gone.eol == EDIT_EOL_NONE) {
		s->other = true;
		s->other_eol = doc->line[i - 1].eol;
		doc->line[i - 1].eol = EDIT_EOL_NONE;
	}
	return true;
}

static void back(edit_doc *doc, edit_step *s)
{
	edit_line *l;

	switch (s->op) {
	case STEP_SET:
		l = &doc->line[s->i];
		free(l->text);
		l->text = s->text;
		l->changed = s->changed;
		l->added = s->added;
		break;
	case STEP_INSERT:
		free(doc->line[s->i].text);
		memmove(doc->line + s->i, doc->line + s->i + 1, sizeof *doc->line * (size_t)(doc->n - s->i - 1));
		doc->n--;
		if (s->other) doc->line[s->i - 1].eol = s->other_eol;
		break;
	default:
		/* Room is there: the line was in it */
		if (s->other) doc->line[s->i - 1].eol = s->other_eol;
		memmove(doc->line + s->i + 1, doc->line + s->i, sizeof *doc->line * (size_t)(doc->n - s->i));
		doc->n++;
		l = &doc->line[s->i];
		l->text = s->text;
		l->eol = s->eol;
		l->changed = s->changed;
		l->added = s->added;
		if (s->counted) doc->removed--;
		break;
	}
	s->text = NULL;
	doc->rev = s->rev;
}

bool edit_undo(edit_doc *doc, int *at)
{
	bool more;

	if (!doc->nundo) return false;
	do {
		edit_step *s = &doc->undo[--doc->nundo];

		more = s->joined && doc->nundo > 0;
		back(doc, s);
		if (at) *at = s->i < doc->n ? s->i : doc->n - 1;
	} while (more);
	return true;
}

void edit_join(edit_doc *doc)
{
	if (doc->nundo >= 2) doc->undo[doc->nundo - 1].joined = true;
}

bool edit_dirty(const edit_doc *doc)
{
	return doc->rev != doc->saved || doc->unsure;
}

int edit_changes(const edit_doc *doc)
{
	int n = doc->removed;

	for (int i = 0; i < doc->n; i++)
		if (doc->line[i].changed) n++;
	return n ? n : edit_dirty(doc) ? 1 : 0;
}

/* ---- The quick values ---- */

static bool name_char(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
}

/* The value of two states in `line`: where it is, what it turns to, and the
 * line turned into `out` where that is not NULL */
static bool quick(const char *line, char *out, size_t room, bool *on, size_t *at, size_t *bytes)
{
	static const char *const PAIR[][2] = { { "true", "false" }, { "on", "off" }, { "yes", "no" }, { "enabled", "disabled" } };
	const char *p = line, *value, *end, *to = NULL;
	char low[16], quote = 0;
	size_t n, i, k;
	bool upper = true, lower = true, first;

	while (*p == ' ' || *p == '\t') p++;
	if (!name_char(*p)) return false;
	while (name_char(*p)) p++;
	while (*p == ' ' || *p == '\t') p++;
	if (*p != '=' && *p != ':') return false;
	p++;
	while (*p == ' ' || *p == '\t') p++;
	if (*p == '"' || *p == '\'') quote = *p++;
	value = p;
	while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')) p++;
	end = p;
	n = (size_t)(end - value);
	if (!n || n >= sizeof low) return false;
	/* The quote it opened with, and nothing after it but spaces and a comment */
	if (quote && *p++ != quote) return false;
	if (!quote && (*p == '"' || *p == '\'')) return false;
	while (*p == ' ' || *p == '\t') p++;
	if (*p && *p != '#' && *p != ';' && !(p[0] == '/' && p[1] == '/')) return false;
	for (i = 0; i < n; i++) {
		const char c = value[i];

		low[i] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
		if (c >= 'a' && c <= 'z') upper = false;
		if (i && c >= 'A' && c <= 'Z') lower = false;
	}
	low[n] = '\0';
	first = value[0] >= 'A' && value[0] <= 'Z';
	/* Small letters, capitals, or a capital first: any other way of
	 * writing it is somebody's own, and is typed */
	if (!upper && !lower) return false;
	for (i = 0; i < sizeof PAIR / sizeof *PAIR && !to; i++)
		for (k = 0; k < 2; k++)
			if (!strcmp(low, PAIR[i][k])) {
				to = PAIR[i][1 - k];
				if (on) *on = k == 0;
			}
	if (!to) return false;
	if (at) *at = (size_t)(value - line);
	if (bytes) *bytes = n;
	if (!out) return true;
	if (strlen(line) - n + strlen(to) >= room) return false;
	memcpy(out, line, (size_t)(value - line));
	k = (size_t)(value - line);
	for (i = 0; to[i]; i++) out[k++] = (char)(upper || (first && !i) ? to[i] - 32 : to[i]);
	strcpy(out + k, end);
	return true;
}

bool edit_quick(const char *line, char *out, size_t room, bool *on)
{
	return out && quick(line, out, room, on, NULL, NULL);
}

bool edit_quick_at(const char *line, size_t *at, size_t *n)
{
	return quick(line, NULL, 0, NULL, at, n);
}

/* ---- The card ---- */

static unsigned crc_of(const char *bytes, size_t n)
{
	unsigned crc = 0xFFFFFFFFu;

	for (size_t i = 0; i < n; i++) {
		crc ^= (unsigned char)bytes[i];
		for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (0xEDB88320u & (0u - (crc & 1)));
	}
	return ~crc;
}

static edit_err err_of(int sys)
{
	return sys == ENOSPC || sys == EDQUOT ? EDIT_E_ROOM : sys == EROFS || sys == EACCES || sys == EPERM ? EDIT_E_KEPT :
	       sys == ENOENT || sys == ENOTDIR || sys == ENODEV ? EDIT_E_GONE : EDIT_E_IO;
}

static void tick(const fop_hooks *h)
{
	if (h && h->tick) h->tick(h->ctx);
}

static void dir_of(const char *path, char *dir, size_t room)
{
	const char *slash = strrchr(path, '/');

	if (!slash) snprintf(dir, room, ".");
	else if (slash == path) snprintf(dir, room, "/");
	else snprintf(dir, room, "%.*s", (int)(slash - path), path);
}

/* `from` gets the name `to` with one rename: over what is there, or where it
 * `must_be_free` only onto a name nothing has. What is there and can share
 * its data with a name put aside is put aside too, and not written over
 * (fops.h). -1 with errno, and nothing changed. */
static int give_name(const fop_hooks *h, const char *from, const char *to, bool must_be_free)
{
	char *held = NULL;
	int r;

	if (!must_be_free && fop_step_aside(to, h, &held) < 0) return -1;
	r = h && h->rename ? h->rename(h->ctx, from, to) : must_be_free ? fop_rename_free(from, to) : rename(from, to);
	if (r) fop_step_back(held, to, h);
	else free(held);
	return r;
}

/* Put the folder on the card: a name that was given in it is there for good
 * only then (fsync(2)). -1 with errno where the card did not confirm it. */
static int sync_dir(const fop_hooks *h, const char *dir)
{
	int fd, r, sys;

	if (h && h->sync) {
		r = h->sync(h->ctx, dir);
	} else {
		if ((fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) < 0) return -1;
		r = fsync(fd);
		sys = errno;
		close(fd);
		errno = sys;
	}
	/* A driver with no fsync for a folder says one of these: there is
	 * nothing there to ask, and no failure that was told */
	return r && (errno == EINVAL || errno == ENOTSUP) ? 0 : r;
}

/* After a rename: the file that is now at `path` put on the card itself, and
 * then its folder `dir`. In this order: FAT writes the new name empty, and its
 * clusters and size only with the file (fops.c's confirm says where), so a
 * folder put on the card first would have an empty file there and the old
 * name gone. -1 with errno, and the folder is not asked for then. */
static int confirm(const fop_hooks *h, const char *path, const char *dir)
{
	return fop_sync_entry(h, path) ? -1 : sync_dir(h, dir);
}

/* A name given back after a step that failed: `held` takes `to` again. False
 * where it could not, and it keeps the name it has. What the card says of it
 * changes no answer: the first failure is the one that is told. */
static bool give_back(const fop_hooks *h, const char *held, const char *to, const char *dir)
{
	if (give_name(h, held, to, false)) return false;
	(void)confirm(h, to, dir);
	return true;
}

/* The old file `path` in `dir` goes, or where it can be another old file's
 * second name, after a rename that the power cut off, is put aside (fops.h).
 * -1 with errno: it is still there. */
static int let_go(const fop_hooks *h, const char *path, const char *dir)
{
	const int r = fop_spare(path, dir, h);

	return r < 0 ? -1 : r ? 0 : fop_remove(path, h) < 0 ? -1 : 0;
}

/* `bytes` whole on the card under a part's name in `dir`: its path into
 * `part`. On any failure no part is left. */
static edit_err write_part(const char *dir, const char *bytes, size_t n, mode_t mode, const fop_hooks *h, char *part, size_t room)
{
	static unsigned count;
	size_t at = 0;
	int fd, sys;

	snprintf(part, room, "%s/%sedit-%d-%u", dir, FOP_PART_PREFIX, (int)getpid(), ++count);
	fd = open(part, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode ? mode : 0644);
	if (fd < 0) return err_of(errno);
	while (at < n) {
		const size_t piece = n - at < PIECE ? n - at : PIECE;
		const ssize_t put = h && h->write ? h->write(h->ctx, fd, bytes + at, piece) : write(fd, bytes + at, piece);

		if (put < 0 && errno == EINTR) continue;
		if (put <= 0) {
			sys = put ? errno : EIO;
			close(fd);
			unlink(part);
			return err_of(sys);
		}
		at += (size_t)put;
		tick(h);
	}
	if (fsync(fd)) {
		sys = errno;
		close(fd);
		unlink(part);
		return err_of(sys);
	}
	if (close(fd)) {
		sys = errno;
		unlink(part);
		return err_of(sys);
	}
	tick(h);
	return EDIT_OK;
}

static long long room_in(const char *dir, const fop_hooks *h)
{
	struct statvfs card;

	if (h && h->free_bytes) return h->free_bytes(h->ctx, dir);
	if (statvfs(dir, &card)) return -1;
	return (long long)card.f_bavail * (long long)card.f_frsize;
}

/* ---- The ledger: the old files this editor wrote ---- */

struct entry {
	unsigned crc;
	size_t   size;
	char    *old, *of;   /* the old file, and the file it is the old one of */
};

struct ledger {
	struct entry e[LEDGER_MOST];
	int n;
};

static void ledger_free(struct ledger *l)
{
	for (int i = 0; i < l->n; i++) {
		free(l->e[i].old);
		free(l->e[i].of);
	}
	l->n = 0;
}

/* A line of it: the sum, the size, the old file's path, a tab, the file's */
static void ledger_read(const char *path, struct ledger *l)
{
	char *buf, *line, *next;
	size_t n;

	l->n = 0;
	if (!path || read_whole(path, 1 << 20, &buf, &n, NULL) != EDIT_OK) return;
	buf[n] = '\0';
	for (line = buf; line && *line; line = next) {
		unsigned crc;
		unsigned long size;
		int used = 0;
		char *tab;

		if ((next = strchr(line, '\n'))) *next++ = '\0';
		if (sscanf(line, "%8x %lu %n", &crc, &size, &used) != 2 || !used || !(tab = strchr(line + used, '\t'))) continue;
		*tab = '\0';
		if (l->n == LEDGER_MOST) {
			free(l->e[0].old);
			free(l->e[0].of);
			memmove(l->e, l->e + 1, sizeof *l->e * (LEDGER_MOST - 1));
			l->n--;
		}
		l->e[l->n].crc = crc;
		l->e[l->n].size = (size_t)size;
		l->e[l->n].old = copy_of(line + used, strlen(line + used));
		l->e[l->n].of = copy_of(tab + 1, strlen(tab + 1));
		if (l->e[l->n].old && l->e[l->n].of) l->n++;
		else { free(l->e[l->n].old); free(l->e[l->n].of); }
	}
	free(buf);
}

/* Whether the file at `old` is the one the ledger's entry `e` is about:
 * its size and its sum are what was written */
static bool same_as(const struct entry *e, const char *old)
{
	char *bytes;
	size_t n;
	bool same;

	if (read_whole(old, EDIT_MOST * 2, &bytes, &n, NULL) != EDIT_OK) return false;
	same = n == e->size && crc_of(bytes, n) == e->crc;
	free(bytes);
	return same;
}

/* The newest entry about the old file `old`, or NULL */
static const struct entry *ledger_about(const struct ledger *l, const char *old)
{
	for (int i = l->n - 1; i >= 0; i--)
		if (!strcmp(l->e[i].old, old)) return &l->e[i];
	return NULL;
}

/* The ledger with `old` as the old file of `of`, written as a file is: a
 * part, then its name. A path with a tab or a line's end in it is not
 * written down: its old file is then nobody's, and is never replaced. False
 * where the ledger is the one it was. */
static bool ledger_put(const char *path, const char *old, const char *of, const char *bytes, size_t n, const fop_hooks *h)
{
	static struct ledger l;
	char dir[PATH_MAX], part[PATH_MAX], *text;
	size_t room = 64, at = 0;
	bool put = false;
	int i;

	if (!path || strpbrk(old, "\t\n\r") || strpbrk(of, "\t\n\r")) return false;
	ledger_read(path, &l);
	for (i = 0; i < l.n; i++) room += strlen(l.e[i].old) + strlen(l.e[i].of) + 32;
	room += strlen(old) + strlen(of) + 32;
	if (!(text = malloc(room))) { ledger_free(&l); return false; }
	for (i = 0; i < l.n; i++) {
		/* One entry an old file: the one written now is it */
		if (!strcmp(l.e[i].old, old)) continue;
		at += (size_t)snprintf(text + at, room - at, "%08x %lu %s\t%s\n", l.e[i].crc, (unsigned long)l.e[i].size, l.e[i].old, l.e[i].of);
	}
	at += (size_t)snprintf(text + at, room - at, "%08x %lu %s\t%s\n", crc_of(bytes, n), (unsigned long)n, old, of);
	ledger_free(&l);
	dir_of(path, dir, sizeof dir);
	/* What a save that the power stopped left in the app's own folder; what
	 * can be the ledger's second name is put aside by it */
	fop_sweep_parts(dir);
	if (write_part(dir, text, at, 0600, h, part, sizeof part) == EDIT_OK) {
		put = !give_name(h, part, path, false);
		if (put) (void)confirm(h, path, dir);
		else unlink(part);
		tick(h);
	}
	free(text);
	return put;
}

bool edit_old(const char *path, const char *ledger, char *old, size_t room, time_t *when)
{
	static struct ledger l;
	struct stat st;
	bool found = false;

	ledger_read(ledger, &l);
	for (int i = l.n - 1; i >= 0 && !found; i--) {
		if (strcmp(l.e[i].of, path)) continue;
		/* The newest entry about that old file is the one that counts */
		if (ledger_about(&l, l.e[i].old) != &l.e[i] || !same_as(&l.e[i], l.e[i].old) || lstat(l.e[i].old, &st)) continue;
		if (old) snprintf(old, room, "%s", l.e[i].old);
		if (when) *when = st.st_mtime;
		found = true;
	}
	ledger_free(&l);
	return found;
}

/* The name the old file of `path` gets: "<path>.old" where that is free or
 * is an old file of this editor's that nobody changed, else "<path>.2.old"
 * and on. *mine says it is there and may be replaced. With `beside`, a free
 * name only: the old file this opening wrote stays too. False where every
 * name is somebody's. */
static bool old_name(const char *path, const char *ledger, bool beside, char *out, size_t room, bool *mine)
{
	static struct ledger l;
	struct stat st;
	bool found = false;

	ledger_read(ledger, &l);
	for (int k = 1; k <= EDIT_OLD_MOST && !found; k++) {
		const struct entry *e;

		if (k == 1) snprintf(out, room, "%s%s", path, EDIT_OLD);
		else snprintf(out, room, "%s.%d%s", path, k, EDIT_OLD);
		if (lstat(out, &st)) {
			*mine = false;
			found = errno == ENOENT;
			if (!found) break;
		} else if (!beside && (e = ledger_about(&l, out)) && !strcmp(e->of, path) && S_ISREG(st.st_mode) && same_as(e, out)) {
			*mine = true;
			found = true;
		}
	}
	ledger_free(&l);
	return found;
}

/* The text is the file's: no line is changed, and Undo starts anew. `sure`:
 * the card confirmed the folder. Where it did not, the text is still one to
 * be saved. */
static void now_saved(edit_doc *doc, bool sure)
{
	for (int i = 0; i < doc->n; i++) doc->line[i].changed = doc->line[i].added = false;
	doc->removed = 0;
	doc->saved = doc->rev;
	doc->unsure = !sure;
	steps_free(doc);
}

static char *bytes_of(const edit_doc *doc, size_t *n)
{
	static const char *const END[] = { "", "\n", "\r\n", "\r" };
	size_t room = 4, at = 0;
	char *out;
	int i;

	for (i = 0; i < doc->n; i++) room += strlen(doc->line[i].text) + 2;
	if (!(out = malloc(room))) return NULL;
	if (doc->bom) {
		memcpy(out, "\xEF\xBB\xBF", 3);
		at = 3;
	}
	for (i = 0; i < doc->n; i++) {
		const size_t len = strlen(doc->line[i].text), end = strlen(END[doc->line[i].eol]);

		memcpy(out + at, doc->line[i].text, len);
		memcpy(out + at + len, END[doc->line[i].eol], end);
		at += len + end;
	}
	*n = at;
	return out;
}

/* The old file that stepped aside for a save takes its name again, and is
 * written down as this editor's as it was */
static void old_back(const char *ledger, const char *held, const char *old_path, const char *path, const char *dir, const fop_hooks *h)
{
	char *bytes;
	size_t n;

	if (!give_back(h, held, old_path, dir) || read_whole(old_path, EDIT_MOST * 2, &bytes, &n, NULL) != EDIT_OK) return;
	ledger_put(ledger, old_path, path, bytes, n, h);
	free(bytes);
}

edit_err edit_save(edit_doc *doc, const char *path, const char *ledger, const fop_hooks *hooks, char *old, size_t room)
{
	char dir[PATH_MAX], part[PATH_MAX], part_was[PATH_MAX] = "", held[PATH_MAX] = "", old_path[PATH_MAX] = "";
	char *now = NULL, *was = NULL;
	size_t now_n = 0, was_n = 0;
	mode_t mode = 0644;
	bool keep, foreign, mine = false, sure;
	long long have;
	edit_err err;

	if (old && room) old[0] = '\0';
	dir_of(path, dir, sizeof dir);
	/* The file's name is written over, and an old file's: a part that can be
	 * the second name of one is put aside first */
	if (fop_spare_in(dir, hooks)) return err_of(errno);
	edit_settle(path, ledger);
	if (!(now = bytes_of(doc, &now_n))) return EDIT_E_MEMORY;
	/* The file as the card has it: what the old file is a copy of. A file
	 * that is gone has no old one, and is written anew. */
	err = read_whole(path, EDIT_MOST * 2, &was, &was_n, &mode);
	/* Not the file that was read or last saved: another program wrote it
	 * since. It is kept as an old file whatever was kept before, so that
	 * a save never takes away what somebody else put there. */
	foreign = err == EDIT_OK && (was_n != doc->card_n || crc_of(was, was_n) != doc->card_sum);
	keep = err == EDIT_OK && (!doc->old_made || foreign);
	if (err != EDIT_OK && err != EDIT_E_GONE) { free(now); return err; }
	if (access(dir, W_OK) && (errno == EROFS || errno == EACCES)) { free(now); free(was); return EDIT_E_KEPT; }
	/* Room for all that will be written, before the first byte */
	have = room_in(dir, hooks);
	if (have >= 0 && (unsigned long long)have < (unsigned long long)now_n + (keep ? was_n : 0)) { free(now); free(was); return EDIT_E_ROOM; }
	if (keep) {
		if (!old_name(path, ledger, doc->old_made, old_path, sizeof old_path, &mine)) { free(now); free(was); return EDIT_E_IO; }
		if ((err = write_part(dir, was, was_n, mode, hooks, part_was, sizeof part_was)) != EDIT_OK) { free(now); free(was); return err; }
	}
	/* The new text whole as a part too, before a name changes: a card that
	 * refuses it leaves the file and every old file as they were */
	if ((err = write_part(dir, now, now_n, mode, hooks, part, sizeof part)) != EDIT_OK) {
		if (keep) unlink(part_was);
		free(now);
		free(was);
		return err;
	}
	if (keep) {
		/* An old file of this editor's own from an opening before steps
		 * aside under a free name, and goes only once the new file stands */
		if (mine) {
			bool is_free;

			if (!old_name(path, ledger, true, held, sizeof held, &is_free) || give_name(hooks, old_path, held, false)) {
				unlink(part_was);
				unlink(part);
				free(now);
				free(was);
				return EDIT_E_IO;
			}
		}
		if (give_name(hooks, part_was, old_path, true)) {
			err = err_of(errno);
			if (mine) give_back(hooks, held, old_path, dir);
			unlink(part_was);
			unlink(part);
			free(now);
			free(was);
			return err;
		}
		tick(hooks);
		if ((mine && fop_sync_entry(hooks, held)) || confirm(hooks, old_path, dir)) {
			/* The old file is not known to be on the card, so the file
			 * it is a copy of is not touched: all as it was */
			err = err_of(errno);
			if (!mine || !give_back(hooks, held, old_path, dir)) unlink(old_path);
			unlink(part);
			free(now);
			free(was);
			return err;
		}
		tick(hooks);
		ledger_put(ledger, old_path, path, was, was_n, hooks);
	}
	free(was);
	if (give_name(hooks, part, path, false)) {
		err = err_of(errno);
		unlink(part);
		if (keep && mine) old_back(ledger, held, old_path, path, dir, hooks);
		free(now);
		return err;
	}
	doc->card_n = now_n;
	doc->card_sum = crc_of(now, now_n);
	free(now);
	tick(hooks);
	sure = !confirm(hooks, path, dir);
	tick(hooks);
	/* The new file stands: the old file that stepped aside goes. Where the
	 * card did not confirm the new one, that old file stays under the name
	 * it has. */
	if (sure && keep && mine && !let_go(hooks, held, dir)) sure = !sync_dir(hooks, dir);
	if (keep) {
		doc->old_made = true;
		if (old && room) snprintf(old, room, "%s", old_path);
	}
	now_saved(doc, sure);
	return sure ? EDIT_OK : EDIT_E_UNSURE;
}

bool edit_stale(const edit_doc *doc, const char *path)
{
	char *bytes;
	size_t n;
	bool same;
	const edit_err err = read_whole(path, EDIT_MOST * 2, &bytes, &n, NULL);

	/* Gone: a save writes it anew, and nothing of anybody's is under it.
	 * Not readable or too large now: it is not the file that was opened. */
	if (err == EDIT_E_GONE) return false;
	if (err != EDIT_OK) return true;
	same = n == doc->card_n && crc_of(bytes, n) == doc->card_sum;
	free(bytes);
	return !same;
}

edit_err edit_save_copy(edit_doc *doc, const char *path, const fop_hooks *hooks, char *copy, size_t room)
{
	char dir[PATH_MAX], part[PATH_MAX], name[FOP_NAME_MAX + 1], to[PATH_MAX];
	const char *slash = strrchr(path, '/');
	struct stat st;
	mode_t mode = 0644;
	char *now;
	size_t now_n = 0;
	long long have;
	edit_err err;
	bool sure;
	int tries;

	if (copy && room) copy[0] = '\0';
	dir_of(path, dir, sizeof dir);
	if (!stat(path, &st)) mode = st.st_mode & 0777;
	if (!(now = bytes_of(doc, &now_n))) return EDIT_E_MEMORY;
	if (access(dir, W_OK) && (errno == EROFS || errno == EACCES)) { free(now); return EDIT_E_KEPT; }
	have = room_in(dir, hooks);
	if (have >= 0 && (unsigned long long)have < (unsigned long long)now_n) { free(now); return EDIT_E_ROOM; }
	if ((err = write_part(dir, now, now_n, mode, hooks, part, sizeof part)) != EDIT_OK) { free(now); return err; }
	/* Onto a name that is free, and only while it is: one that another
	 * program takes meanwhile is left to it, and the next is tried */
	for (tries = 0; ; tries++) {
		if (tries == 8 || !fop_free_name(dir, slash ? slash + 1 : path, false, name, sizeof name) ||
		    snprintf(to, sizeof to, "%s/%s", dir, name) >= (int)sizeof to) {
			unlink(part);
			free(now);
			return EDIT_E_IO;
		}
		if (!give_name(hooks, part, to, true)) break;
		if (errno != EEXIST) {
			err = err_of(errno);
			unlink(part);
			free(now);
			return err;
		}
	}
	tick(hooks);
	sure = !confirm(hooks, to, dir);
	tick(hooks);
	/* The copy is the file the lines are of now, and it is new: it has no
	 * old file, and a later save of this opening makes none */
	doc->card_n = now_n;
	doc->card_sum = crc_of(now, now_n);
	free(now);
	now_saved(doc, sure);
	doc->old_made = true;
	if (copy && room) snprintf(copy, room, "%s", to);
	return sure ? EDIT_OK : EDIT_E_UNSURE;
}

/* ---- A copy of lines that are not saved ---- */

void edit_kept_name(const char *dir, const char *of, char *out, size_t room)
{
	unsigned long long mix = 0xcbf29ce484222325ull;

	/* A path is longer than a name may be, and has slashes: its hash
	 * (FNV-1a), and the path itself is in the copy */
	for (const char *c = of; *c; c++) mix = (mix ^ (unsigned char)*c) * 0x100000001b3ull;
	snprintf(out, room, "%s/%s%016llx", dir, EDIT_KEPT, mix);
}

char *edit_kept_make(const edit_doc *doc, const char *of, int cur, size_t *n)
{
	char head[64], what[64], *text, *out;
	size_t text_n = 0, of_n = strlen(of), what_n, head_n, all;

	*n = 0;
	/* The path is a line of it */
	if (strpbrk(of, "\r\n") || !(text = bytes_of(doc, &text_n))) return NULL;
	what_n = (size_t)snprintf(what, sizeof what, "%08x %lu %d\n", doc->card_sum, (unsigned long)doc->card_n, cur);
	all = what_n + of_n + 1 + text_n;
	if (!(out = malloc(sizeof head + all))) { free(text); return NULL; }
	/* All but the first line, where it will be, for its sum */
	memcpy(out + sizeof head, what, what_n);
	memcpy(out + sizeof head + what_n, of, of_n);
	out[sizeof head + what_n + of_n] = '\n';
	memcpy(out + sizeof head + what_n + of_n + 1, text, text_n);
	free(text);
	head_n = (size_t)snprintf(head, sizeof head, "%08x %lu\n", crc_of(out + sizeof head, all), (unsigned long)all);
	memmove(out + head_n, out + sizeof head, all);
	memcpy(out, head, head_n);
	*n = head_n + all;
	return out;
}

bool edit_kept_room(const char *path, size_t n, const fop_hooks *hooks)
{
	char dir[PATH_MAX];
	long long have;

	dir_of(path, dir, sizeof dir);
	have = room_in(dir, hooks);
	return have < 0 || (unsigned long long)have >= (unsigned long long)n;
}

edit_err edit_kept_write(const char *path, const char *bytes, size_t n, const fop_hooks *hooks)
{
	char dir[PATH_MAX], part[PATH_MAX];
	edit_err err;

	dir_of(path, dir, sizeof dir);
	if (!edit_kept_room(path, n, hooks)) return EDIT_E_ROOM;
	if (fop_spare_in(dir, hooks)) return err_of(errno);
	if ((err = write_part(dir, bytes, n, 0600, hooks, part, sizeof part)) != EDIT_OK) return err;
	if (give_name(hooks, part, path, false)) {
		err = err_of(errno);
		unlink(part);
		return err;
	}
	tick(hooks);
	return confirm(hooks, path, dir) ? EDIT_E_UNSURE : EDIT_OK;
}

void edit_kept_remove(const char *path, const fop_hooks *hooks)
{
	char dir[PATH_MAX];

	dir_of(path, dir, sizeof dir);
	if (fop_spare_in(dir, hooks) || fop_remove(path, hooks) < 0) return;
	/* Not confirmed, it can be there again after a power loss, and is asked
	 * about once more: nothing is lost by that */
	(void)sync_dir(hooks, dir);
}

/* The lines of `doc` that are not the card's marked as changed. With as many
 * lines as the card has, each is held to its own; else what is the same at
 * the start and at the end is, and all between is changed. */
static void mark_against(edit_doc *doc, const edit_doc *card)
{
	const int more = doc->n - card->n, least = more < 0 ? doc->n : card->n;
	int top = 0, foot = 0;

	if (more) {
		while (top < least && !strcmp(doc->line[top].text, card->line[top].text)) top++;
		while (foot < least - top && !strcmp(doc->line[doc->n - 1 - foot].text, card->line[card->n - 1 - foot].text)) foot++;
	}
	for (int i = top; i < doc->n - foot; i++) {
		doc->line[i].changed = more || strcmp(doc->line[i].text, card->line[i].text);
		doc->line[i].added = more > 0 && i >= doc->n - foot - more;
	}
	doc->removed = more < 0 ? -more : 0;
}

edit_err edit_kept_read(const char *path, const char *of, const edit_doc *card, edit_doc **out, int *cur, bool *changed)
{
	char *buf, *line, *text, *now = NULL;
	unsigned long all = 0, from_n = 0;
	unsigned sum = 0, from = 0;
	int used = 0, at = 0;
	size_t n, now_n = 0;
	edit_doc *doc = NULL;
	bool same;
	edit_err err = read_whole(path, EDIT_MOST * 4, &buf, &n, NULL);

	*out = NULL;
	*cur = 0;
	*changed = false;
	if (err == EDIT_E_GONE || err == EDIT_E_MEMORY) return err;
	if (err != EDIT_OK) {
		edit_kept_remove(path, NULL);
		return EDIT_E_GONE;
	}
	buf[n] = '\0';
	/* Whole, by its first line, before a word of it is believed */
	line = strchr(buf, '\n');
	if (!line || sscanf(buf, "%8x %lu", &sum, &all) != 2 || all != n - (size_t)(line + 1 - buf) || crc_of(line + 1, all) != sum) goto none;
	line++;
	if (sscanf(line, "%8x %lu %d%n", &from, &from_n, &at, &used) != 3 || line[used] != '\n') goto none;
	line += used + 1;
	if (!(text = strchr(line, '\n'))) goto none;
	*text++ = '\0';
	/* Another file's, whose path has the same hash: not this one's to
	 * remove */
	if (strcmp(line, of)) {
		free(buf);
		return EDIT_E_GONE;
	}
	n -= (size_t)(text - buf);
	if (!utf8((const unsigned char *)text, n)) goto none;
	if (!(now = bytes_of(card, &now_n)) || lines_of(text, n, &doc) != EDIT_OK) {
		free(now);
		free(buf);
		return EDIT_E_MEMORY;
	}
	same = n == now_n && !memcmp(text, now, n);
	free(now);
	/* The file has it all: a save that the power stopped after it was done */
	if (same) goto none;
	free(buf);
	mark_against(doc, card);
	/* Still to be saved, over the file they came from: edit_stale and
	 * edit_save tell one that another program wrote since */
	doc->card_n = from_n;
	doc->card_sum = from;
	doc->rev = doc->next_rev = 1;
	*changed = from_n != card->card_n || from != card->card_sum;
	*cur = at < 0 ? 0 : at >= doc->n ? doc->n - 1 : at;
	*out = doc;
	return EDIT_OK;

none:
	edit_free(doc);
	free(buf);
	edit_kept_remove(path, NULL);
	return EDIT_E_GONE;
}

/* Whether the file at `other` has these bytes, every one */
static bool twin_of(const char *bytes, size_t n, const char *other)
{
	char *theirs;
	size_t theirs_n;
	bool same;

	if (read_whole(other, EDIT_MOST * 2, &theirs, &theirs_n, NULL) != EDIT_OK) return false;
	same = theirs_n == n && !memcmp(theirs, bytes, n);
	free(theirs);
	return same;
}

void edit_settle(const char *path, const char *ledger)
{
	static struct ledger l;
	char newest[PATH_MAX] = "", older[PATH_MAX] = "", dir[PATH_MAX];
	char *file = NULL, *held = NULL;
	size_t file_n = 0, held_n = 0;

	if (!ledger || read_whole(path, EDIT_MOST * 2, &file, &file_n, NULL) != EDIT_OK) return;
	/* This editor's old files of the file that nobody changed: the newest two */
	ledger_read(ledger, &l);
	for (int i = l.n - 1; i >= 0 && !older[0]; i--) {
		if (strcmp(l.e[i].of, path) || ledger_about(&l, l.e[i].old) != &l.e[i] || !same_as(&l.e[i], l.e[i].old)) continue;
		snprintf(newest[0] ? older : newest, PATH_MAX, "%s", l.e[i].old);
	}
	ledger_free(&l);
	dir_of(path, dir, sizeof dir);
	if (!older[0] || fop_spare_in(dir, NULL)) { free(file); return; }
	if (twin_of(file, file_n, newest)) {
		/* The restore had not reached the file: its held copy is the file's twin */
		if (!fop_remove(newest, NULL)) sync_dir(NULL, dir);
	} else if (twin_of(file, file_n, older) && read_whole(newest, EDIT_MOST * 2, &held, &held_n, NULL) == EDIT_OK) {
		/* The file is restored, and its old file is still its twin: the
		 * held text takes that name */
		if (!give_name(NULL, newest, older, false)) {
			(void)confirm(NULL, older, dir);
			ledger_put(ledger, older, path, held, held_n, NULL);
		}
		free(held);
	}
	free(file);
}

edit_err edit_restore(const char *path, const char *ledger, const fop_hooks *hooks)
{
	char dir[PATH_MAX], old_path[PATH_MAX], part_now[PATH_MAX], part_old[PATH_MAX], held[PATH_MAX];
	char *now = NULL, *old = NULL;
	size_t now_n = 0, old_n = 0;
	mode_t mode = 0644;
	long long have;
	edit_err err;
	bool mine, sure;

	dir_of(path, dir, sizeof dir);
	if (fop_spare_in(dir, hooks)) return err_of(errno);
	edit_settle(path, ledger);
	if (!edit_old(path, ledger, old_path, sizeof old_path, NULL)) return EDIT_E_NO_OLD;
	if ((err = read_whole(path, EDIT_MOST * 2, &now, &now_n, &mode)) != EDIT_OK) return err;
	if ((err = read_whole(old_path, EDIT_MOST * 2, &old, &old_n, NULL)) != EDIT_OK) { free(now); return err; }
	if (access(dir, W_OK) && (errno == EROFS || errno == EACCES)) { free(now); free(old); return EDIT_E_KEPT; }
	have = room_in(dir, hooks);
	if (have >= 0 && (unsigned long long)have < (unsigned long long)now_n + old_n) { free(now); free(old); return EDIT_E_ROOM; }
	/* The text of now first, whole, under a name of its own that no sweep
	 * takes: a free old file's name, written down as this editor's before
	 * it is there. From here to the end both texts are on the card under
	 * real names at every step, and what the power stops edit_settle
	 * finishes or takes back. Then the old text takes the file's name,
	 * and then the held one takes the old file's name. */
	if (!old_name(path, ledger, true, held, sizeof held, &mine)) { free(now); free(old); return EDIT_E_IO; }
	if ((err = write_part(dir, now, now_n, mode, hooks, part_now, sizeof part_now)) != EDIT_OK) { free(now); free(old); return err; }
	/* Not written down, the held text would be nobody's old file, and a
	 * stop on the way would leave it to stay so: nothing starts then */
	if (!ledger_put(ledger, held, path, now, now_n, hooks)) {
		unlink(part_now);
		free(now);
		free(old);
		return EDIT_E_IO;
	}
	if (give_name(hooks, part_now, held, true)) {
		err = err_of(errno);
		unlink(part_now);
		free(now);
		free(old);
		return err;
	}
	tick(hooks);
	if (confirm(hooks, held, dir)) {
		/* The text of now is not known to be on the card under that name,
		 * so the file that has it is not touched */
		err = err_of(errno);
		free(now);
		free(old);
		edit_settle(path, ledger);
		return err;
	}
	tick(hooks);
	if ((err = write_part(dir, old, old_n, mode, hooks, part_old, sizeof part_old)) != EDIT_OK) {
		/* The file is still the one of now: the held copy of it goes */
		unlink(held);
		free(now);
		free(old);
		return err;
	}
	free(old);
	if (give_name(hooks, part_old, path, false)) {
		err = err_of(errno);
		unlink(part_old);
		free(now);
		/* The held copy goes where the file is seen to be its twin still,
		 * so that the ledger's newest old file is the old text again */
		edit_settle(path, ledger);
		return err;
	}
	tick(hooks);
	if (confirm(hooks, path, dir)) {
		/* Not confirmed: the file may be the text of now again. That text
		 * stays under the held name, and the next opening ends it. */
		free(now);
		return EDIT_E_UNSURE;
	}
	tick(hooks);
	/* The file is the old text from here on, and the text of now is whole
	 * under the held name, an old file of this editor's that the ledger
	 * knows. What is left is which name it has: where it cannot have the
	 * old file's, or the ledger cannot take that name for it, it keeps the
	 * held one, and the restore is done all the same. */
	if (give_name(hooks, held, old_path, false)) {
		free(now);
		return EDIT_OK;
	}
	tick(hooks);
	sure = !confirm(hooks, old_path, dir);
	tick(hooks);
	if (!ledger_put(ledger, old_path, path, now, now_n, hooks) && !give_name(hooks, old_path, held, true)) (void)confirm(hooks, held, dir);
	free(now);
	return sure ? EDIT_OK : EDIT_E_UNSURE;
}
