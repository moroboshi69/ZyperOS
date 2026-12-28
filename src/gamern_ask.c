/* SPDX-License-Identifier: GPL-3.0-only */
#include "gamern_ask.h"

#include "card2io.h"
#include "collect.h"
#include "db.h"
#include "favorites.h"
#include "monoclock.h"
#include "sheet.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

void gr_do(const gr_plan *p, const char *tag, gr_done *d, int *rows, int *colls)
{
	*rows = *colls = 0;
	gr_plan_run(p, d);
	if (!d->game_moved) return;
	*rows = gr_follow(p->folder, tag, p->file, p->name, p->new_file, p->new_name, p->shared);
	*colls = coll_follow(p->folder, p->file, p->new_file);
}

/* Whether the .playing record is this game's: its system's tag and its file */
static bool playing_is(const char *path, const char *tag, const char *file)
{
	char t[64] = "", f[LIB_PATH + 2] = "";
	FILE *r = path ? fopen(path, "r") : NULL;

	if (!r) return false;
	if (fgets(t, sizeof t, r)) t[strcspn(t, "\r\n")] = '\0';
	if (fgets(f, sizeof f, r)) f[strcspn(f, "\r\n")] = '\0';
	fclose(r);
	return !strcmp(t, tag) && !strcmp(f, file);
}

/* Whether the first `len` bytes of `from` name `path`: as written, or in other
 * capitals where the card holds one file by both. FAT and exFAT take any, the
 * page sends the card's spelling and a system's folder is systems.cfg's */
static bool same_path(const char *path, const char *from, size_t len)
{
	char at[GD_PATH];
	struct stat a, b;

	if (len >= sizeof at || strncasecmp(path, from, len) || path[len]) return false;
	if (!strncmp(path, from, len)) return true;
	memcpy(at, from, len);
	at[len] = '\0';
	return !card2io_stat(path, &a) && !card2io_stat(at, &b) && a.st_dev == b.st_dev &&
	       a.st_ino == b.st_ino;
}

/* Whether `from` is `root`/`folder`/ and the first `len` of `file` */
static bool is_at(const char *from, const char *root, const char *folder, const char *file, int len)
{
	char path[GD_PATH];
	int w = snprintf(path, sizeof path, "%s/%s/%.*s", root, folder, len, file);

	return w > 0 && (size_t)w < sizeof path && strlen(from) == (size_t)w &&
	       same_path(path, from, (size_t)w);
}

/* The new name without the old one's extension, which it has to keep. False
 * with another */
static bool typed_of(const char *file, const char *to, char *out, size_t n)
{
	const char *base = strrchr(file, '/'), *dot;
	size_t l = strlen(to), x;

	base = base ? base + 1 : file;
	dot = strrchr(base, '.');
	if (!dot || dot == base) return snprintf(out, n, "%s", to) < (int)n;
	x = strlen(dot);             /* the dot with it */
	if (l <= x || strcasecmp(to + l - x, dot)) return false;
	return snprintf(out, n, "%.*s", (int)(l - x), to) < (int)n;
}

static void free_games(game_list *l, int n)
{
	for (int i = 0; i < 2 * n; i++) lib_free(&l[i]);
	free(l);
}

/* One folder's games into `l`, none for a folder that is not there. False when
 * it could not be read whole */
static bool scan(const char *root, const char *folder, const char *exts, game_list *l)
{
	lib_scan_listing(root, folder, exts, l);
	return !lib_read_fault(l->err) && l->err != ENOMEM;
}

/* The folder list `list` reads (two to an entry: the system card's, then the
 * second card's), or NULL for none */
static const char *folder_of(const gr_system *sys, int list)
{
	const gr_system *e = &sys[list / 2];
	const char *f = list & 1 ? e->folder2 : e->folder ? e->folder : e->s->folder;

	return f && *f ? f : NULL;
}

/* Every system's games on each card: list 2i the system card's, 2i+1 the
 * second card's. NULL when any could not be read: then nothing is renamed */
static game_list *read_games(const gr_places *at, const gr_system *sys, int n)
{
	game_list *l = calloc((size_t)n * 2, sizeof *l);
	bool ok = l != NULL;

	for (int i = 0; ok && i < n; i++) {
		const system_cfg *s = sys[i].s;
		const char *one = folder_of(sys, 2 * i), *two = folder_of(sys, 2 * i + 1);

		if (one) ok = scan(at->roms, one, s->exts, &l[2 * i]);
		if (!ok || !at->roms2 || !two) continue;
		ok = scan(at->roms2, two, s->exts, &l[2 * i + 1]);
		for (int k = 0; k < l[2 * i + 1].count; k++) l[2 * i + 1].items[k].card = 1;
	}
	if (!ok && l) { free_games(l, n); l = NULL; }
	return l;
}


