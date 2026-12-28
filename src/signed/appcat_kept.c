/* SPDX-License-Identifier: GPL-3.0-only */
/* The half of the app store's list that needs a key: its signature, and the
 * copy kept on the card, which is trusted no more than the network is.
 * src/appcat.h says the rules; the lines themselves are src/appcat.c's.
 *
 * In this folder because it needs OpenSSL's libcrypto (through listsign.c),
 * which the launcher does not link: nothing under src/signed is in the
 * launcher's build. Whatever opens the store links these two files and
 * libcrypto beside src/appcat.c; tools/appcat-check.c does today. */
#include "../appcat.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../atomic.h"
#include "listsign.h"

/* A reason, as src/appcat.c words one: no word of the list in it but a
 * key's id, which is 16 hex digits by then */
#if defined(__GNUC__)
__attribute__((format(printf, 4, 5)))
#endif
static appcat_result no(appcat_result r, char *why, size_t n, const char *fmt, ...)
{
	char what[APPCAT_WHY_MAX];
	va_list ap;

	if (!why || !n) return r;
	va_start(ap, fmt);
	vsnprintf(what, sizeof what, fmt, ap);
	va_end(ap);
	snprintf(why, n, "apps list: %s", what);
	return r;
}

/* What a list is held to before its signature is looked for */
static appcat_result sized(const char *text, size_t len, char *why, size_t why_len)
{
	if (!text || len == 0) return no(APPCAT_BAD, why, why_len, "it is empty");
	if (len > APPCAT_FILE_MAX)
		return no(APPCAT_BAD, why, why_len, "it is %lu bytes, and a list is %u at most",
		          (unsigned long)len, (unsigned)APPCAT_FILE_MAX);
	if (text[len - 1] != '\n')
		return no(APPCAT_BAD, why, why_len, "its last line does not end with a new line: the list is cut short");
	return APPCAT_OK;
}

/* ---- the signature ----------------------------------------------------------- */

/* System Update's folder of keys, by its name: /etc/zyperos/update-keys on a
 * handheld, res/update/keys in the repository. Trailing slashes and doubled
 * ones are not part of a name. */
static bool update_keys(const char *dir)
{
	const char *end = dir + strlen(dir), *last, *before;
	size_t n, m;

	while (end > dir && end[-1] == '/') end--;
	last = end;
	while (last > dir && last[-1] != '/') last--;
	n = (size_t)(end - last);
	if (n == 11 && !memcmp(last, "update-keys", 11)) return true;
	if (n != 4 || memcmp(last, "keys", 4)) return false;
	end = last;
	while (end > dir && end[-1] == '/') end--;
	before = end;
	while (before > dir && before[-1] != '/') before--;
	m = (size_t)(end - before);
	return m == 6 && !memcmp(before, "update", 6);
}

static appcat_result keys_ok(const char *keys_dir, char *why, size_t why_len)
{
	if (!keys_dir || !keys_dir[0]) return no(APPCAT_BAD, why, why_len, "no folder of the store's keys was named");
	if (update_keys(keys_dir))
		return no(APPCAT_BAD, why, why_len, "the keys it was to be checked against are System Update's: "
		          "the store's keys are never the update keys");
	return APPCAT_OK;
}

bool appcat_has_key(const char *keys_dir)
{
	char path[512], id[LISTSIGN_KEYID + 1];
	struct dirent *e;
	bool has = false;
	DIR *d;

	if (keys_ok(keys_dir, NULL, 0) != APPCAT_OK || !(d = opendir(keys_dir))) return false;
	while (!has && (e = readdir(d))) {
		/* A key the check would find: <its own id>.pem */
		if (strlen(e->d_name) != LISTSIGN_KEYID + 4 || strcmp(e->d_name + LISTSIGN_KEYID, ".pem")) continue;
		if (snprintf(path, sizeof path, "%s/%s", keys_dir, e->d_name) >= (int)sizeof path) continue;
		has = listsign_key_id(path, id) && !strncmp(id, e->d_name, LISTSIGN_KEYID);
	}
	closedir(d);
	return has;
}

/* "sign <key id> <signature>" and its newline */
#define SIGN_LINE (5 + LISTSIGN_KEYID + 1 + LISTSIGN_B64 + 1)

