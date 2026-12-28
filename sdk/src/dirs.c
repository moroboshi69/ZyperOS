/* SPDX-License-Identifier: MIT */
/* An app's folders, its saves and what it is allowed.
 *
 * On a handheld the system starts every app in a box and says where its
 * folders are: ZY_APP_DIR (the pack, read only), ZY_DATA_DIR (its own),
 * ZY_CACHE_DIR (its cache). What it has of the card is under /media: the
 * folder its manifest names at /media/<Folder>; for an app with the card
 * permission the whole card at /media/Card, and the second card at
 * /media/Card 2 while it is in, both on the stage the system keeps for the
 * app at /media/.cards; and each folder the player picked for it, by its
 * name, which ZY_PICKED lists with a "/" between them. ZY_ALLOWED lists
 * what the player allowed it, words with spaces between them. ZY_MEDIA_DIR
 * names another folder than /media, for a check.
 *
 * On a computer none of that is set, and the folders are beside the
 * program: the program's own folder is the pack; .zyper/data and
 * .zyper/cache in it are its own folder and its cache, under a name no
 * pack's file has, since a pack's own read-only files are often in a data/
 * folder beside the program; and media/<Folder> is the one card folder a
 * manifest names. An app that asks for the whole card has a stand-in for
 * it, .zyper/card, and for the second card .zyper/card2, where that folder
 * is there or the env ZY_CARD2 says `in` or `out` (which is how the card
 * starts; a script's `card2 in` and `card2 out` move it). Each is made as
 * it is asked for. Where whoever starts the app on a computer says its
 * folders (`zyper run`), ZY_CARDS_DIR names the folder the stand-in's
 * `card` and `card2` are in.
 *
 * ZY_CARD_ROOM, `total,free` in bytes, is what zy_card_room says of a card
 * that is there, for a check that needs a card of a size.
 *
 * The stand-in wears the box's rules, as far as a computer has them. The
 * box gives a card in layers (the system's src/zyrun.h): its top read only,
 * the system's own folders empty and read only, the folders the system
 * runs programs from read and never written, a games root read only at its
 * own top and in its ports. A computer has no layers; it has modes. So
 * while the app is open the stand-in's top, each kept folder with what is
 * in it, a games root's own top and its ports have no write bit, and each
 * of the system's own names is there as an empty folder without one: a
 * write where the box refuses one fails here too, with EACCES where the box
 * says EROFS, and an app's own check sees the kept lines with no chmod of
 * its own. What the library changes there for the app (card.c) it changes
 * with the write bit given back for that. As the app closes every write
 * bit is given back, so the folder is cleared and filled as any folder is;
 * an app that was killed leaves the modes, which the next start sets right
 * and `chmod -R u+w` takes away. A root user's writes are refused by no
 * mode: the stand-in holds nothing against one. */
#include "internal.h"

#include <SDL.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#define NAME_MAX_BYTES 64

/* The box's names for the two cards under /media, and for the stage they
 * are on (the system's src/zyrun.h: ZYRUN_CARD, ZYRUN_CARD2, ZYRUN_STAGE) */
#define CARD_NAME  "Card"
#define CARD2_NAME "Card 2"
#define STAGE_NAME ".cards"

/* `a` and `b` as one path, with one "/" between them and none at the end;
 * `a` alone, with none at its end, for an empty `b` */
static char *join(const char *a, const char *b)
{
	size_t na = strlen(a), nb = strlen(b);
	char *c;

	while (na > 1 && a[na - 1] == '/') na--;
	while (nb > 1 && b[nb - 1] == '/') nb--;
	c = malloc(na + 1 + nb + 1);
	if (!c) return NULL;
	memcpy(c, a, na);
	if (nb) {
		c[na++] = '/';
		memcpy(c + na, b, nb);
	}
	c[na + nb] = '\0';
	return c;
}