/* The game `from` is: the list and the entry, and whether `from` is the folder
 * that is the game rather than its file. NULL for no game */
static const game_entry *game_at(const gr_places *at, const gr_system *sys, int n,
                                 const game_list *l, const char *from, int *list,
                                 bool *folder_of_game, bool *in_folder)
{
	for (int i = 0; i < 2 * n; i++) {
		for (int k = 0; k < l[i].count; k++) {
			const game_entry *e = &l[i].items[k];
			const char *root = i & 1 ? at->roms2 : at->roms, *folder = folder_of(sys, i);
			/* past the folders of games it is kept in (gd_game.dir) */
			const char *own = e->dir ? e->file + e->dir + 1 : e->file;
			const char *slash = strchr(own, '/');
			bool is_file = is_at(from, root, folder, e->file, (int)strlen(e->file));

			if (!is_file && !(slash && is_at(from, root, folder, e->file, (int)(slash - e->file))))
				continue;
			*list = i;
			*folder_of_game = !is_file;
			*in_folder = is_file && slash;
			return e;
		}
	}
	return NULL;
}

/* The sheet or .m3u in the system's folder `dir` that names `rel` there, or
 * keeps it beside itself by its stem (sheet.h), or names something in it when
 * it is a folder: into `by`. Looked for in the folder `rel` is in and every
 * one above it. An .m3u before a sheet it names, since that is the game */
static bool named_by(const char *dir, const char *rel, char *by, size_t n)
{
	sheet_names *s = malloc(sizeof *s);
	char sub[LIB_PATH];
	const char *slash = strrchr(rel, '/');
	bool found = false, m3u = false, beside = true;
	size_t len = strlen(rel);

	if (!s) return false;
	snprintf(sub, sizeof sub, "%.*s", slash ? (int)(slash - rel) : 0, rel);
	for (;;) {
		char path[GD_PATH];
		struct dirent *de;
		DIR *d;

		snprintf(path, sizeof path, "%s%s%s", dir, sub[0] ? "/" : "", sub);
		if ((d = card2io_opendir(path))) {
			while (!m3u && (de = readdir(d))) {
				char at[LIB_PATH], side[LIB_PATH];
				const char *with[2], *dot = strrchr(de->d_name, '.');
				bool names = false;
				int w;

				if (de->d_name[0] == '.' || !dot) continue;
				w = snprintf(at, sizeof at, "%s%s%s", sub, sub[0] ? "/" : "", de->d_name);
				if (w < 0 || (size_t)w >= sizeof at || !strcasecmp(at, rel)) continue;
				if (sheet_is(at)) {
					s->n = 0;
					s->outside = false;
					sheet_read(dir, at, s, 0);
					for (int i = 0; i < s->n && !names; i++)
						names = !strncasecmp(s->name[i], rel, len) &&
						        (!s->name[i][len] || s->name[i][len] == '/');
				}
				/* A .ccd's image and the like lie beside it */
				for (int k = beside ? sheet_sides(at, with) : 0; k-- > 0 && !names;) {
					snprintf(side, sizeof side, "%.*s%s", (int)(strlen(at) - strlen(dot)), at, ".");
					names = !strncasecmp(rel, side, strlen(side)) &&
					        !strcasecmp(rel + strlen(side), with[k]);
				}
				if (!names) continue;
				m3u = !strcasecmp(dot, ".m3u");
				if (found && !m3u) continue;
				snprintf(by, n, "%s", at);
				found = true;
			}
			closedir(d);
		}
		if (m3u || !sub[0]) break;
		beside = false;
		if ((slash = strrchr(sub, '/'))) sub[slash - sub] = '\0';
		else sub[0] = '\0';
	}
	free(s);
	return found;
}

/* `from`, no game: refused when a sheet or an .m3u of its system's folder
 * names it, so it is not renamed from under them */
static void named(const gr_places *at, const gr_system *sys, int n, const game_list *l,
                  const char *from, gr_asked *out)
{
	for (int i = 0; i < 2 * n; i++) {
		const char *root = i & 1 ? at->roms2 : at->roms, *folder = folder_of(sys, i);
		char dir[GD_PATH], by[LIB_PATH];
		int w;

		if (!root || !folder) continue;
		w = snprintf(dir, sizeof dir, "%s/%s", root, folder);
		if (w < 0 || (size_t)w >= sizeof dir || strlen(from) <= (size_t)w || from[w] != '/' ||
		    !same_path(dir, from, (size_t)w)) continue;
		if (!named_by(dir, from + w + 1, by, sizeof by)) return;
		out->how = GR_ASK_NAMED;
		out->system = i / 2;
		snprintf(out->file, sizeof out->file, "%s", by);
		/* one of a game that is a folder: that folder is the name */
		for (int k = 0; k < l[i].count; k++) {
			const game_entry *e = &l[i].items[k];

			if (!strcasecmp(e->file, by) && strchr(e->dir ? e->file + e->dir + 1 : e->file, '/'))
				out->how = GR_ASK_IN_FOLDER;
		}
		return;
	}
}

