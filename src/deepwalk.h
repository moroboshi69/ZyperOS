/* SPDX-License-Identifier: GPL-3.0-only */
/* A folder's whole tree walked from its own open file, however deep it is:
 * its bytes summed, and with `del` every file and folder in it removed.
 * For a folder that somebody else filled: an app's own folder, which
 * Remove App takes away (src/appshelf.c) and the store removes with it
 * (store/main.c).
 *
 * An app can make folders in folders without end, and a walk that calls
 * itself for each level, or keeps one folder open a level, stops at some
 * depth: the app's data then stays on the card with no screen that removes
 * it. So this one is a loop with no depth it gives up at. It keeps the
 * first DEEPWALK_OPEN levels open as it goes down, which is every tree an
 * honest app makes, and reads each of those folders once. Deeper than
 * that it closes a folder as it goes into one of its own, and comes back
 * by that folder's ".." and its name: what it holds open is then the same
 * few files at any depth, and what it remembers of the way is the names,
 * which grow with the depth and nothing else.
 *
 * It never leaves the tree and never follows a link. Every entry is asked
 * of its own name (AT_SYMLINK_NOFOLLOW) and removed by it; a folder is
 * gone into only by an open that takes no link (O_NOFOLLOW), and only when
 * the folder opened is the one just looked at; one on another filesystem
 * (something mounted inside) is not gone into. The way back up is ".." of
 * a folder it went into itself, taken only when what it leads to is the
 * folder it came from, by its number: a folder moved elsewhere under the
 * walk ends the walk, which says so, and takes it nowhere.
 *
 * Header only, as tools/zycard.h is: the launcher and the store's engine
 * are two programs. */
#ifndef ZYPEROS_DEEPWALK_H
#define ZYPEROS_DEEPWALK_H

#include <dirent.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* The levels whose folders stay open on the way down */
#define DEEPWALK_OPEN 32

/* The way down: for each level gone into, the folder's name in its parent
 * and the parent's number, one after the other in one block */
struct deepwalk_way {
	char *buf;
	size_t used, cap;
};

static inline bool deepwalk_push(struct deepwalk_way *w, const char *name, ino_t parent)
{
	const size_t len = strlen(name), need = len + 1 + sizeof parent + sizeof len;

	if (w->used + need > w->cap) {
		size_t cap = w->cap ? w->cap * 2 : 4096;
		char *buf;

		while (cap < w->used + need) cap *= 2;
		if (!(buf = realloc(w->buf, cap))) return false;
		w->buf = buf;
		w->cap = cap;
	}
	memcpy(w->buf + w->used, name, len + 1);
	memcpy(w->buf + w->used + len + 1, &parent, sizeof parent);
	memcpy(w->buf + w->used + len + 1 + sizeof parent, &len, sizeof len);
	w->used += need;
	return true;
}

/* The last level taken off the way: its name, where it lies in the way's
 * own block, and its parent's number. The name stays there, whole and as
 * long as it is, until the next deepwalk_push writes over it: no copy of it
 * is made into a place of a size somebody chose. A name is as long as its
 * filesystem lets it be, and that is not NAME_MAX bytes everywhere: exFAT
 * holds 255 UTF-16 units, which the kernel hands on as up to 765 bytes. */
static inline const char *deepwalk_pop(struct deepwalk_way *w, ino_t *parent)
{
	size_t len;

	memcpy(&len, w->buf + w->used - sizeof len, sizeof len);
	w->used -= len + 1 + sizeof *parent + sizeof len;
	memcpy(parent, w->buf + w->used + len + 1, sizeof *parent);
	return w->buf + w->used;
}

/* A file's room: the clusters it holds, as MENU > Storage counts a file
 * (src/storage.h) */
static inline unsigned long long deepwalk_room(const struct stat *sb)
{
	return (unsigned long long)sb->st_blocks * 512ull;
}

/* Everything in the open folder `top`, on the filesystem `dev`: its bytes
 * added to *bytes, and with `del` each of them deleted, what is in a
 * folder before the folder. False when something would not go or could not
 * be read; what could go has gone all the same. Nothing is passed over in
 * silence: a folder the walk could not go into, for any reason (it would
 * not open, or there was no memory for one more name of the way), makes
 * the answer false, and its caller says that the app's folder is still
 * there. `top` is closed. */