static bool is_folder(const char *path)
{
	struct stat st;

	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* A line of the manifest in `app_dir` that starts with `key` (its word and
 * the space after it): what follows it into `out`, or with no `out` only
 * whether there is one; false for none, or one that does not fit */
static bool manifest_line(const char *app_dir, const char *key, char *out, size_t room)
{
	char *path = join(app_dir, "zyper.manifest"), line[300];
	const size_t k = strlen(key);
	bool got = false;
	FILE *in;

	if (!path) return false;
	in = fopen(path, "r");
	free(path);
	if (!in) return false;
	while (!got && fgets(line, sizeof line, in)) {
		size_t n = strlen(line);

		while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = '\0';
		if (strncmp(line, key, k) != 0) continue;
		if (out && strlen(line + k) >= room) break;
		if (out) memcpy(out, line + k, strlen(line + k) + 1);
		got = true;
	}
	fclose(in);
	return got;
}

/* The card folder the manifest in `app_dir` names (its `folder` line), into
 * `out`; false for none. One name: the system holds it to more when it
 * installs the pack, and here it only must not lead out of /media. */
static bool manifest_folder(const char *app_dir, char *out, size_t room)
{
	return manifest_line(app_dir, "folder ", out, room) && out[0] && !strchr(out, '/') &&
	       strcmp(out, ".") != 0 && strcmp(out, "..") != 0;
}

/* Whether a path's file and another's are on one filesystem; false where
 * either is not there */
static bool same_filesystem(const char *a, const char *b)
{
	struct stat sa, sb;

	return stat(a, &sa) == 0 && stat(b, &sb) == 0 && sa.st_dev == sb.st_dev;
}

/* The second card is in: its folder is there, and not the stage's own. In
 * the stand-in it is in while whoever drives the app says so. */
static bool card2_now(const struct zy_dirs *d)
{
	if (d->standin) return d->card2_in && d->path[ZY_DIR_CARD2] && is_folder(d->path[ZY_DIR_CARD2]);
	return d->path[ZY_DIR_CARD2] && d->stage && is_folder(d->path[ZY_DIR_CARD2]) &&
	       !same_filesystem(d->path[ZY_DIR_CARD2], d->stage);
}

/* ZY_CARD_ROOM: two whole numbers of bytes with a comma between them */
static void room_open(struct zy_dirs *d)
{
	const char *env = getenv("ZY_CARD_ROOM");
	char *end;

	if (!env || !*env) return;
	d->room_total = strtoull(env, &end, 10);
	if (end != env && *end == ',' && end[1] >= '0' && end[1] <= '9') {
		d->room_free = strtoull(end + 1, &end, 10);
		if (!*end && d->room_free <= d->room_total) {
			d->room_said = true;
			return;
		}
	}
	fprintf(stderr, "libzyper: ZY_CARD_ROOM is TOTAL,FREE in bytes; \"%s\" is not, and is not taken\n", env);
}

/* The folders the player picked, as the system lists them: names with a
 * "/" between them, each under `media` */
static void picked_open(struct zy_dirs *d, const char *media)
{
	const char *list = getenv("ZY_PICKED"), *at = list;

	while (at && *at && d->npicked < ZY__PICKED) {
		const size_t n = strcspn(at, "/");
		char name[NAME_MAX_BYTES + 1], *path;

		if (n > 0 && n <= NAME_MAX_BYTES && !(n == 1 && at[0] == '.') && !(n == 2 && at[0] == '.' && at[1] == '.')) {
			memcpy(name, at, n);
			name[n] = '\0';
			path = join(media, name);
			if (path && is_folder(path)) d->picked[d->npicked++] = path;
			else free(path);
		}
		at += n;
		if (*at == '/') at++;
	}
}

/* The write bit of `path` and, `deep` folders further in, of what is in
 * it: taken, or given back. Never through a link. */
static void write_bit(const char *path, bool on, int deep)
{
	struct stat st;
	struct dirent *e;
	DIR *list;

	if (lstat(path, &st) != 0 || (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode))) return;
	/* A folder is opened to be walked before it loses the bit and after
	 * it has it back, so its own entries can be reached either way */
	if (on) chmod(path, (st.st_mode & 07777) | S_IWUSR);
	if (S_ISDIR(st.st_mode) && deep > 0 && (list = opendir(path)) != NULL) {
		while ((e = readdir(list)) != NULL) {
			char *child;

			if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
			if (!(child = join(path, e->d_name))) continue;
			write_bit(child, on, deep - 1);
			free(child);
		}
		closedir(list);
	}
	if (!on) chmod(path, st.st_mode & 07777 & ~(mode_t)(S_IWUSR | S_IWGRP | S_IWOTH));
}