/* Every game but this one: what its files are held against (gamern.h). How
 * many there are; `out` gets the first `cap` of them */
static int others_of(const gr_system *sys, int n, const game_list *l, int list,
                     const game_entry *me, gd_other *out, int cap)
{
	const char *mine = folder_of(sys, list);
	int no = 0;

	for (int i = 0; i < 2 * n; i++) {
		bool hooked = lib_shelf_hooked(sys[i / 2].s->exts);

		for (int k = 0; k < l[i].count; k++) {
			const game_entry *e = &l[i].items[k];

			if (e->card == me->card && !strcmp(folder_of(sys, i), mine) && !strcmp(e->file, me->file))
				continue;
			if (no < cap) out[no] = (gd_other){ folder_of(sys, i), e->file, e->name, hooked, e->dir };
			no++;
		}
	}
	return no;
}

/* A launch path is one game to a shelf: the one in its first folder
 * (src/folderpick.h: the shelf's own, then its siblings, as the entries are),
 * the system card's before the second's. What goes by system and launch path
 * is that game's. Whether list `i` is read before list `list` of the shelf */
static bool before(const gr_system *sys, int i, int list)
{
	if (sys[i / 2].s != sys[list / 2].s) return false;
	return (i & 1) == (list & 1) ? i < list : !(i & 1);
}

/* Whether the shelf does not show this game of list `list` */
static bool is_copy(const gr_system *sys, int n, const game_list *l, int list, const game_entry *me)
{
	for (int i = 0; i < 2 * n; i++) {
		if (!before(sys, i, list)) continue;
		for (int k = 0; k < l[i].count; k++)
			if (!strcasecmp(l[i].items[k].file, me->file)) return true;   /* as a card takes them */
	}
	return false;
}

/* Whether another folder of the shelf, on either card, has a file at `file`
 * (src/card2lib.h, card2_game_taken): the shelf lists one of the two */
static bool elsewhere(const gr_places *at, const gr_system *sys, int n, int list, const char *file)
{
	const char *mine = folder_of(sys, list);
	char path[GD_PATH];

	for (int i = 0; i < 2 * n; i++) {
		const char *root = i & 1 ? at->roms2 : at->roms, *folder = folder_of(sys, i);

		if (sys[i / 2].s != sys[list / 2].s || !root || !folder) continue;
		if ((i & 1) == (list & 1) && !strcmp(folder, mine)) continue;
		if (snprintf(path, sizeof path, "%s/%s/%s", root, folder, file) < (int)sizeof path &&
		    !card2io_access(path, F_OK))
			return true;
	}
	return false;
}

/* The game found: refused, or renamed */
static void rename_it(const gr_places *at, const gr_system *sys, int n, const game_list *l,
                      int list, const game_entry *e, const char *typed, gr_asked *out)
{
	const system_cfg *s = sys[list / 2].s;
	const char *folder = folder_of(sys, list);
	int no = others_of(sys, n, l, list, e, NULL, 0), rows, colls;
	gd_other *others = no ? malloc((size_t)no * sizeof *others) : NULL;
	gr_plan *plan = malloc(sizeof *plan);
	gd_card card = { list & 1 ? at->roms2 : at->roms, at->saves, at->states, at->cheats, at->keep_saves, true };
	gd_game g = { folder, s->tag, s->core, s->exts, e->file, e->name, e->dir };
	gr_done done;

	out->how = GR_ASK_REFUSED;
	if (!plan || (no && !others)) {
		out->why = GR_TOO_MANY;
		goto end;
	}
	others_of(sys, n, l, list, e, others, no);
	if (!gr_plan_make(&card, &g, others, no, typed, plan)) {
		out->why = plan->why;
		goto end;
	}
	/* A game at that name in another folder of the shelf is the same game to
	 * the shelf, which would then list one of the two */
	if (strcasecmp(plan->new_file, e->file) && elsewhere(at, sys, n, list, plan->new_file)) {
		out->why = GR_TAKEN;
		goto end;
	}
	/* What goes by the system and the launch path is the shown game's */
	if ((out->hidden = is_copy(sys, n, l, list, e))) {
		rows = colls = 0;
		gr_plan_run(plan, &done);
	} else {
		gr_do(plan, s->tag, &done, &rows, &colls);
	}
	fprintf(stderr, "rename: %s %s is %s: %d moved, %d copied, %d stayed, %d library rows, %d collections\n",
	        s->tag, e->file, plan->new_file, done.moved + done.game_moved, done.copied, done.failed,
	        rows, colls);
	if (!done.game_moved) {
		out->why = GR_OK;
		out->full = done.full;
		goto end;
	}
	out->how = GR_ASK_DONE;
	out->partly = done.failed || done.unsynced || colls < 0;
	out->twice = !(list & 1) && strcasecmp(plan->new_file, e->file) && elsewhere(at, sys, n, list, e->file);
	snprintf(out->new_file, sizeof out->new_file, "%s", plan->new_file);
	snprintf(out->new_name, sizeof out->new_name, "%s", plan->new_name);
end:
	free(others);
	free(plan);
}

