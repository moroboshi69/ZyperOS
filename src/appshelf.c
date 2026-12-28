/* SPDX-License-Identifier: GPL-3.0-only */
/* The apps on the card (src/appshelf.h) */
#include "appshelf.h"
#include "deepwalk.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

/* `name` in `dirfd`, as itself: never the file a link points at */
static bool is_plain(int dirfd, const char *name, struct stat *sb)
{
	struct stat s;

	if (!sb) sb = &s;
	return fstatat(dirfd, name, sb, AT_SYMLINK_NOFOLLOW) == 0 && S_ISREG(sb->st_mode);
}

static int open_dir_at(int dirfd, const char *name)
{
	return openat(dirfd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

/* <card>/Apps, itself a folder and no link */
static int open_apps(const char *card)
{
	char path[APPS_PATH];

	if (!card || (size_t)snprintf(path, sizeof path, "%s/%s", card, APPS_DIR) >= sizeof path) return -1;
	return open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

/* The app `name` of the Apps folder `apps`: its folder open, or -1 */
static int open_app(int apps, const char *name)
{
	struct stat sb;
	int fd;

	if (!zypack_id_ok(name)) return -1;
	if (fstatat(apps, name, &sb, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISDIR(sb.st_mode)) return -1;
	if ((fd = open_dir_at(apps, name)) < 0) return -1;
	if (!is_plain(fd, APPS_PACK, NULL)) {
		close(fd);
		return -1;
	}
	return fd;
}

bool apps_is_app(const char *apps_dir, const char *name)
{
	int apps = open(apps_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), fd;

	if (apps < 0) return false;
	fd = open_app(apps, name);
	close(apps);
	if (fd >= 0) close(fd);
	return fd >= 0;
}

/* A small file of an app's folder, whole: its bytes, or -1 */
static long read_small(int dir, const char *name, char *buf, size_t max)
{
	struct stat sb;
	long got = 0;
	ssize_t r;
	int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);

	if (fd < 0) return -1;
	if (fstat(fd, &sb) != 0 || !S_ISREG(sb.st_mode) || (size_t)sb.st_size > max) {
		close(fd);
		return -1;
	}
	while (got < (long)sb.st_size && (r = read(fd, buf + got, (size_t)sb.st_size - (size_t)got)) > 0) got += r;
	close(fd);
	return got;
}

/* The app in the open folder `dir`, named `id`, into `it` */
static void read_app(int dir, const char *id, const appstate *st, app_item *it)
{
	char text[ZYPACK_FILE_MAX];
	const appstate_row *row = appstate_of(st, id);
	struct stat pack, ms, is;
	zypack_manifest m;
	bool have_m, have_i;
	long n;

	memset(it, 0, sizeof *it);
	snprintf(it->id, sizeof it->id, "%s", id);
	snprintf(it->name, sizeof it->name, "%s", id);
	if (!is_plain(dir, APPS_PACK, &pack)) memset(&pack, 0, sizeof pack);
	it->pack_time = (long)pack.st_mtime;
	have_m = is_plain(dir, APPS_MANIFEST, &ms);
	have_i = is_plain(dir, APPS_ICON, &is);
	it->has_icon = have_i;
	it->from_card = is_plain(dir, APPS_FROM_CARD, NULL);
	it->stale = !have_m || !have_i || ms.st_mtime < pack.st_mtime || is.st_mtime < pack.st_mtime;
	if (have_m) {
		n = read_small(dir, APPS_MANIFEST, text, sizeof text);
		if (n >= 0 && zypack_parse(text, (size_t)n, &m, NULL, 0) && !strcmp(m.id, id)) {
			it->known = true;
			snprintf(it->name, sizeof it->name, "%s", m.name);
			snprintf(it->what, sizeof it->what, "%s", m.what);
			snprintf(it->by, sizeof it->by, "%s", m.by);
			snprintf(it->version, sizeof it->version, "%s", m.version);
			snprintf(it->license, sizeof it->license, "%s", m.license);
			snprintf(it->folder, sizeof it->folder, "%s", m.folder);
			memcpy(it->asks, m.asks, sizeof it->asks);
			it->nasks = m.nasks;
		} else {
			it->broken = true;
		}
	}
	if (row) {
		it->state = row->kind;
		snprintf(it->state_text, sizeof it->state_text, "%s", row->text);
	}
}

static int by_name(const void *a, const void *b)
{
	const app_item *x = a, *y = b;
	int c = strcasecmp(x->name, y->name);

	return c ? c : strcmp(x->id, y->id);
}

/* The store's word on the card's apps. When the file is there and cannot be
 * read, the shelf shows no states and says so in the log; the gate still
 * refuses a stopped app at its start (`zystore gate` in launch.sh's run_app,
 * which answers from the signed list and the pack, src/appstate.h) */
static void read_state(const char *card, appstate *st)
{
	char path[APPS_PATH];

	memset(st, 0, sizeof *st);
	if ((size_t)snprintf(path, sizeof path, "%s/%s/%s", card, APPS_DIR, APPSTATE_FILE) >= sizeof path) return;
	if (appstate_read(path, st) == APPSTATE_UNREAD)
		fprintf(stderr, "apps: %s is there and cannot be read (a link, no plain file, over %d KB, or an "
		        "error): the shelf shows no app's state\n", path, APPSTATE_FILE_MAX / 1024);
}

int apps_list(const char *card, app_item **out, int *skipped)
{
	appstate state, *st = &state;
	app_item *v = NULL;
	struct dirent *e;
	int apps = open_apps(card), n = 0, cap = 0, fd;
	DIR *d;

	*out = NULL;
	if (skipped) *skipped = 0;
	if (apps < 0 || !(d = fdopendir(apps))) {
		if (apps >= 0) close(apps);
		return 0;
	}
	read_state(card, st);
	while ((e = readdir(d)) && n < APPS_MAX) {
		if (e->d_name[0] == '.') continue;
		if ((fd = open_app(dirfd(d), e->d_name)) < 0) {
			if (skipped) ++*skipped;
			continue;
		}
		if (n == cap) {
			app_item *more = realloc(v, (size_t)(cap ? cap * 2 : 16) * sizeof *v);

			if (!more) { close(fd); break; }
			v = more;
			cap = cap ? cap * 2 : 16;
		}
		read_app(fd, e->d_name, st, &v[n++]);
		close(fd);
	}
	closedir(d);
	appstate_free(st);
	if (n) qsort(v, (size_t)n, sizeof *v, by_name);
	*out = v;
	return n;
}

bool apps_read(const char *card, const char *id, app_item *out)
{
	appstate st;
	int apps = open_apps(card), fd = apps >= 0 ? open_app(apps, id) : -1;

	if (fd >= 0) {
		read_state(card, &st);
		read_app(fd, id, &st, out);
		appstate_free(&st);
		close(fd);
	}
	if (apps >= 0) close(apps);
	return fd >= 0;
}

/* A file's room: the clusters it holds, as MENU > Storage counts a file
 * (src/storage.h) */
static unsigned long long room(const struct stat *sb)
{
	return deepwalk_room(sb);
}

/* Everything in the open folder `dir`, on the filesystem `dev`: its bytes
 * summed, and with `del` each of them deleted. A link is itself, a folder
 * on another filesystem is not gone into. However deep the app made its
 * folders: an app's data that Remove App could not take away would stay on
 * the card with no screen that removes it (src/deepwalk.h). False when
 * something would not go. `dir` is closed. */
static bool walk(int dir, dev_t dev, bool del, unsigned long long *bytes)
{
	return deepwalk(dir, dev, del, bytes);
}

bool apps_size(const char *card, const char *id, unsigned long long *all, unsigned long long *pack)
{
	struct stat sb, ps;
	int apps = open_apps(card), fd = apps >= 0 ? open_app(apps, id) : -1;
	unsigned long long sum = 0;

	if (apps >= 0) close(apps);
	if (fd < 0) return false;
	if (fstat(fd, &sb) != 0 || !is_plain(fd, APPS_PACK, &ps)) { close(fd); return false; }
	walk(fd, sb.st_dev, false, &sum);
	if (all) *all = sum + room(&sb);
	if (pack) *pack = room(&ps);
	return true;
}

bool apps_remove(const char *card, const char *id, unsigned long long *bytes)
{
	struct stat as, sb;
	unsigned long long sum = 0;
	int apps, fd;
	bool ok;

	if (bytes) *bytes = 0;
	/* The id before any path: "..", "a/b", a dot folder and a name too long
	 * are no ids, and nothing is opened for them */
	if (!zypack_id_ok(id)) return false;
	if ((apps = open_apps(card)) < 0) return false;
	/* The folder as itself: a link named as an app points anywhere */
	if (fstat(apps, &as) != 0 || fstatat(apps, id, &sb, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISDIR(sb.st_mode) ||
	    sb.st_dev != as.st_dev || (fd = open_dir_at(apps, id)) < 0) {
		close(apps);
		return false;
	}
	/* And the folder opened is the one looked at, not one put in its place
	 * between the two */
	{
		struct stat now;

		if (fstat(fd, &now) != 0 || now.st_ino != sb.st_ino || now.st_dev != sb.st_dev) {
			close(fd);
			close(apps);
			return false;
		}
	}
	/* Out of the shelf's sight in one step, under a name that is no app's
	 * (APPS_GONE and its id), and emptied there: a removal the power cuts
	 * short leaves no app with half of its files and no data that no screen
	 * lists, but a folder the next start finishes (launch.sh, apps_gone).
	 * What an earlier cut left under that name goes first; where it does
	 * not go, the next free name is taken (a dot and a digit after it), so
	 * that one file that will not delete does not keep the app on the card.
	 * The rename is on the card before the first file goes: on a card with
	 * no journal the deletes could be there and the rename not. Where the
	 * card does not take the rename the app stays whole. */
	{
		char gone[sizeof APPS_GONE + ZYPACK_ID_MAX + 3];
		struct stat old;
		int was, n;
		bool moved = false;

		for (n = 0; n < 10 && !moved; n++) {
			if (n == 0) snprintf(gone, sizeof gone, APPS_GONE "%s", id);
			else snprintf(gone, sizeof gone, APPS_GONE "%s.%d", id, n);
			if (fstatat(apps, gone, &old, AT_SYMLINK_NOFOLLOW) == 0) {
				if (S_ISDIR(old.st_mode) && old.st_dev == as.st_dev && (was = open_dir_at(apps, gone)) >= 0) {
					walk(was, old.st_dev, true, &sum);
					unlinkat(apps, gone, AT_REMOVEDIR);
				} else {
					unlinkat(apps, gone, 0);
				}
				if (fstatat(apps, gone, &old, AT_SYMLINK_NOFOLLOW) == 0) continue;
			}
			moved = renameat(apps, id, apps, gone) == 0;
			if (!moved) break;
		}
		if (!moved) {
			close(fd);
			close(apps);
			return false;
		}
		fsync(apps);
		ok = walk(fd, sb.st_dev, true, &sum);
		if (unlinkat(apps, gone, AT_REMOVEDIR) != 0) ok = false;
		else sum += room(&sb);
		fsync(apps);
	}
	close(apps);
	if (bytes) *bytes = sum;
	return ok;
}

long apps_icon_read(const char *path, unsigned char **bytes, int *w, int *h, const char **why)
{
	static const unsigned char SIG[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
	const char *said = NULL;
	unsigned char *buf = NULL;
	struct stat sb;
	long got = 0;
	ssize_t r;
	int fd;

	*bytes = NULL;
	*w = *h = 0;
	if (!why) why = &said;
	fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		*why = errno == ENOENT || errno == ENOTDIR ? APPS_ICON_NONE : errno == ELOOP ? "a link" : "it does not open";
		return -1;
	}
	if (fstat(fd, &sb) != 0 || !S_ISREG(sb.st_mode)) *why = "no plain file";
	else if (sb.st_size > APPS_ICON_BYTES) *why = "over an icon's size";
	/* The signature, then IHDR's length, its name, a width and a height */
	else if (sb.st_size < 24) *why = "no PNG";
	else if (!(buf = malloc((size_t)sb.st_size))) *why = "no memory";
	if (!buf) {
		close(fd);
		return -1;
	}
	while (got < (long)sb.st_size && (r = read(fd, buf + got, (size_t)sb.st_size - (size_t)got)) > 0) got += r;
	close(fd);
	if (got != (long)sb.st_size) *why = "it does not read";
	else if (memcmp(buf, SIG, sizeof SIG) || memcmp(buf + 8, "\0\0\0\r" "IHDR", 8)) *why = "no PNG";
	else {
		unsigned long pw = (unsigned long)buf[16] << 24 | (unsigned long)buf[17] << 16 |
		                   (unsigned long)buf[18] << 8 | buf[19];
		unsigned long ph = (unsigned long)buf[20] << 24 | (unsigned long)buf[21] << 16 |
		                   (unsigned long)buf[22] << 8 | buf[23];

		if (!pw || !ph || pw > APPS_ICON_SIDE || ph > APPS_ICON_SIDE) {
			*why = "a size no icon has";
		} else {
			*w = (int)pw;
			*h = (int)ph;
			*bytes = buf;
			return got;
		}
	}
	free(buf);
	return -1;
}

apps_line apps_line_of(const app_item *it)
{
	if (it->broken) return APPLINE_BROKEN;
	if (it->state == APPSTATE_STOPPED) return APPLINE_STOPPED;
	if (it->state == APPSTATE_UPDATE) return APPLINE_UPDATE;
	if (it->state == APPSTATE_LEFT) return APPLINE_LEFT;
	if (it->from_card) return APPLINE_FROM_CARD;
	return it->what[0] ? APPLINE_WHAT : APPLINE_NONE;
}

bool apps_starts(const app_item *it)
{
	return !it->broken && it->state != APPSTATE_STOPPED;
}