appcat_result appcat_verify(const char *text, size_t len, const char *keys_dir, char *why, size_t why_len)
{
	char keyid[LISTSIGN_KEYID + 1], again[LISTSIGN_B64 + 1];
	unsigned char sig[LISTSIGN_SIG];
	appcat_result res;
	const char *s;

	if (why && why_len) why[0] = '\0';
	if ((res = keys_ok(keys_dir, why, why_len)) != APPCAT_OK) return res;
	if ((res = sized(text, len, why, why_len)) != APPCAT_OK) return res;
	/* The last line is the sign line, and every byte before it was signed */
	if (len <= SIGN_LINE || text[len - SIGN_LINE - 1] != '\n')
		return no(APPCAT_BAD, why, why_len, "its last line is no sign line: it is not signed, or cut short");
	s = text + len - SIGN_LINE;
	memcpy(keyid, s + 5, LISTSIGN_KEYID);
	keyid[LISTSIGN_KEYID] = '\0';
	if (memcmp(s, "sign ", 5) || s[5 + LISTSIGN_KEYID] != ' ' ||
	    !appcat_sign_ok(keyid, s + 5 + LISTSIGN_KEYID + 1, LISTSIGN_B64) ||
	    !listsign_sig_from_b64(s + 5 + LISTSIGN_KEYID + 1, LISTSIGN_B64, sig))
		return no(APPCAT_BAD, why, why_len, "its last line is no sign line: it is not signed, or cut short");
	/* One text for one signature, so no byte of the line is free to change */
	listsign_sig_to_b64(sig, again);
	if (memcmp(again, s + 5 + LISTSIGN_KEYID + 1, LISTSIGN_B64))
		return no(APPCAT_BAD, why, why_len, "its last line is no sign line: it is not signed, or cut short");

	switch (listsign_verify(text, len - SIGN_LINE, sig, keyid, keys_dir)) {
	case LISTSIGN_OK:
		return APPCAT_OK;
	case LISTSIGN_NO_KEY:
		return no(APPCAT_UNTRUSTED, why, why_len, "it is signed with key %s, which this ZyperOS does not have", keyid);
	case LISTSIGN_OTHER_KEY:
		return no(APPCAT_UNTRUSTED, why, why_len, "the key file %s.pem holds another key", keyid);
	case LISTSIGN_NO_MATCH:
		break;
	}
	return no(APPCAT_UNTRUSTED, why, why_len, "the signature does not match: the list was changed after key %s signed it",
	          keyid);
}

/* ---- the kept copy ------------------------------------------------------------ */

static bool kept_path(const char *dir, int level, char *out, size_t n)
{
	return dir && dir[0] && level >= 1 && level <= ZYPACK_API_MAX &&
	       snprintf(out, n, "%s/apps-%d.txt", dir, level) < (int)n;
}

/* The kept file into buf: APPCAT_NONE when there is none, APPCAT_BAD for a
 * file too big to be a list, APPCAT_ROOM when buf is too small for it */
static appcat_result kept_read(const char *path, char *buf, size_t cap, size_t *len, char *why, size_t why_len)
{
	struct stat st;
	size_t got = 0;
	ssize_t r = 0;
	int fd = open(path, O_RDONLY);

	*len = 0;
	if (fd < 0) {
		if (errno == ENOENT || errno == ENOTDIR) return APPCAT_NONE;
		return no(APPCAT_FILE, why, why_len, "the kept copy could not be opened (%s)", strerror(errno));
	}
	if (fstat(fd, &st) || !S_ISREG(st.st_mode)) {
		close(fd);
		return no(APPCAT_FILE, why, why_len, "the kept copy is no file");
	}
	if (st.st_size <= 0 || (unsigned long long)st.st_size > APPCAT_FILE_MAX) {
		close(fd);
		return no(APPCAT_BAD, why, why_len, "the kept copy is empty or bigger than any list");
	}
	if ((size_t)st.st_size > cap) {
		close(fd);
		return no(APPCAT_ROOM, why, why_len, "the block given to read the kept copy into is too small");
	}
	while (got < (size_t)st.st_size && (r = read(fd, buf + got, (size_t)st.st_size - got)) > 0) got += (size_t)r;
	close(fd);
	if (r < 0 || got != (size_t)st.st_size)
		return no(APPCAT_FILE, why, why_len, "the kept copy could not be read whole");
	*len = got;
	return APPCAT_OK;
}