void gr_ask(const gr_places *at, const gr_system *sys, int n, const char *from, const char *to,
            gr_asked *out)
{
	const game_entry *e;
	game_list *l;
	char typed[LIB_NAME];
	bool folder_of_game, in_folder;
	unsigned began;
	int list;

	memset(out, 0, sizeof *out);
	out->how = GR_ASK_NOT_A_GAME;
	if (n <= 0) return;
	began = now_ms32();
	l = read_games(at, sys, n);
	fprintf(stderr, "rename: the games listed in %u ms\n", now_ms32() - began);
	if (!l) {
		out->how = GR_ASK_REFUSED;
		out->why = GR_OK;            /* the card: "check it and try again" */
		return;
	}
	if (!(e = game_at(at, sys, n, l, from, &list, &folder_of_game, &in_folder))) {
		named(at, sys, n, l, from, out);
		goto end;
	}
	out->system = list / 2;
	snprintf(out->file, sizeof out->file, "%s", e->file);
	if (in_folder) {
		out->how = GR_ASK_IN_FOLDER;
	} else if (folder_of_game ? snprintf(typed, sizeof typed, "%s", to) >= (int)sizeof typed
	                          : !typed_of(e->file, to, typed, sizeof typed)) {
		out->how = folder_of_game ? GR_ASK_REFUSED : GR_ASK_ENDING;
		out->why = GR_BAD_NAME;
	} else if (!strcmp(typed, e->name)) {
		/* Nothing new is any file's rename. The extension's capitals alone
		 * are refused: the library's rows and the favorite go by the exact
		 * name */
		const char *base = strrchr(e->file, '/');

		if (!folder_of_game && strcmp(base ? base + 1 : e->file, to)) out->how = GR_ASK_ENDING;
	} else if (playing_is(at->playing, sys[list / 2].s->tag, e->file)) {
		out->how = GR_ASK_OPEN;
	} else {
		rename_it(at, sys, n, l, list, e, typed, out);
	}
end:
	free_games(l, n);
}

/* ---- games moved by the page ---------------------------------------------
 *
 * A game's favorite, play sessions, own choices, details and collections go
 * by its launch path, which a move of its file, or of a folder over it,
 * changes; its saves and states go by its name and stay. Before the card is
 * touched, each game under the old path that has any of those gets a note, all
 * in one synced transaction. gr_moves_finish then follows the notes, and a
 * start runs it again for what a power cut left */

#define MOVING "moving."     /* the note's key: the file's size and time, its old whole path */
/* While a noted game cannot be found, its rows are set aside (db_aside) for
 * the note, and its details under a folder no system has, so that a new game
 * under the old name gets none of what was the other's */
#define ASIDE_FOLDER "/aside/"
#define ASIDE_COLL   "coll."          /* the mark of a collection that had it */

/* Whether `file` is `rel` or is under it */
static bool under(const char *file, const char *rel)
{
	size_t n = strlen(rel);

	return !strncasecmp(file, rel, n) && (!file[n] || file[n] == '/');
}

/* Whether the .playing record names a game of `tag` at or under `rel` */
static bool playing_under(const char *path, const char *tag, const char *rel)
{
	char t[64] = "", f[LIB_PATH + 2] = "";
	FILE *r = path ? fopen(path, "r") : NULL;

	if (!r) return false;
	if (fgets(t, sizeof t, r)) t[strcspn(t, "\r\n")] = '\0';
	if (fgets(f, sizeof f, r)) f[strcspn(f, "\r\n")] = '\0';
	fclose(r);
	return !strcmp(t, tag) && under(f, rel);
}

/* The launch paths at or under `rel` that have something kept by them */
typedef struct {
	const char *rel;
	char (*file)[LIB_PATH];
	int n, cap;
	bool failed;
	const char *new_rel;
} kept;

static void a_kept(const char *file, void *ctx)
{
	kept *k = ctx;

	if (!under(file, k->rel)) return;
	for (int i = 0; i < k->n; i++)
		if (!strcmp(k->file[i], file)) return;
	if (k->n == k->cap) {
		int cap = k->cap ? k->cap * 2 : 64;
		char (*more)[LIB_PATH] = realloc(k->file, (size_t)cap * sizeof *more);

		if (!more) { k->failed = true; return; }
		k->file = more;
		k->cap = cap;
	}
	snprintf(k->file[k->n++], LIB_PATH, "%s", file);
}