/* A loose file where the box has only folders of the app's: it is as
 * the place it lies in is, read only */
static bool is_loose_file(const char *path)
{
	struct stat st;

	return lstat(path, &st) == 0 && S_ISREG(st.st_mode);
}

/* How far into a kept folder the modes go: Bios has one folder in it
 * (dc, neocd), a port its own tree */
#define KEPT_DEEP 8

/* One card's modes by the box's rules, or every write bit back */
static void card_modes(zy_app *app, const char *top, bool lock)
{
	struct dirent *e, *g;
	DIR *list, *games;

	if (!top) return;
	write_bit(top, true, 0);
	if ((list = opendir(top)) != NULL) {
		while ((e = readdir(list)) != NULL) {
			char *path;

			if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
			if (!(path = join(top, e->d_name))) continue;
			switch (zy_card_top_kind(app, e->d_name)) {
			case ZY_TOP_HIDDEN:
				write_bit(path, !lock, 0);
				break;
			case ZY_TOP_KEPT:
				write_bit(path, !lock, KEPT_DEEP);
				break;
			case ZY_TOP_GAMES:
				/* Read only at its own top; each folder in it the
				 * app's, but its ports and the folders of the systems
				 * whose games are programs */
				write_bit(path, true, 0);
				if ((games = opendir(path)) != NULL) {
					while ((g = readdir(games)) != NULL) {
						char *in;

						if (g->d_name[0] == '.' || !(in = join(path, g->d_name))) continue;
						if (zy__card_ports(g->d_name) || zy__card_runs(g->d_name)) write_bit(in, !lock, KEPT_DEEP);
						else write_bit(in, is_loose_file(in) ? !lock : true, 0);
						free(in);
					}
					closedir(games);
				}
				write_bit(path, !lock, 0);
				break;
			default:
				write_bit(path, is_loose_file(path) ? !lock : true, 0);
				/* ...but what a system whose games are programs loads
				 * from inside it (Saves/openbor) */
				{
					const char *folder;
					int k;

					for (k = 0; (folder = zy__card_runs_in(e->d_name, k)) != NULL; k++) {
						char *in = join(path, folder);

						if (in) write_bit(in, !lock, KEPT_DEEP);
						free(in);
					}
				}
			}
			free(path);
		}
		closedir(list);
	}
	write_bit(top, !lock, 0);
}

void zy__standin_modes(zy_app *app)
{
	const struct zy_dirs *d = &app->dirs;

	if (!d->standin) return;
	card_modes(app, d->path[ZY_DIR_CARD], true);
	card_modes(app, d->path[ZY_DIR_CARD2], true);
}

void zy__standin_free(zy_app *app)
{
	const struct zy_dirs *d = &app->dirs;

	if (!d->standin) return;
	card_modes(app, d->path[ZY_DIR_CARD], false);
	card_modes(app, d->path[ZY_DIR_CARD2], false);
}

/* The system's own names at the stand-in's top, each an empty folder, as
 * the box gives them to an app: there, and nothing in them */
static void standin_own(zy_app *app, const char *top)
{
	const char *name;
	int i;

	(void)app;
	for (i = 0; (name = zy__card_hidden(i)) != NULL; i++) {
		char *path = join(top, name);
		struct dirent *e;
		bool empty = true;
		DIR *list;

		if (!path) continue;
		mkdir(path, 0755);
		if ((list = opendir(path)) != NULL) {
			while ((e = readdir(list)) != NULL)
				if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0) empty = false;
			closedir(list);
		}
		if (!empty)
			fprintf(stderr, "libzyper: the stand-in's %s has something in it: on a handheld an app is given that folder empty\n", path);
		free(path);
	}
}

