/* SPDX-License-Identifier: GPL-3.0-only */
/* The store's word on the apps on the card (src/appstate.h) */
#include "appstate.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static appstate_kind kind_of(const char *w, size_t n)
{
	if (n == 6 && !memcmp(w, "update", 6)) return APPSTATE_UPDATE;
	if (n == 7 && !memcmp(w, "stopped", 7)) return APPSTATE_STOPPED;
	if (n == 4 && !memcmp(w, "left", 4)) return APPSTATE_LEFT;
	return APPSTATE_NONE;
}

/* One line, without its end: true when it is a row. Its id and its state
 * decide that; a text that is not one is dropped from a stop, which stays,
 * and makes any other line no row. */
static bool line_row(const char *l, size_t n, appstate_row *r)
{
	const char *sp = memchr(l, ' ', n), *st, *tx;
	size_t idn, stn, txn;
	long chars;
	bool text_ok;

	if (!sp) return false;
	idn = (size_t)(sp - l);
	if (idn < ZYPACK_ID_MIN || idn > ZYPACK_ID_MAX) return false;
	memcpy(r->id, l, idn);
	r->id[idn] = '\0';
	if (!zypack_id_ok(r->id)) return false;
	st = sp + 1;
	tx = memchr(st, ' ', n - idn - 1);
	stn = tx ? (size_t)(tx - st) : n - idn - 1;
	if (!(r->kind = kind_of(st, stn))) return false;
	txn = tx ? n - idn - stn - 2 : 0;
	tx = tx ? tx + 1 : "";
	chars = zypack_chars(tx, txn);
	text_ok = chars >= 0 && chars <= APPSTATE_TEXT_CHARS && txn < sizeof r->text &&
	          !(txn && (tx[0] == ' ' || tx[txn - 1] == ' '));
	r->text[0] = '\0';
	if (text_ok) {
		memcpy(r->text, tx, txn);
		r->text[txn] = '\0';
		return true;
	}
	return r->kind == APPSTATE_STOPPED;
}

static appstate_row *row_of(appstate *s, const char *id)
{
	for (int i = 0; i < s->n; i++)
		if (!strcmp(s->row[i].id, id)) return &s->row[i];
	return NULL;
}

bool appstate_parse(const char *text, size_t len, appstate *out)
{
	size_t at = 0, lines = 1;

	memset(out, 0, sizeof *out);
	/* A row for every line there can be: none is ever left out for room */
	for (at = 0; at < len; at++) lines += text[at] == '\n';
	if (!(out->row = calloc(lines, sizeof *out->row))) return false;
	at = 0;
	while (at < len) {
		const char *l = text + at, *nl = memchr(l, '\n', len - at);
		size_t n = nl ? (size_t)(nl - l) : len - at;
		appstate_row r, *had;

		at += n + (nl ? 1 : 0);
		if (n && l[n - 1] == '\r') n--;
		if (!n) continue;
		memset(&r, 0, sizeof r);
		if (!line_row(l, n, &r)) {
			out->skipped++;
			continue;
		}
		if ((had = row_of(out, r.id))) {
			/* Twice: the first stays, but a stop wins wherever it is */
			if (r.kind == APPSTATE_STOPPED && had->kind != APPSTATE_STOPPED) *had = r;
			out->skipped++;
			continue;
		}
		out->row[out->n++] = r;
	}
	return true;
}

appstate_got appstate_read(const char *path, appstate *out)
{
	struct stat sb;
	char *buf;
	ssize_t got = 0, r = 0;
	bool ok;
	int fd;

	memset(out, 0, sizeof *out);
	/* Never through a link, never a pipe or a device: a plain file of the
	 * card's, of a size a list of apps can have */
	fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) return errno == ENOENT || errno == ENOTDIR ? APPSTATE_MISSING : APPSTATE_UNREAD;
	if (fstat(fd, &sb) != 0 || !S_ISREG(sb.st_mode) || sb.st_size > APPSTATE_FILE_MAX ||
	    !(buf = malloc((size_t)sb.st_size + 1))) {
		close(fd);
		return APPSTATE_UNREAD;
	}
	while (got < sb.st_size && (r = read(fd, buf + got, (size_t)(sb.st_size - got))) > 0) got += r;
	close(fd);
	/* Half a file could be a stop cut off: all of it, or none */
	ok = r >= 0 && got == sb.st_size && appstate_parse(buf, (size_t)got, out);
	free(buf);
	if (!ok) appstate_free(out);
	return ok ? APPSTATE_READ : APPSTATE_UNREAD;
}

void appstate_free(appstate *s)
{
	free(s->row);
	memset(s, 0, sizeof *s);
}

const appstate_row *appstate_of(const appstate *s, const char *id)
{
	for (int i = 0; id && i < s->n; i++)
		if (!strcmp(s->row[i].id, id)) return &s->row[i];
	return NULL;
}