/* The same by the card itself: a move reads no lists */
static bool shown_before(const gr_places *at, const gr_system *sys, int n, int list, const char *file)
{
	for (int i = 0; i < 2 * n; i++) {
		const char *root = i & 1 ? at->roms2 : at->roms, *folder = folder_of(sys, i);
		char path[GD_PATH];

		if (before(sys, i, list) && root && folder &&
		    snprintf(path, sizeof path, "%s/%s/%s", root, folder, file) < (int)sizeof path &&
		    !card2io_access(path, F_OK))
			return true;
	}
	return false;
}

/* Whether a game at or under `rel` in list `list` would come to a path where
 * another folder of the shelf, on either card, has a file. 1 yes, 0 no, -1 the
 * folder could not be read */
static int lands_on(const gr_places *at, const gr_system *sys, int n, int list,
                    const char *rel, const char *new_rel)
{
	const char *root = list & 1 ? at->roms2 : at->roms, *mine = folder_of(sys, list);
	game_list l = { 0 };
	int on = 0;

	if (!scan(root, mine, sys[list / 2].s->exts, &l)) on = -1;
	for (int k = 0; !on && k < l.count; k++) {
		const char *file = l.items[k].file;

		if (!under(file, rel)) continue;
		for (int i = 0; !on && i < 2 * n; i++) {
			const char *r = i & 1 ? at->roms2 : at->roms, *folder = folder_of(sys, i);
			char path[GD_PATH];

			if (sys[i / 2].s != sys[list / 2].s || !r || !folder) continue;
			if ((i & 1) == (list & 1) && !strcmp(folder, mine)) continue;
			if (snprintf(path, sizeof path, "%s/%s/%s%s", r, folder, new_rel, file + strlen(rel)) <
			        (int)sizeof path &&
			    !card2io_access(path, F_OK))
				on = 1;
		}
	}
	lib_free(&l);
	return on;
}

/* What an earlier rename left at a path that a game gets now: that game is
 * noted too, though nothing may be kept by the path it has */
static void a_stayed(const char *file, void *ctx)
{
	kept *k = ctx;
	char now[LIB_PATH];

	if (under(file, k->new_rel) &&
	    snprintf(now, sizeof now, "%s%s", k->rel, file + strlen(k->new_rel)) < (int)sizeof now)
		a_kept(now, k);
}

/* The notes of the games at or under `rel` in `dir`, whose path there is to be
 * `new_rel`. `list`: the folder list `dir` is (folder_of); a game the shelf
 * does not show from it is not noted. How many were written, or -1 */
static int note_games(const kept *k, const char *tag, const char *folder, const char *dir,
                      const gr_places *places, const gr_system *sys, int n, int list,
                      const char *rel, const char *new_rel, const char *card)
{
	int written = 0;
	const bool began = db_begin_kept(db_lib());
	bool ok = began;

	for (int i = 0; ok && i < k->n; i++) {
		const char *sub = k->file[i] + strlen(rel);
		char old_abs[GD_PATH], new_abs[GD_PATH], now[LIB_PATH];
		char key[GD_PATH + 64], value[GD_PATH * 2 + LIB_PATH * 4];
		struct stat st;

		/* The game the shelf shows for this launch path has these rows,
		 * and a game behind it none of its own */
		if (shown_before(places, sys, n, list, k->file[i])) continue;
		if (snprintf(old_abs, sizeof old_abs, "%s/%s", dir, k->file[i]) >= (int)sizeof old_abs ||
		    snprintf(now, sizeof now, "%s%s", new_rel, sub) >= (int)sizeof now ||
		    snprintf(new_abs, sizeof new_abs, "%s/%s", dir, now) >= (int)sizeof new_abs ||
		    card2io_stat(old_abs, &st) || !S_ISREG(st.st_mode))
			continue;
		ok = snprintf(key, sizeof key, MOVING "%lld.%lld.%s", (long long)st.st_size,
		              (long long)st.st_mtime, old_abs) < (int)sizeof key &&
		     snprintf(value, sizeof value, "0\n0\n%s\n%s\n%s\n%s\n%s\n%s\n%lld\n%lld\n%s", tag, folder,
		              k->file[i], now, old_abs, new_abs, (long long)st.st_size,
		              (long long)st.st_mtime, card) < (int)sizeof value &&
		     db_set_str(db_lib(), key, value);
		written++;
	}
	if (began) ok = db_commit_kept(db_lib(), ok);
	return ok ? written : -1;
}