/* A computer's stand-in for the cards, in the folder `in`: `card` is the
 * card, made, and `card2` the second card, where that folder is there or
 * ZY_CARD2 says how it starts (in or out), which makes it */
static void standin_open(zy_app *app, const char *in)
{
	struct zy_dirs *d = &app->dirs;
	const char *said = getenv("ZY_CARD2");

	d->standin = d->whole = true;
	d->path[ZY_DIR_CARD] = join(in, "card");
	if (d->path[ZY_DIR_CARD]) mkdir(d->path[ZY_DIR_CARD], 0755);
	/* What a run that was killed left read only is the library's again */
	zy__standin_free(app);
	if (d->path[ZY_DIR_CARD]) standin_own(app, d->path[ZY_DIR_CARD]);
	d->path[ZY_DIR_CARD2] = join(in, "card2");
	d->card2_in = true;
	if (said && (strcmp(said, "in") == 0 || strcmp(said, "out") == 0)) {
		if (d->path[ZY_DIR_CARD2]) mkdir(d->path[ZY_DIR_CARD2], 0755);
		d->card2_in = strcmp(said, "in") == 0;
	} else if (said && *said) {
		fprintf(stderr, "libzyper: ZY_CARD2 is in or out; \"%s\" is neither, and is not taken\n", said);
	}
	/* No such folder: a computer with one card */
	if (!d->path[ZY_DIR_CARD2] || !is_folder(d->path[ZY_DIR_CARD2])) {
		free(d->path[ZY_DIR_CARD2]);
		d->path[ZY_DIR_CARD2] = NULL;
		d->card2_in = false;
	}
	zy__standin_modes(app);
}

bool zy__dirs_open(zy_app *app)
{
	const char *env_app = getenv("ZY_APP_DIR"), *env;
	struct zy_dirs *d = &app->dirs;
	char folder[128];

	memset(d, 0, sizeof *d);
	room_open(d);
	if (env_app && *env_app) {
		/* In the box: each folder is where the system says, or not there */
		const char *media = (env = getenv("ZY_MEDIA_DIR")) && *env ? env : "/media";
		char *card = join(media, CARD_NAME);

		d->path[ZY_DIR_APP] = join(env_app, "");
		if ((env = getenv("ZY_DATA_DIR")) && *env) d->path[ZY_DIR_DATA] = join(env, "");
		if ((env = getenv("ZY_CACHE_DIR")) && *env) d->path[ZY_DIR_CACHE] = join(env, "");
		if (zy_allowed(app, "card") && card && is_folder(card)) {
			/* The whole card, and a place for the second one where the box
			 * has its stage */
			char *card2 = join(media, CARD2_NAME), *stage = join(media, STAGE_NAME);
			struct stat st;

			d->path[ZY_DIR_CARD] = card;
			d->whole = true;
			card = NULL;
			/* A handheld with a second slot has the second card's name
			 * in its box, whether a card is in or not */
			if (card2 && stage && is_folder(stage) && lstat(card2, &st) == 0) {
				d->path[ZY_DIR_CARD2] = card2;
				d->stage = stage;
				d->card2_in = card2_now(d);
			} else {
				free(card2);
				free(stage);
			}
		} else if (zy_allowed(app, "card") && (env = getenv("ZY_CARDS_DIR")) && *env && !zy__on_handheld()) {
			/* A computer, and whoever started the app says where its
			 * stand-in for the cards is (`zyper run`: the app's build
			 * folder, where its own folder and its cache are) */
			standin_open(app, env);
		} else if (manifest_folder(env_app, folder, sizeof folder)) {
			char *named = join(media, folder);

			if (named && is_folder(named)) d->path[ZY_DIR_CARD] = named;
			else free(named);
		}
		free(card);
		picked_open(d, media);
		return d->path[ZY_DIR_APP] != NULL;
	}
	{
		/* On a computer: beside the program */
		char *base = SDL_GetBasePath();
		const char *here = base ? base : ".";
		char *own = join(here, ".zyper"), *media = join(here, "media");

		d->path[ZY_DIR_APP] = join(here, "");
		/* Made on the first run and there on every other; where one
		 * cannot be made, the first save into it says so */
		if (own) {
			mkdir(own, 0755);
			d->path[ZY_DIR_DATA] = join(own, "data");
			d->path[ZY_DIR_CACHE] = join(own, "cache");
			if (d->path[ZY_DIR_DATA]) mkdir(d->path[ZY_DIR_DATA], 0755);
			if (d->path[ZY_DIR_CACHE]) mkdir(d->path[ZY_DIR_CACHE], 0755);
		}
		/* The whole card for an app whose manifest asks for it, a
		 * computer having no player to say yes: its stand-in, and the
		 * second card's where there is to be one. Else its one folder. */
		if (own && manifest_line(here, "asks card ", NULL, 0)) {
			standin_open(app, own);
		} else if (manifest_folder(here, folder, sizeof folder) && media) {
			mkdir(media, 0755);
			d->path[ZY_DIR_CARD] = join(media, folder);
			if (d->path[ZY_DIR_CARD]) mkdir(d->path[ZY_DIR_CARD], 0755);
		}
		free(own);
		free(media);
		SDL_free(base);
	}
	return d->path[ZY_DIR_APP] != NULL;
}

