/* SPDX-License-Identifier: GPL-3.0-only */
/* A card as an app with the card permission has it: the three layers
 * src/zyrun.h describes ("A card in the box"), made by mounts. For whoever
 * keeps the cards' stage for a box: zyapp's keeper (tools/zyapp.c), and the
 * check's own stand-in for it (tools/zyrun-probe.c --stage). Linux only, as
 * mounts are; which name is what is src/zyrun.c's, which a computer checks.
 *
 * A folder gets a layer of its own only when it is a folder of the card's
 * own: asked of the name itself, never through a link, so a link at a second
 * card's top (it may be ext4 from another system) that points at the
 * system's files is left a link, which in the box leads nowhere the box
 * does not have. Nothing else writes the card's top while a view is made:
 * the launcher has gone, and the app writes no top.
 *
 * A stage is a tmpfs the system's namespace shares, and a box has it as a
 * slave. A mount keeps the flags it has as it is copied, and a change of
 * its flags afterwards stays in the namespace it is made in. So a layer is
 * never made on the stage and then given its flags: it is made aside, at a
 * folder nothing follows, with every flag it is to have, and bound onto
 * the stage in one step, which is the step the box sees. */
#ifndef ZYCARD_H
#define ZYCARD_H

#include "zyrun.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

/* On every layer: no set-id, no device node, nothing run from it */
#define ZYCARD_FLAGS (MS_NOSUID | MS_NODEV | MS_NOEXEC)

/* The longest sentence one of these fails with */
#define ZYCARD_WHY (PATH_MAX + 64)

static int zycard_fail(char *why, const char *step, const char *what)
{
	int e = errno;

	snprintf(why, ZYCARD_WHY, "%s %s", step, what);
	errno = e;
	return -1;
}

/* dir/name into path, whole or not at all */
static int zycard_path(char path[PATH_MAX], const char *dir, const char *name, char *why)
{
	if (snprintf(path, PATH_MAX, "%s/%s", dir, name) < PATH_MAX) return 0;
	errno = ENAMETOOLONG;
	return zycard_fail(why, "the path of", name);
}

/* The folder at path the app's to write: a mount of its own over itself,
 * with every flag of the layer but read only */
static int zycard_open(const char *path, char *why)
{
	if (mount(path, path, NULL, MS_BIND, NULL) != 0) return zycard_fail(why, "binding", path);
	if (mount(NULL, path, NULL, MS_BIND | MS_REMOUNT | ZYCARD_FLAGS, NULL) != 0)
		return zycard_fail(why, "the flags of", path);
	return 0;
}

/* The folder at path hidden: an empty folder over it that nothing is made in */
static int zycard_hide(const char *path, char *why)
{
	if (mount("zycard", path, "tmpfs", MS_RDONLY | ZYCARD_FLAGS, "size=4k,mode=0555") != 0)
		return zycard_fail(why, "hiding", path);
	return 0;
}

/* A folder at path that is the app's to write, with what a system whose
 * games are programs loads from inside it kept (zyrun_card_runs_in:
 * Saves/openbor). Each such folder is made where it is not there, as the
 * system makes it at its first game, and then bound over itself read only
 * as the top is: a folder that was missing would be the app's to make, and
 * then to fill. Where one cannot be made a real folder (a file or a link
 * has its name) the whole folder stays as the top has it, read only: it is
 * never handed to an app with a way into that place. `name` is the folder's
 * name at the card's top. */
static int zycard_open_but(const char *path, const char *name, char *why)
{
	char in[PATH_MAX];
	const char *folder;
	struct stat st;
	size_t i;
	int r;

	if (zyrun_card_runs_in(name, 0) == NULL) return zycard_open(path, why);
	/* Before anything is opened: a name that is taken by what is no folder */
	for (i = 0; (folder = zyrun_card_runs_in(name, i)) != NULL; i++) {
		if (zycard_path(in, path, folder, why) != 0) return -1;
		if (lstat(in, &st) == 0 && !S_ISDIR(st.st_mode)) return 0;
	}
	if ((r = zycard_open(path, why)) != 0) return r;
	/* Made through the folder's own mount, and that folder covered, before
	 * the view is on any stage: no app sees the folder between the two */
	for (i = 0; (folder = zyrun_card_runs_in(name, i)) != NULL; i++) {
		if (zycard_path(in, path, folder, why) != 0) return -1;
		if ((mkdir(in, 0755) != 0 && errno != EEXIST) || lstat(in, &st) != 0 || !S_ISDIR(st.st_mode) ||
		    mount(in, in, NULL, MS_BIND, NULL) != 0 ||
		    mount(NULL, in, NULL, MS_BIND | MS_REMOUNT | MS_RDONLY | ZYCARD_FLAGS, NULL) != 0) {
			/* It could not be made or covered (a card with no room, one
			 * that went read only): the folder is not the app's to write */
			umount2(path, MNT_DETACH);
			return 0;
		}
	}
	return 0;
}

/* A games root at `root`: each folder in it the app's, but its ports and
 * the folders of the systems whose games are programs */
static int zycard_games(const char *root, char *why)
{
	char path[PATH_MAX];
	struct dirent *e;
	struct stat st;
	DIR *d = opendir(root);
	int r = 0;

	if (!d) return zycard_fail(why, "reading", root);
	while (r == 0 && (e = readdir(d)) != NULL) {
		if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
		if (fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISDIR(st.st_mode)) continue;
		if (zyrun_card_ports(e->d_name) || zyrun_card_runs(e->d_name)) continue;
		if ((r = zycard_path(path, root, e->d_name, why)) == 0) r = zycard_open(path, why);
	}
	closedir(d);
	return r;
}