gr_move_how gr_move_note(const gr_places *at, const gr_system *sys, int n, const char *from,
                         const char *dst)
{
	/* A move that could not be finished is finished first: the game may be
	 * on its way again, and its rows are still at the first name */
	gr_moves_finish(NULL, at->card2, at->keep_saves);
	for (int i = 0; i < 2 * n; i++) {
		const char *root = i & 1 ? at->roms2 : at->roms, *folder = folder_of(sys, i), *tag;
		char dir[GD_PATH], f[LIB_PATH];
		const char *rel, *new_rel;
		kept k = { 0 };
		int w, written = 0;

		if (!root || !folder) continue;
		w = snprintf(dir, sizeof dir, "%s/%s", root, folder);
		if (w < 0 || (size_t)w >= sizeof dir || strlen(from) <= (size_t)w + 1 || from[w] != '/' ||
		    !same_path(dir, from, (size_t)w)) continue;
		/* In another console's folder it is another game: what this one
		 * has stays under its name */
		if (strlen(dst) <= (size_t)w + 1 || dst[w] != '/' || !same_path(dir, dst, (size_t)w))
			return GR_MOVE_PLAIN;
		tag = sys[i / 2].s->tag;
		rel = from + w + 1;
		new_rel = dst + w + 1;
		if (playing_under(at->playing, tag, rel)) return GR_MOVE_OPEN;
		if ((w = lands_on(at, sys, n, i, rel, new_rel)))
			return w > 0 ? GR_MOVE_TAKEN : GR_MOVE_NOT_NOTED;
		k.rel = rel;
		gr_kept_files(tag, folder, a_kept, &k);
		k.new_rel = new_rel;
		gr_stayed_files(tag, a_stayed, &k);
		for (int c = 0; c < coll_count(); c++)
			for (int line = 0; line < coll_lines(c); line++) {
				char in[LIB_PATH];

				if (coll_game(c, line, in, sizeof in, f, sizeof f) && !strcasecmp(in, folder))
					a_kept(f, &k);
			}
		/* A second card with no serial could never be known again, and its
		 * note never finished */
		if ((i & 1) && k.n && !(at->card2 && *at->card2)) k.failed = true;
		if (!k.failed && k.n)
			written = note_games(&k, tag, folder, dir, at, sys, n, i, rel, new_rel,
			                     i & 1 ? at->card2 : "");
		free(k.file);
		if (k.failed || written < 0) return GR_MOVE_NOT_NOTED;
		return written ? GR_MOVE_FOLLOWS : GR_MOVE_PLAIN;
	}
	return GR_MOVE_PLAIN;
}

/* Where a noted game is looked for: there, not there, or the card would not
 * say. Only the last says nothing about the game */
typedef enum { AT_THERE, AT_NOT, AT_UNREAD } at_how;

static at_how unread(void)
{
	return errno == ENOENT || errno == ENOTDIR ? AT_NOT : AT_UNREAD;
}

/* Whether the last `rel` of `path` is spelled so on the card */
static at_how spelled_so(const char *path, const char *rel)
{
	char dir[GD_PATH];
	size_t at = strlen(path) - strlen(rel);

	for (;;) {
		const char *slash = strchr(path + at, '/');
		size_t len = slash ? (size_t)(slash - path) - at : strlen(path + at);
		struct dirent *de;
		bool found = false;
		int err;
		DIR *d;

		if (at > sizeof dir) return AT_UNREAD;
		memcpy(dir, path, at - 1);
		dir[at - 1] = '\0';
		if (!(d = card2io_opendir(dir))) return unread();
		errno = 0;
		while (!found && (de = readdir(d)))
			found = strlen(de->d_name) == len && !memcmp(de->d_name, path + at, len);
		err = errno;
		closedir(d);
		if (!found) return err ? AT_UNREAD : AT_NOT;
		if (!slash) break;
		at += len + 1;
	}
	return AT_THERE;
}

/* Whether the noted file is at `path`. FAT keeps a time in steps of two
 * seconds, so a time that far off is the same. After a change of capitals
 * alone, a card that ignores them answers to both, so the spelling is read */
static at_how found_at(const char *path, const char *rel, long long size, long long mtime,
                       bool exact)
{
	struct stat st;

	if (card2io_stat(path, &st)) return unread();
	if (!S_ISREG(st.st_mode) || (long long)st.st_size != size ||
	    llabs((long long)st.st_mtime - mtime) > 2)
		return AT_NOT;
	return exact ? spelled_so(path, rel) : AT_THERE;
}

enum { F_STATE, F_TRIES, F_TAG, F_FOLDER, F_OLD, F_NEW, F_OLD_ABS, F_NEW_ABS, F_SIZE, F_MTIME, F_CARD,
       F_N };
/* ACT_OVER: the last start, and the rows take their old name back */
enum { ACT_NONE, ACT_NEW, ACT_BACK, ACT_LOOKED, ACT_OVER };

typedef struct noted {
	struct noted *next;
	char *key, *value;               /* value: cut into f */
	char *f[F_N];
	const char *why;                 /* what its set-aside rows are under */
	int act, aside_now;
	bool in;                         /* its card is in */
} noted;