void zy__dirs_close(zy_app *app)
{
	struct zy_dirs *d = &app->dirs;
	int i;

	/* The stand-in is a folder like any other once the app is closed */
	zy__standin_free(app);
	free(d->art);
	for (i = 0; i < ZY__DIRS; i++) free(d->path[i]);
	for (i = 0; i < d->npicked; i++) free(d->picked[i]);
	free(d->stage);
	memset(d, 0, sizeof *d);
}

bool zy__dirs_tick(zy_app *app)
{
	struct zy_dirs *d = &app->dirs;
	const Uint32 now = zy__ms(app);
	bool in;

	/* The stand-in's card moves only when a script says so (zy__dirs_card2) */
	if (d->standin) return false;
	if (!d->path[ZY_DIR_CARD2] || (Uint32)(now - d->card2_ms) < ZY__CARD2_MS) return false;
	d->card2_ms = now;
	in = card2_now(d);
	if (in == d->card2_in) return false;
	d->card2_in = in;
	return true;
}

bool zy__dirs_card2(zy_app *app, bool in)
{
	struct zy_dirs *d = &app->dirs;

	if (!d->standin || !d->path[ZY_DIR_CARD2] || d->card2_in == in) return false;
	d->card2_in = in;
	return true;
}

const char *zy_dir(zy_app *app, zy_dir_id dir)
{
	if (!app || dir < ZY_DIR_APP || dir > ZY_DIR_CARD2) return NULL;
	/* The second card's place is the card only while it is in */
	if (dir == ZY_DIR_CARD2 && !app->dirs.card2_in) return NULL;
	return app->dirs.path[dir];
}

bool zy_card_room(zy_app *app, zy_dir_id which, unsigned long long *total, unsigned long long *free_bytes)
{
	const char *path = which == ZY_DIR_CARD || which == ZY_DIR_CARD2 ? zy_dir(app, which) : NULL;
	struct statvfs v;

	if (total) *total = 0;
	if (free_bytes) *free_bytes = 0;
	/* Looked at now, not at the last ZY_EV_CARD: a card that just left is
	 * not asked for the stage's room */
	if (!path || (which == ZY_DIR_CARD2 && !card2_now(&app->dirs))) return false;
	if (app->dirs.room_said) {
		if (total) *total = app->dirs.room_total;
		if (free_bytes) *free_bytes = app->dirs.room_free;
		return true;
	}
	if (statvfs(path, &v) != 0 || !v.f_blocks) return false;
	if (total) *total = (unsigned long long)v.f_blocks * v.f_frsize;
	if (free_bytes) *free_bytes = (unsigned long long)v.f_bavail * v.f_frsize;
	return true;
}

const char *zy_picked(zy_app *app, int i)
{
	return app && i >= 0 && i < app->dirs.npicked ? app->dirs.picked[i] : NULL;
}