/* The card whose top is `card`, at the folder `at`, in its three layers.
 * 0, or -1 with errno and the step that failed in why (ZYCARD_WHY bytes):
 * the caller then lets go of everything mounted at `at`, a card half made
 * being no card. */
static int zycard_view(const char *card, const char *at, char *why)
{
	char path[PATH_MAX];
	struct dirent *e;
	struct stat st;
	DIR *d;
	int r = 0;

	/* The top: this one mount of the card, without what is mounted under
	 * it, read only, and no part of anyone's propagation */
	if (mount(card, at, NULL, MS_BIND, NULL) != 0) return zycard_fail(why, "binding", card);
	if (mount(NULL, at, NULL, MS_BIND | MS_REMOUNT | MS_RDONLY | ZYCARD_FLAGS, NULL) != 0)
		return zycard_fail(why, "making read only", at);
	if (mount(NULL, at, NULL, MS_PRIVATE, NULL) != 0) return zycard_fail(why, "making private", at);
	if (!(d = opendir(at))) return zycard_fail(why, "reading", at);
	while (r == 0 && (e = readdir(d)) != NULL) {
		if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
		if (fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISDIR(st.st_mode)) continue;
		if ((r = zycard_path(path, at, e->d_name, why)) != 0) break;
		switch (zyrun_card_top(e->d_name)) {
		case ZYRUN_CARD_HIDDEN: r = zycard_hide(path, why); break;
		case ZYRUN_CARD_KEPT: break;
		case ZYRUN_CARD_GAMES: r = zycard_games(path, why); break;
		case ZYRUN_CARD_OPEN: r = zycard_open_but(path, e->d_name, why); break;
		}
	}
	closedir(d);
	return r;
}

/* The card whose top is `card` onto the stage's folder `on`, whole or not
 * at all: its three layers made at `aside` and bound onto the stage in one
 * step, so a box never has the card's top before the system's folders on
 * it are hidden. What was made aside goes either way, the stage having its
 * own of all of it. */
static int zycard_put(const char *card, const char *aside, const char *on, char *why)
{
	int r = 0, e;

	if (mkdir(aside, 0700) != 0 && errno != EEXIST) return zycard_fail(why, "making", aside);
	if (zycard_view(card, aside, why) != 0) r = -1;
	else if (mount(aside, on, NULL, MS_BIND | MS_REC, NULL) != 0) r = zycard_fail(why, "onto the stage at", on);
	e = errno;
	umount2(aside, MNT_DETACH);
	rmdir(aside);
	errno = e;
	return r;
}

/* The folder `name` of the open folder `dir`, itself and never what a link
 * leads to, as a path mount() takes: the open file's own name in /proc, so
 * no path is walked a second time. The open file, or -1. */
static int zycard_way(const char *dir, const char *name, char way[40], char *why)
{
	const int in = open(dir, O_PATH | O_DIRECTORY | O_CLOEXEC);
	int fd = -1, e;

	if (in < 0) return zycard_fail(why, "opening", dir);
	fd = openat(in, name, O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	e = errno;
	close(in);
	errno = e;
	if (fd < 0) return zycard_fail(why, "opening the folder", name);
	snprintf(way, 40, "/proc/self/fd/%d", fd);
	return fd;
}

/* A folder that came to a card's top after its view was put on the stage
 * (the system made or renamed it for the app: src/carddo.h): its layer on
 * the view, the app's to write. `top` is the card's top as the system has
 * it, `view` the card on the stage. Made aside and bound on in one step, as
 * a whole card is. */
static int zycard_add(const char *top, const char *view, const char *name, const char *aside, char *why)
{
	char from[40], to[40];
	int src, dst, r = 0, e;

	if ((src = zycard_way(top, name, from, why)) < 0) return -1;
	if ((dst = zycard_way(view, name, to, why)) < 0) {
		close(src);
		return -1;
	}
	if (mkdir(aside, 0700) != 0 && errno != EEXIST) r = zycard_fail(why, "making", aside);
	else if (mount(from, aside, NULL, MS_BIND, NULL) != 0) r = zycard_fail(why, "binding", name);
	else if (mount(NULL, aside, NULL, MS_BIND | MS_REMOUNT | ZYCARD_FLAGS, NULL) != 0)
		r = zycard_fail(why, "the flags of", name);
	else if (mount(aside, to, NULL, MS_BIND, NULL) != 0) r = zycard_fail(why, "onto the stage:", name);
	e = errno;
	umount2(aside, MNT_DETACH);
	rmdir(aside);
	close(src);
	close(dst);
	errno = e;
	return r;
}

/* The layer of the folder `name` taken off a card's view on the stage,
 * before the folder is renamed or removed: the kernel renames no folder
 * something is mounted on where it is asked. Lazily, since the app may
 * hold a file of it open. 0 too for a folder that has no layer. */
static int zycard_drop(const char *view, const char *name, char *why)
{
	char way[40];
	const int fd = zycard_way(view, name, way, why);
	int r = 0;

	if (fd < 0) return -1;
	/* The open file is the layer's own top where there is one; where
	 * there is none it is a folder of the view's top, which umount2 says
	 * is no mount (EINVAL) */
	if (umount2(way, MNT_DETACH) != 0 && errno != EINVAL) r = zycard_fail(why, "taking off the layer of", name);
	close(fd);
	return r;
}

#endif