/* dir and the folder it is in, when they are not there: Apps/.store on a
 * card that has no app yet */
static void make_dirs(const char *dir)
{
	char parent[1024];
	const char *slash = strrchr(dir, '/');

	if (slash && slash > dir && (size_t)(slash - dir) < sizeof parent) {
		memcpy(parent, dir, (size_t)(slash - dir));
		parent[slash - dir] = '\0';
		mkdir(parent, 0755);
	}
	mkdir(dir, 0755);
}

appcat_result appcat_keep(const char *dir, const char *keys_dir, int level, const char *text, size_t len,
                          void *arena, size_t arena_len, appcat *out, char *why, size_t why_len)
{
	char path[1024];
	appcat_result res;
	long long kept_seq = 0;
	bool same = false;
	size_t kept_len;
	appcat cat;
	FILE *f;

	if (why && why_len) why[0] = '\0';
	if (out) memset(out, 0, sizeof *out);
	if (!kept_path(dir, level, path, sizeof path))
		return no(APPCAT_FILE, why, why_len, "no folder to keep it in, or no API level to keep it for");
	if ((res = appcat_verify(text, len, keys_dir, why, why_len)) != APPCAT_OK) return res;
	if (!arena) return no(APPCAT_ROOM, why, why_len, "the block given to read it into is too small");

	/* The kept list first, in the same block: the same bytes are kept
	 * already, and one that still verifies sets the floor for seq */
	res = kept_read(path, arena, arena_len, &kept_len, why, why_len);
	if (res == APPCAT_ROOM) return res;
	/* A kept list that does not read (a read error, a folder in its place)
	 * sets no floor and does not keep a verified list out: every later
	 * list, and each stop in it, would wait on a card repaired by hand. An
	 * empty folder in its place goes, so the list has its name again */
	if (res == APPCAT_FILE) rmdir(path);
	if (res == APPCAT_OK) {
		same = kept_len == len && !memcmp(arena, text, len);
		if (!same && appcat_verify(arena, kept_len, keys_dir, NULL, 0) == APPCAT_OK)
			kept_seq = appcat_seq(arena, kept_len, level);
	}
	if (why && why_len) why[0] = '\0';

	if ((res = appcat_parse(text, len, level, arena, arena_len, &cat, why, why_len)) != APPCAT_OK) return res;
	if (cat.seq < kept_seq)
		return no(APPCAT_OLDER, why, why_len, "its seq %lld is lower than the kept list's %lld: an old list is not taken",
		          cat.seq, kept_seq);
	if (!same) {
		make_dirs(dir);
		f = atomic_open(path, 0644);
		if (!f) return no(APPCAT_FILE, why, why_len, "the kept copy could not be made in %s (%s)", dir, strerror(errno));
		if (fwrite(text, 1, len, f) != len) {
			atomic_abort(f, path);
			return no(APPCAT_FILE, why, why_len, "the kept copy could not be written whole");
		}
		if (!atomic_commit(f, path)) return no(APPCAT_FILE, why, why_len, "the kept copy could not be put in place");
	}
	if (out) *out = cat;
	return APPCAT_OK;
}

appcat_result appcat_load_kept(const char *dir, const char *keys_dir, int level, void *arena, size_t arena_len,
                               appcat *out, char *why, size_t why_len)
{
	char path[1024];
	appcat_result res;
	size_t len;

	if (why && why_len) why[0] = '\0';
	if (!out) return APPCAT_BAD;
	memset(out, 0, sizeof *out);
	if (!kept_path(dir, level, path, sizeof path))
		return no(APPCAT_FILE, why, why_len, "no folder the list is kept in, or no API level it is kept for");
	if (!arena) return no(APPCAT_ROOM, why, why_len, "the block given to read the kept copy into is too small");
	if ((res = kept_read(path, arena, arena_len, &len, why, why_len)) != APPCAT_OK) return res;
	/* The card is anybody's to change: the signature again, before a line is read */
	if ((res = appcat_verify(arena, len, keys_dir, why, why_len)) != APPCAT_OK) return res;
	return appcat_parse_in(arena, len, arena_len, level, out, why, why_len);
}