bool zy__app_file(zy_app *app, const char *file, char *path, size_t room, const char *what)
{
	const char *part = file;
	int n;

	if (!file || !*file) {
		zy__refuse("%s: no file named", what);
		return false;
	}
	/* No step up out of where it starts */
	while (part) {
		const size_t len = strcspn(part, "/");

		if (len == 2 && part[0] == '.' && part[1] == '.') {
			zy__refuse("%s: \"%s\" has a \"..\" in it", what, file);
			return false;
		}
		part = part[len] ? part + len + 1 : NULL;
	}
	if (file[0] == '/') n = snprintf(path, room, "%s", file);
	else n = snprintf(path, room, "%s/%s", app->dirs.path[ZY_DIR_APP] ? app->dirs.path[ZY_DIR_APP] : ".", file);
	if (n < 0 || (size_t)n >= room) {
		zy__refuse("%s: the path of \"%s\" is too long", what, file);
		return false;
	}
	return true;
}

/* One plain file name, as zyper.h says */
static bool name_ok(const char *name)
{
	const size_t n = name ? strlen(name) : 0;
	size_t i;

	if (!n || n > NAME_MAX_BYTES || name[0] == '.') return false;
	for (i = 0; i < n; i++) {
		const char c = name[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
		      c == '.' || c == '-' || c == '_'))
			return false;
	}
	return n < 5 || strcmp(name + n - 5, ".part") != 0;
}

/* The app's own folder for `name`, or NULL with zy_error set */
static const char *data_for(zy_app *app, const char *name, const char *doing)
{
	if (!app) return NULL;
	if (!name_ok(name)) {
		zy__refuse("%s: \"%s\" is not a plain file name", doing, name ? name : "");
		return NULL;
	}
	if (!app->dirs.path[ZY_DIR_DATA]) {
		zy__fail("%s: the app has no folder of its own (ZY_DATA_DIR is not set)", doing);
		return NULL;
	}
	return app->dirs.path[ZY_DIR_DATA];
}

static bool write_all(int fd, const unsigned char *p, size_t n)
{
	while (n) {
		const ssize_t w = write(fd, p, n);

		if (w < 0 && errno == EINTR) continue;
		if (w <= 0) return false;
		p += w;
		n -= (size_t)w;
	}
	return true;
}

/* A part left by an earlier save, before this one writes its own. A power
 * cut in the middle of a rename can leave the part's name and the file's
 * name on the SAME bytes of a FAT or exFAT card. Removing either name, or
 * writing over it, frees the bytes under the other and the card then turns
 * read only. Renaming frees nothing. So a part that may be the file's twin
 * (the file's size and time, or the file is empty: a card check gives the
 * bytes to one name and empties the other) is renamed to a hidden name and
 * never touched again; the card's own check separates the two. The name is
 * the system's for such a file (src/leftover.h, the same rule): it names
 * the FILE the bytes belong to, .<name>.zyperos-kept, then a number from 2
 * on after it, so that zy_load can give an emptied file its bytes. False
 * where it could not be moved: nothing may be written then. */
#define KEPT ".zyperos-kept"
/* The last number a kept name has, as the system's (LEFTOVER_KEPT_MAX) */
#define KEPT_MOST 9999

/* The nth such name of `name` in `dir`, into `out` */
static void kept_path(char *out, size_t cap, const char *dir, const char *name, int nth)
{
	char num[12] = "";

	if (nth > 1) snprintf(num, sizeof num, "%d", nth);
	snprintf(out, cap, "%s/.%s" KEPT "%s", dir, name, num);
}