static inline bool deepwalk(int top, dev_t dev, bool del, unsigned long long *bytes)
{
	struct deepwalk_way way = { NULL, 0, 0 };
	DIR *held[DEEPWALK_OPEN], *d = fdopendir(top);
	/* Deeper than the levels kept open: the folder come back from, which
	 * the scan of its parent starts again up to. Its name is the way's own
	 * (deepwalk_pop), there until the walk next goes into a folder, which
	 * it does only once this one has been met and dealt with. */
	const char *after = NULL;
	size_t depth = 0, i;
	bool ok = true;

	if (!d) {
		close(top);
		return false;
	}
	for (;;) {
		const int cur = dirfd(d);
		struct dirent *e;
		struct stat sb;
		bool down = false;

		while ((e = readdir(d)) != NULL) {
			if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
			if (after) {
				/* What comes before it was dealt with on the way down */
				if (strcmp(e->d_name, after) != 0) continue;
				after = NULL;
				if (fstatat(cur, e->d_name, &sb, AT_SYMLINK_NOFOLLOW) != 0) ok = false;
				else if (del && unlinkat(cur, e->d_name, AT_REMOVEDIR) != 0) ok = false;
				else *bytes += deepwalk_room(&sb);
				continue;
			}
			if (fstatat(cur, e->d_name, &sb, AT_SYMLINK_NOFOLLOW) != 0) {
				ok = false;
				continue;
			}
			if (!S_ISDIR(sb.st_mode)) {
				if (del && unlinkat(cur, e->d_name, 0) != 0) ok = false;
				else *bytes += deepwalk_room(&sb);
				continue;
			}
			if (sb.st_dev != dev) {
				ok = false;
				continue;
			}
			/* An empty folder goes as it is met */
			if (del && unlinkat(cur, e->d_name, AT_REMOVEDIR) == 0) {
				*bytes += deepwalk_room(&sb);
				continue;
			}
			{
				struct stat in, here;
				int sub = openat(cur, e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
				DIR *into;

				if (sub < 0) {
					ok = false;
					continue;
				}
				/* The folder opened is the one looked at, not one put in
				 * its place between the two */
				if (fstat(sub, &in) != 0 || in.st_dev != sb.st_dev || in.st_ino != sb.st_ino ||
				    fstat(cur, &here) != 0 || !(into = fdopendir(sub))) {
					close(sub);
					ok = false;
					continue;
				}
				if (!deepwalk_push(&way, e->d_name, here.st_ino)) {
					closedir(into);
					ok = false;
					continue;
				}
				if (depth < DEEPWALK_OPEN) held[depth] = d;
				else closedir(d);
				d = into;
				depth++;
				down = true;
				break;
			}
		}
		if (down) continue;
		/* The folder come back from is not there by its name any more:
		 * another hand's doing, and nothing more of this one is touched */
		if (after) {
			ok = false;
			after = NULL;
		}
		if (depth == 0) break;
		/* Back up, to the folder this one was gone into from */
		{
			ino_t parent;
			const char *came = deepwalk_pop(&way, &parent);

			depth--;
			if (depth < DEEPWALK_OPEN) {
				/* Still open, its scan where it stopped: at this folder */
				closedir(d);
				d = held[depth];
				if (fstatat(dirfd(d), came, &sb, AT_SYMLINK_NOFOLLOW) != 0) ok = false;
				else if (del && unlinkat(dirfd(d), came, AT_REMOVEDIR) != 0) ok = false;
				else *bytes += deepwalk_room(&sb);
			} else {
				int up = openat(dirfd(d), "..", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
				DIR *back = NULL;

				if (up < 0 || fstat(up, &sb) != 0 || sb.st_dev != dev || sb.st_ino != parent ||
				    !(back = fdopendir(up))) {
					/* Not the folder it came from: the walk ends here */
					if (up >= 0) close(up);
					ok = false;
					break;
				}
				closedir(d);
				d = back;
				after = came;
			}
		}
	}
	closedir(d);
	for (i = 0; i < depth && i < DEEPWALK_OPEN; i++) closedir(held[i]);
	free(way.buf);
	return ok;
}

#endif