static bool a_note(const char *key, const char *value, void *ctx)
{
	noted **head = ctx, *m = calloc(1, sizeof *m);
	char *p;
	int i;

	if (!m || !(m->key = strdup(key)) || !(m->value = strdup(value))) {
		if (m) free(m->key);
		free(m);
		return false;
	}
	for (p = m->value, i = 0; i < F_N && p; i++) {
		m->f[i] = p;
		if ((p = strchr(p, '\n'))) *p++ = '\0';
	}
	if (i < F_N) {                   /* not a note of this shape: left */
		free(m->key);
		free(m->value);
		free(m);
		return true;
	}
	m->aside_now = m->f[F_STATE][0] == '1';
	m->why = m->key + strlen(MOVING);
	m->next = *head;
	*head = m;
	return true;
}

/* Where the details of a note's game wait while it cannot be found */
static void aside_folder(const noted *m, char *out, size_t n)
{
	snprintf(out, n, ASIDE_FOLDER "%s", m->why);
}

/* What is not the library's: the collections' lines, files of the card, and the
 * Core choice. Before the rows and their note, so that a cut between leaves
 * the note to do them again, which changes nothing the second time */
static bool follow_beside(const noted *m, const char *to, unsigned shared)
{
	if (coll_follow(m->f[F_FOLDER], m->f[F_OLD], to) < 0) return false;
	gr_follow_core(m->f[F_TAG], m->f[F_OLD], to, shared);
	return true;
}

/* The same, set aside: each collection that has it is marked in the library,
 * on the disk before its line goes. False and nothing gone without the mark */
static bool set_beside(const noted *m)
{
	const bool began = db_begin_kept(db_lib());
	bool ok = began;
	char key[COLL_NAME + 8];

	for (int c = 0; ok && c < coll_count(); c++)
		if (coll_has(c, m->f[F_FOLDER], m->f[F_OLD])) {
			snprintf(key, sizeof key, ASIDE_COLL "%s", coll_name(c));
			ok = db_aside_put(db_lib(), m->why, key);
		}
	if (began) ok = db_commit_kept(db_lib(), ok);
	if (!ok) return false;
	coll_forget(m->f[F_FOLDER], m->f[F_OLD]);
	gr_core_aside(m->why, m->f[F_TAG], m->f[F_OLD]);
	return true;
}

typedef struct {
	const char *folder, *file;
	bool failed;
} back_to;

static void a_coll_back(const char *key, const char *value, void *ctx)
{
	back_to *b = ctx;
	int c;

	(void)value;
	if (strncmp(key, ASIDE_COLL, strlen(ASIDE_COLL))) return;
	/* A collection deleted meanwhile stays so, and a full one loses this line
	 * alone: the game's other rows do not wait for it */
	if ((c = coll_find(key + strlen(ASIDE_COLL))) >= 0 &&
	    (coll_has(c, b->folder, b->file) || coll_lines(c) < COLL_LINES) &&
	    !coll_add(c, b->folder, b->file))
		b->failed = true;
}

/* ...and back, under `to`: false when a collection could not be written, and
 * the note stays to be done again */
static bool bring_beside(const noted *m, const char *to, unsigned shared)
{
	back_to b = { m->f[F_FOLDER], to, false };

	db_aside_each(db_lib(), m->why, a_coll_back, &b);
	if (b.failed) return false;
	gr_bring_back(db_dev(), m->why, m->aside_now ? m->f[F_TAG] : NULL, m->f[F_OLD], to, shared);
	return true;
}

static bool a_first(const char *key, const char *value, void *ctx)
{
	(void)key;
	(void)value;
	*(bool *)ctx = true;
	return false;
}

bool gr_moves_waiting(void)
{
	bool any = false;

	db_each_prefix(db_lib(), MOVING, a_first, &any);
	return any;
}