static bool spare_part(const char *dir, const char *name, const char *part, const char *final)
{
	struct stat sp, sf;
	char *aside;
	size_t cap;
	bool ok = false;
	int i;

	if (lstat(part, &sp) != 0) return errno == ENOENT;
	/* No bytes of its own, so none to free */
	if (!S_ISREG(sp.st_mode) || !sp.st_size) return true;
	if (lstat(final, &sf) != 0) return errno == ENOENT;
	if (sf.st_size && (sp.st_size != sf.st_size || sp.st_mtime != sf.st_mtime)) return true;
	cap = strlen(dir) + strlen(name) + 40;
	if (!(aside = malloc(cap))) return false;
	errno = EEXIST;
	for (i = 1; i <= KEPT_MOST; i++) {
		kept_path(aside, cap, dir, name, i);
		if (lstat(aside, &sf) == 0) {
			errno = EEXIST;
			continue;
		}
		if (errno == ENOENT) ok = rename(part, aside) == 0;
		break;
	}
	free(aside);
	return ok;
}

bool zy_save(zy_app *app, const char *name, const void *bytes, size_t n)
{
	const char *dir = data_for(app, name, "zy_save");
	char *final, *part;
	bool ok = false;
	int fd, dfd, e;

	if (!dir) return false;
	if (!bytes && n) {
		zy__fail("zy_save: no bytes");
		return false;
	}
	final = join(dir, name);
	part = final ? malloc(strlen(final) + 8) : NULL;
	if (!part) {
		free(final);
		zy__fail("zy_save: no memory");
		return false;
	}
	snprintf(part, strlen(final) + 8, "%s.part", final);
	if (!spare_part(dir, name, part, final)) {
		zy__fail("zy_save: %s was not written (a part of an earlier save could not be moved aside: %s)", name, strerror(errno));
		free(part);
		free(final);
		return false;
	}
	/* The new bytes go beside the file, under a name no save can have, and
	 * take the file's name only once every one of them is on the card: the
	 * file is the old bytes until that rename and the new ones after it */
	fd = open(part, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (fd >= 0) {
		ok = write_all(fd, bytes, n) && fsync(fd) == 0;
		e = errno;
		if (ok && rename(part, final) != 0) {
			ok = false;
			e = errno;
		} else if (ok && fsync(fd) != 0) {
			/* The file itself once more, at its new name. On a FAT card a
			 * rename does not put the file's place and size under the new
			 * name by itself: they reach the card with the file, not with
			 * its folder. Without this a cut after the folder's write
			 * leaves the name with no bytes, old or new. */
			ok = false;
			e = errno;
			part[0] = '\0';
		} else if (ok) {
			part[0] = '\0';
		}
		if (close(fd) != 0 && ok) {
			ok = false;
			e = errno;
		}
		if (ok) {
			/* The rename itself is on the card once its folder is. Where
			 * that fails the file is whole and new, and only whether the
			 * card has its name yet is not known: said as a failure */
			dfd = open(dir, O_RDONLY | O_CLOEXEC);
			if (dfd < 0 || fsync(dfd) != 0) {
				ok = false;
				e = errno;
			}
			if (dfd >= 0) close(dfd);
		} else if (part[0]) {
			/* Not renamed: the part goes, and the file is its old bytes */
			unlink(part);
		}
		errno = e;
	}
	if (!ok) zy__fail("zy_save: %s was not written (%s)", name, strerror(errno));
	free(part);
	free(final);
	return ok;
}

/* The file to read for `name`: `name` itself, or, where that is a plain
 * file of 0 bytes, the first of its kept names that has bytes, and after
 * them its part (a card check gives two names' bytes to one of them and
 * empties the other, and the bytes of a save may be under either of
 * those). Its descriptor with *st filled, and `from` the name it has in
 * the folder where that is not `name` (else ""). -1 with errno. */
static int load_open(const char *dir, const char *name, struct stat *st, char *from, size_t cap)
{
	const size_t room = strlen(dir) + strlen(name) + 32;
	char *path = malloc(room);
	struct stat other;
	int fd, i, ofd;
	bool last;

	from[0] = '\0';
	if (!path) {
		errno = ENOMEM;
		return -1;
	}
	snprintf(path, room, "%s/%s", dir, name);
	fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	if (fd < 0 || fstat(fd, st) != 0 || !S_ISREG(st->st_mode) || st->st_size) {
		free(path);
		return fd;
	}
	/* The kept names from the first to the first number that is not there,
	 * and after them the part */
	for (i = 1, last = false; !last; i++) {
		if (i <= KEPT_MOST) kept_path(path, room, dir, name, i);
		ofd = i <= KEPT_MOST ? open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW) : -1;
		if (ofd < 0 && (i > KEPT_MOST || errno == ENOENT)) {
			last = true;
			snprintf(path, room, "%s/%s.part", dir, name);
			ofd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
		}
		if (ofd < 0) continue;
		if (fstat(ofd, &other) == 0 && S_ISREG(other.st_mode) && other.st_size) {
			close(fd);
			*st = other;
			snprintf(from, cap, "%s", strrchr(path, '/') + 1);
			free(path);
			return ofd;
		}
		close(ofd);
	}
	free(path);
	return fd;
}

bool zy_load(zy_app *app, const char *name, void *bytes, size_t room, size_t *n)
{
	const char *dir = data_for(app, name, "zy_load");
	unsigned char *to = bytes;
	char from[96];
	struct stat st;
	size_t got = 0;
	bool ok = false;
	int fd;

	if (n) *n = 0;
	if (!dir) return false;
	/* "No such file" and "there, but it did not read" are both false with
	 * 0: zy_error tells them apart, empty for the first */
	zy__fail_clear();
	fd = load_open(dir, name, &st, from, sizeof from);
	if (fd < 0) {
		if (errno != ENOENT) zy__fail("zy_load: %s is there and did not open (%s)", name, strerror(errno));
		return false;
	}
	if (!S_ISREG(st.st_mode)) {
		zy__fail("zy_load: %s is there and is no plain file", name);
	} else {
		const size_t size = (size_t)st.st_size;

		if (size > room || (size && !to)) {
			if (n) *n = size;
		} else {
			ok = true;
			while (got < size) {
				const ssize_t r = read(fd, to + got, size - got);

				if (r < 0 && errno == EINTR) continue;
				if (r <= 0) {
					zy__fail("zy_load: %s did not read (%s)", name, r < 0 ? strerror(errno) : "it ends before its size");
					ok = false;
					break;
				}
				got += (size_t)r;
			}
			if (ok && n) *n = got;
			/* True, and said all the same: these are not the bytes of a
			 * save that ended well, so the app looks at them twice */
			if (ok && from[0]) zy__fail("zy_load: %s was empty, and these bytes are its kept ones (%s)", name, from);
		}
	}
	close(fd);
	return ok;
}

bool zy_allowed(zy_app *app, const char *what)
{
	const char *list = getenv("ZY_ALLOWED"), *at;
	const size_t n = what ? strlen(what) : 0;

	if (!app || !n || !list || strchr(what, ' ')) return false;
	for (at = list; (at = strstr(at, what)); at += n)
		if ((at == list || at[-1] == ' ') && (at[n] == ' ' || !at[n])) return true;
	return false;
}

bool zy_can_pick(zy_app *app)
{
	const char *picker = getenv("ZY_PICKER");

	/* Whoever started the app says so, and takes the request from the
	 * app's own folder as it ends */
	return app && picker && strcmp(picker, "1") == 0 && getenv("ZY_APP_DIR") && app->dirs.path[ZY_DIR_DATA];
}

bool zy_pick_folder(zy_app *app)
{
	const char *dir = app ? app->dirs.path[ZY_DIR_DATA] : NULL;
	char *file;
	int fd;

	if (!app) return false;
	if (!zy_can_pick(app)) {
		zy__refuse("zy_pick_folder: nothing here shows the system's folder picker");
		return false;
	}
	/* What tells the system this end is a request and not the app's own:
	 * a file under a name no save has (a save's first character is never
	 * a dot), which it takes away as it reads it */
	file = join(dir, ZY__PICK_FILE);
	fd = file ? open(file, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644) : -1;
	free(file);
	if (fd < 0 || fsync(fd) != 0) {
		zy__fail("zy_pick_folder: the request was not written (%s)", strerror(errno));
		if (fd >= 0) close(fd);
		return false;
	}
	close(fd);
	zy_close(app);
	exit(ZY__PICK_STATUS);
}