int gr_moves_finish(const char *start_card, const char *card2_in, unsigned shared)
{
	noted *head = NULL, *m;
	gr_keyed *keys;
	int total = 0, n = 0, done = 0;

	db_each_prefix(db_lib(), MOVING, a_note, &head);
	if (!head) return 0;
	if (start_card) coll_load(start_card);
	for (m = head; m; m = m->next, total++) {
		long long size = strtoll(m->f[F_SIZE], NULL, 10), mtime = strtoll(m->f[F_MTIME], NULL, 10);
		bool exact = !strcasecmp(m->f[F_OLD], m->f[F_NEW]);
		at_how at_new = AT_NOT, at_old = AT_NOT;

		/* A card that is out, or another in its place, is not looked at */
		m->in = !*m->f[F_CARD] || (card2_in && !strcmp(card2_in, m->f[F_CARD]));
		/* ...and its rows are aside since an earlier start: nothing to write */
		if (!m->in && m->aside_now) continue;
		if (m->in) at_new = found_at(m->f[F_NEW_ABS], m->f[F_NEW], size, mtime, exact);
		if (m->in && at_new != AT_THERE)
			at_old = found_at(m->f[F_OLD_ABS], m->f[F_OLD], size, mtime, exact);
		if (at_new == AT_THERE) {
			if (!bring_beside(m, m->f[F_NEW], shared)) continue;
			m->act = ACT_NEW;
			/* A list the card did not take: the note stays, and the next
			 * finish does this again */
			if (!m->aside_now && !follow_beside(m, m->f[F_NEW], shared)) { m->act = ACT_NONE; continue; }
		} else if (at_old == AT_THERE) {
			if (!bring_beside(m, m->f[F_OLD], shared)) continue;
			m->act = ACT_BACK;       /* never moved */
		} else if (start_card && at_new == AT_NOT && at_old == AT_NOT) {
			if (m->in && atoi(m->f[F_TRIES]) + 1 >= GR_NOTE_STARTS) {
				/* Given up. Nothing stays aside, which would hold a name
				 * back from Sync for good: the rows are the old name's
				 * again, as of a game deleted on a computer */
				if (!bring_beside(m, m->f[F_OLD], shared)) continue;
				m->act = ACT_OVER;
			} else {
				/* The second card is out, or the game is gone */
				if (!m->aside_now && !set_beside(m)) continue;
				m->act = ACT_LOOKED;
			}
		}
	}
	keys = malloc((size_t)total * sizeof *keys);
	if (keys && db_begin_kept(db_lib())) {
		bool ok = true;

		for (m = head; m; m = m->next) {
			char away[GD_PATH + 64];

			aside_folder(m, away, sizeof away);
			if (m->act == ACT_NEW && !m->aside_now) {
				keys[n++] = (gr_keyed){ m->f[F_TAG], m->f[F_OLD], m->f[F_NEW], NULL, shared };
				db_game_relocate(db_lib(), m->f[F_FOLDER], m->f[F_OLD], m->f[F_FOLDER], m->f[F_NEW]);
			} else if (m->act == ACT_LOOKED && !m->aside_now) {
				keys[n++] = (gr_keyed){ m->f[F_TAG], m->f[F_OLD], NULL, m->why, shared };
				db_game_relocate(db_lib(), m->f[F_FOLDER], m->f[F_OLD], away, m->f[F_OLD]);
			}
		}
		gr_follow_many(keys, n);
		bool back = false;       /* rows came back under the favorites in memory */

		/* After: the favorites are written whole from memory in there */
		for (m = head; m; m = m->next) {
			const char *to = m->act == ACT_NEW ? m->f[F_NEW] : m->f[F_OLD];
			char away[GD_PATH + 64];

			if (m->act == ACT_NONE || m->act == ACT_LOOKED) continue;
			aside_folder(m, away, sizeof away);
			/* Given up, a row written since under the old name stays */
			if (m->act == ACT_OVER) db_game_return(db_lib(), away, m->f[F_OLD], m->f[F_FOLDER]);
			else db_game_relocate(db_lib(), away, m->f[F_OLD], m->f[F_FOLDER], to);
			gr_bring_back(db_lib(), m->why, m->aside_now ? m->f[F_TAG] : NULL, m->f[F_OLD], to, shared);
			back = back || m->aside_now;
		}
		for (m = head; ok && m; m = m->next) {
			char value[GD_PATH * 2 + LIB_PATH * 4];
			/* A start counts only with the game's card in and read */
			int tries = atoi(m->f[F_TRIES]) + (m->in ? 1 : 0);

			if (m->act == ACT_NEW || m->act == ACT_BACK || m->act == ACT_OVER)
				ok = db_del(db_lib(), m->key);
			else if (m->act == ACT_LOOKED)
				ok = snprintf(value, sizeof value, "1\n%d\n%s\n%s\n%s\n%s\n%s\n%s\n%s\n%s\n%s", tries,
				              m->f[F_TAG], m->f[F_FOLDER], m->f[F_OLD], m->f[F_NEW], m->f[F_OLD_ABS],
				              m->f[F_NEW_ABS], m->f[F_SIZE], m->f[F_MTIME],
				              m->f[F_CARD]) < (int)sizeof value &&
				     db_set_str(db_lib(), m->key, value);
		}
		if (!db_commit_kept(db_lib(), ok)) {
			fav_load();              /* what moved in memory did not move */
		} else {
			for (m = head; m; m = m->next) done += m->act == ACT_NEW;
			if (back) fav_load();
		}
	}
	free(keys);
	if (done) fprintf(stderr, "rename: %d moved games' rows followed\n", done);
	while ((m = head)) {
		head = m->next;
		free(m->key);
		free(m->value);
		free(m);
	}
	return done;
}
