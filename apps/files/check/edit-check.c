/* SPDX-License-Identifier: MIT */
/* The editor's engine (src/edit.c) on real files in a scratch folder: a
 * file's line ends, its mark and its last line kept; the quick values; the
 * save that keeps the old file and never a player's own; Restore; a full
 * card; a rename the card refuses; a folder or a file it does not confirm; and the
 * power gone at every step of a save and of a restore, after each of which
 * the file is whole. No screen, none of the SDK. */
#include "../src/edit.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int fails, passes;
static char root[PATH_MAX];

#define CK(cond, ...) do { \
	if (cond) { passes++; } else { fails++; printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

static const char *P(const char *name)
{
	static char buf[8][PATH_MAX];
	static int at;
	char *out = buf[at++ % 8];

	if (snprintf(out, PATH_MAX, "%s/%s", root, name) >= PATH_MAX) {
		printf("FAILED the check itself: a path too long: %s\n", name);
		exit(2);
	}
	return out;
}

static void put(const char *path, const char *bytes, size_t n)
{
	FILE *f = fopen(path, "wb");

	if (!f || fwrite(bytes, 1, n, f) != n || fclose(f)) { perror(path); exit(2); }
}

static void puts_to(const char *path, const char *text)
{
	put(path, text, strlen(text));
}

static bool is(const char *path, const char *bytes, size_t n)
{
	static char buf[EDIT_MOST + 16];
	FILE *f = fopen(path, "rb");
	size_t got;

	if (!f) return false;
	got = fread(buf, 1, sizeof buf, f);
	fclose(f);
	return got == n && memcmp(buf, bytes, n) == 0;
}

static bool has(const char *path, const char *text)
{
	return is(path, text, strlen(text));
}

static bool there(const char *path)
{
	struct stat st;

	return lstat(path, &st) == 0;
}

static void fresh(void)
{
	char cmd[PATH_MAX + 32];

	snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
	if (system(cmd)) exit(2);
	if (mkdir(root, 0755) || mkdir(P("data"), 0755)) { perror(root); exit(2); }
}

static edit_doc *load(const char *path)
{
	edit_doc *d = NULL;

	if (edit_load(path, &d) != EDIT_OK) { printf("FAILED the check itself: %s does not load\n", path); exit(2); }
	return d;
}

/* ---- The file stays the file it was ---- */

static void round_trips(void)
{
	static const struct { const char *what, *bytes; size_t n; int lines; } F[] = {
		{ "Unix ends", "a = 1\nb = 2\n", 12, 2 },
		{ "Windows ends", "a = 1\r\nb = 2\r\n", 14, 2 },
		{ "an old Mac's ends", "a\rb\r", 4, 2 },
		{ "mixed ends", "a\r\nb\nc\r", 7, 3 },
		{ "no end after the last line", "a\nb", 3, 2 },
		{ "UTF-8's mark at its start", "\xEF\xBB\xBF" "caf\xC3\xA9\r\n", 10, 1 },
		{ "nothing in it", "", 0, 1 },
		{ "one line's end alone", "\n", 1, 1 },
		{ "empty lines", "\n\n a \n\n", 7, 4 },
		{ "a tab and letters of four bytes", "k\t=\t\xF0\x9F\x8E\xAE\n", 9, 1 },
	};
	size_t i;

	for (i = 0; i < sizeof F / sizeof *F; i++) {
		edit_doc *d = NULL;
		edit_err e;

		fresh();
		put(P("f.cfg"), F[i].bytes, F[i].n);
		e = edit_load(P("f.cfg"), &d);
		CK(e == EDIT_OK && d && d->n == F[i].lines, "a file with %s: %d lines, got %d (error %d)", F[i].what, F[i].lines, d ? d->n : -1, e);
		if (!d) continue;
		CK(!edit_dirty(d) && edit_save(d, P("f.cfg"), P("data/old"), NULL, NULL, 0) == EDIT_OK && is(P("f.cfg"), F[i].bytes, F[i].n),
		   "a file with %s, saved with nothing changed: the same bytes", F[i].what);
		edit_free(d);
	}
}

static void changes_keep_the_ends(void)
{
	edit_doc *d;
	int at = -1;

	fresh();
	puts_to(P("w.cfg"), "\xEF\xBB\xBF" "a = 1\r\nb = 2\r\nc = 3");
	d = load(P("w.cfg"));
	CK(d->bom && d->eol == EDIT_EOL_CRLF && d->n == 3, "a Windows file with the mark: three lines, new lines end as its first does");
	CK(edit_set(d, 1, "b = 20") && edit_dirty(d) && edit_changes(d) == 1 && !edit_set(d, 1, "b = 20"),
	   "a line changed: dirty, one change; the same text again changes nothing");
	CK(edit_insert(d, 3, "d = 4") && edit_insert(d, 0, "# top") && edit_changes(d) == 3, "a line added after the last and one before the first");
	CK(edit_save(d, P("w.cfg"), P("data/old"), NULL, NULL, 0) == EDIT_OK &&
	   has(P("w.cfg"), "\xEF\xBB\xBF" "# top\r\na = 1\r\nb = 20\r\nc = 3\r\nd = 4") && !edit_dirty(d) && edit_changes(d) == 0,
	   "saved: the mark and each line's Windows end kept, the new lines with that end, and still no end after the last");
	CK(edit_remove(d, 4) && edit_remove(d, 0) && edit_changes(d) == 2 && edit_save(d, P("w.cfg"), P("data/old"), NULL, NULL, 0) == EDIT_OK &&
	   has(P("w.cfg"), "\xEF\xBB\xBF" "a = 1\r\nb = 20\r\nc = 3"), "the last line and the first taken out: the last line of now has no end, as the file's had");
	edit_free(d);

	puts_to(P("u.cfg"), "one\ntwo\n");
	d = load(P("u.cfg"));
	CK(edit_insert(d, 2, "three") && edit_save(d, P("u.cfg"), P("data/old"), NULL, NULL, 0) == EDIT_OK && has(P("u.cfg"), "one\ntwo\nthree\n"),
	   "a line added after the last of a file that ends with a line's end: it ends with one still");
	/* Undo, a step at a time, back to what the card has */
	CK(edit_set(d, 0, "ONE") && edit_remove(d, 1) && edit_insert(d, 1, "new") && edit_dirty(d), "three steps");
	CK(edit_undo(d, &at) && at == 1 && d->n == 2 && edit_undo(d, &at) && at == 1 && d->n == 3 && !strcmp(d->line[1].text, "two") &&
	   edit_undo(d, &at) && at == 0 && !strcmp(d->line[0].text, "one") && !edit_dirty(d) && edit_changes(d) == 0 && !edit_undo(d, &at),
	   "Undo takes each back, says its line, and the text is the card's again: not dirty, no change, nothing more to undo");
	CK(edit_insert(d, 3, "") && edit_set(d, 3, "typed") && (edit_join(d), edit_undo(d, &at)) && d->n == 3 && !edit_dirty(d),
	   "a new line and the text typed into it are one step for Undo");
	CK(edit_remove(d, 0) && edit_remove(d, 0) && edit_remove(d, 0) && d->n == 1 && !strcmp(d->line[0].text, "") && edit_remove(d, 0) == false,
	   "the last line of all is emptied and stays");
	edit_free(d);
}

static void what_is_not_text(void)
{
	static char big[EDIT_MOST + 2];
	edit_doc *d = NULL;

	fresh();
	put(P("zero.cfg"), "a\0b\n", 4);
	CK(edit_load(P("zero.cfg"), &d) == EDIT_E_NOT_TEXT && !d, "a file with a zero byte: not text");
	put(P("latin.cfg"), "caf\xE9\n", 5);
	CK(edit_load(P("latin.cfg"), &d) == EDIT_E_NOT_TEXT && !d, "a file that is not UTF-8: not text");
	put(P("cut.cfg"), "caf\xC3", 4);
	CK(edit_load(P("cut.cfg"), &d) == EDIT_E_NOT_TEXT && !d, "a letter cut at the file's end: not text");
	memset(big, 'x', sizeof big);
	put(P("big.log"), big, EDIT_MOST + 1);
	CK(edit_load(P("big.log"), &d) == EDIT_E_LARGE && !d, "a byte more than the most: too large");
	put(P("most.log"), big, EDIT_MOST);
	CK(edit_load(P("most.log"), &d) == EDIT_OK && d && d->n == 1, "the most itself is read");
	edit_free(d);
	d = NULL;
	CK(edit_load(P("none.cfg"), &d) == EDIT_E_GONE && !d, "a file that is not there: gone");
}

/* ---- The quick values ---- */

static void quick_values(void)
{
	static const struct { const char *line, *want; int on; } Q[] = {
		{ "fullscreen = true", "fullscreen = false", 1 },
		{ "fullscreen = false", "fullscreen = true", 0 },
		{ "vsync=on", "vsync=off", 1 },
		{ "show_hints: yes", "show_hints: no", 1 },
		{ "mode = Disabled", "mode = Enabled", 0 },
		{ "Fullscreen = True   # start in a window with False", "Fullscreen = False   # start in a window with False", 1 },
		{ "video_smooth = \"false\"", "video_smooth = \"true\"", 0 },
		{ "x = \"ON\"  ; a note", "x = \"OFF\"  ; a note", 1 },
		{ "  key.name-2 =\tNo // why", "  key.name-2 =\tYes // why", 0 },
		{ "a = 'off'", "a = 'on'", 0 },
		{ "trailing = yes   ", "trailing = no   ", 1 },
		{ "a = tRuE", NULL, 0 },
		{ "a = trueish", NULL, 0 },
		{ "a = true false", NULL, 0 },
		{ "# enabled = true", NULL, 0 },
		{ "true", NULL, 0 },
		{ "volume = 80", NULL, 0 },
		{ "a = \"on", NULL, 0 },
		{ "a = on\"", NULL, 0 },
		{ "= on", NULL, 0 },
		{ "", NULL, 0 },
	};
	char out[256];
	size_t i;

	for (i = 0; i < sizeof Q / sizeof *Q; i++) {
		bool on = false;
		const bool got = edit_quick(Q[i].line, out, sizeof out, &on);

		if (Q[i].want) CK(got && !strcmp(out, Q[i].want) && on == (Q[i].on != 0), "\"%s\" turns to \"%s\": got \"%s\"", Q[i].line, Q[i].want, got ? out : "(no value)");
		else CK(!got, "\"%s\" is no value with two states", Q[i].line);
	}
	CK(!edit_quick("fullscreen = false", out, 10, NULL), "a line that has no room in the caller's buffer is not turned");
	{
		size_t at = 99, n = 99;

		CK(edit_quick_at("fullscreen = false", &at, &n) && at == 13 && n == 5,
		   "the value of \"fullscreen = false\" is its five letters, the e that true ends with too");
		CK(edit_quick_at("x = \"ON\"  ; a note", &at, &n) && at == 5 && n == 2, "a value in quotes with a note after it: the letters between the quotes");
		CK(!edit_quick_at("volume = 80", &at, &n), "a line with no value of two states has none to show");
	}
}

/* ---- The save, and the old file ---- */

static void the_old_file(void)
{
	char old[PATH_MAX] = "x";
	time_t when = 0;
	edit_doc *d;

	fresh();
	puts_to(P("m.cfg"), "volume = 80\n");
	d = load(P("m.cfg"));
	edit_set(d, 0, "volume = 60");
	CK(!edit_old(P("m.cfg"), P("data/old"), old, sizeof old, &when), "before any save there is no old file");
	CK(edit_save(d, P("m.cfg"), P("data/old"), NULL, old, sizeof old) == EDIT_OK && !strcmp(old, P("m.cfg.old")) &&
	   has(P("m.cfg"), "volume = 60\n") && has(P("m.cfg.old"), "volume = 80\n"),
	   "the first save: the file is the new one, and the one it was is beside it as name.old");
	CK(edit_old(P("m.cfg"), P("data/old"), old, sizeof old, &when) && !strcmp(old, P("m.cfg.old")) && when > 0, "and it is known as this file's old one, with its time");
	edit_set(d, 0, "volume = 40");
	CK(edit_save(d, P("m.cfg"), P("data/old"), NULL, old, sizeof old) == EDIT_OK && !*old && has(P("m.cfg"), "volume = 40\n") &&
	   has(P("m.cfg.old"), "volume = 80\n"), "a second save of the same opening keeps the old file: it is the file as it was opened");
	edit_free(d);
	/* The file opened again: its first save replaces the old file */
	d = load(P("m.cfg"));
	edit_set(d, 0, "volume = 20");
	CK(edit_save(d, P("m.cfg"), P("data/old"), NULL, old, sizeof old) == EDIT_OK && !strcmp(old, P("m.cfg.old")) &&
	   has(P("m.cfg"), "volume = 20\n") && has(P("m.cfg.old"), "volume = 40\n") && !there(P("m.cfg.2.old")),
	   "opened again and saved: the old file of the save before is replaced by the file as it was now");
	edit_free(d);

	/* A file of the player's own with that name is never overwritten */
	puts_to(P("p.cfg"), "a = 1\n");
	puts_to(P("p.cfg.old"), "the player's own notes\n");
	d = load(P("p.cfg"));
	edit_set(d, 0, "a = 2");
	CK(edit_save(d, P("p.cfg"), P("data/old"), NULL, old, sizeof old) == EDIT_OK && !strcmp(old, P("p.cfg.2.old")) &&
	   has(P("p.cfg.old"), "the player's own notes\n") && has(P("p.cfg.2.old"), "a = 1\n") && has(P("p.cfg"), "a = 2\n"),
	   "a name.old that this editor did not write is somebody's file: left as it is, and the old file goes beside it as name.2.old");
	edit_free(d);
	/* An old file the player changed since is the player's too */
	puts_to(P("m.cfg.old"), "volume = 40\nmy own line\n");
	d = load(P("m.cfg"));
	edit_set(d, 0, "volume = 10");
	CK(!edit_old(P("m.cfg"), P("data/old"), old, sizeof old, &when), "an old file changed since it was written is not known as one: Restore is not offered for it");
	CK(edit_save(d, P("m.cfg"), P("data/old"), NULL, old, sizeof old) == EDIT_OK && !strcmp(old, P("m.cfg.2.old")) &&
	   has(P("m.cfg.old"), "volume = 40\nmy own line\n") && has(P("m.cfg.2.old"), "volume = 20\n"),
	   "and it is not replaced: the next old file goes beside it");
	CK(edit_old(P("m.cfg"), P("data/old"), old, sizeof old, &when) && !strcmp(old, P("m.cfg.2.old")), "which is the file's old one from then on");
	edit_free(d);
	/* With no ledger to read (the app's folder emptied), every old file is somebody's */
	unlink(P("data/old"));
	d = load(P("m.cfg"));
	edit_set(d, 0, "volume = 5");
	CK(edit_save(d, P("m.cfg"), P("data/old"), NULL, old, sizeof old) == EDIT_OK && !strcmp(old, P("m.cfg.3.old")) &&
	   has(P("m.cfg.2.old"), "volume = 20\n") && has(P("m.cfg.3.old"), "volume = 10\n"),
	   "with the ledger gone no old file is known as the editor's, and none is replaced");
	edit_free(d);
}

static void restore(void)
{
	char old[PATH_MAX];
	time_t when;
	edit_doc *d;

	fresh();
	puts_to(P("r.cfg"), "one\n");
	CK(edit_restore(P("r.cfg"), P("data/old"), NULL) == EDIT_E_NO_OLD && has(P("r.cfg"), "one\n"), "Restore with no old file: said, and nothing changed");
	d = load(P("r.cfg"));
	edit_set(d, 0, "two");
	edit_save(d, P("r.cfg"), P("data/old"), NULL, NULL, 0);
	edit_free(d);
	CK(edit_restore(P("r.cfg"), P("data/old"), NULL) == EDIT_OK && has(P("r.cfg"), "one\n") && has(P("r.cfg.old"), "two\n"),
	   "Restore: the old file is the file, and the file of now is the old one");
	CK(edit_old(P("r.cfg"), P("data/old"), old, sizeof old, &when) && edit_restore(P("r.cfg"), P("data/old"), NULL) == EDIT_OK &&
	   has(P("r.cfg"), "two\n") && has(P("r.cfg.old"), "one\n"), "and Restore again puts both back");
}

/* ---- A full card, a place that is kept ---- */

static long long room_now;

static long long small_room(void *ctx, const char *dir)
{
	(void)ctx;
	(void)dir;
	return room_now;
}

static int entries(const char *dir)
{
	char cmd[PATH_MAX + 32];
	FILE *p;
	int n = -1;

	snprintf(cmd, sizeof cmd, "ls -A '%s' | wc -l", dir);
	if ((p = popen(cmd, "r"))) { if (fscanf(p, "%d", &n) != 1) n = -1; pclose(p); }
	return n;
}

static void no_room_and_kept(void)
{
	const fop_hooks full = { .free_bytes = small_room };
	char old[PATH_MAX] = "x";
	edit_doc *d;

	fresh();
	puts_to(P("f.cfg"), "volume = 80\n");
	d = load(P("f.cfg"));
	edit_set(d, 0, "volume = 60");
	room_now = 20;   /* the new file has 12 bytes and its old one 12 */
	CK(edit_save(d, P("f.cfg"), P("data/old"), &full, old, sizeof old) == EDIT_E_ROOM && has(P("f.cfg"), "volume = 80\n") &&
	   entries(root) == 2 && edit_dirty(d), "a card with no room for the file and its old one: said before the first byte, nothing written, the changes still there");
	room_now = 24;
	CK(edit_save(d, P("f.cfg"), P("data/old"), &full, old, sizeof old) == EDIT_OK && has(P("f.cfg"), "volume = 60\n"), "with just the room, it is saved");
	edit_free(d);
	if (geteuid()) {
		mkdir(P("kept"), 0755);
		puts_to(P("kept/k.cfg"), "a = 1\n");
		chmod(P("kept"), 0555);
		d = load(P("kept/k.cfg"));
		edit_set(d, 0, "a = 2");
		CK(edit_save(d, P("kept/k.cfg"), P("data/old"), NULL, NULL, 0) == EDIT_E_KEPT && has(P("kept/k.cfg"), "a = 1\n") && entries(P("kept")) == 1,
		   "a folder that is read only: said as kept, nothing written");
		chmod(P("kept"), 0755);
		edit_free(d);
	} else {
		printf("skip a folder that is read only: root writes anywhere\n");
	}
}

/* ---- A card that fills while a save is written ---- */

static int writes, fail_at;

static ssize_t full_write(void *ctx, int fd, const void *buf, size_t n)
{
	(void)ctx;
	/* A card that is full stays full: every write from that one on */
	if (++writes >= fail_at) {
		errno = ENOSPC;
		return -1;
	}
	return write(fd, buf, n);
}

static void a_card_that_fills(void)
{
	static const char WAS[] = "volume = 80\n", NEW[] = "volume = 60\n";
	const fop_hooks filling = { .write = full_write };
	bool whole = true, clean = true, dirty = true, old_ok = true, said = true;
	int at, steps = 0;

	for (at = 1; at < 20; at++) {
		edit_doc *d;
		edit_err err;

		fresh();
		puts_to(P("c.cfg"), WAS);
		d = load(P("c.cfg"));
		edit_set(d, 0, "volume = 60");
		writes = 0;
		fail_at = at;
		err = edit_save(d, P("c.cfg"), P("data/old"), &filling, NULL, 0);
		if (err == EDIT_OK) {
			steps = at - 1;
			CK(has(P("c.cfg"), NEW) && has(P("c.cfg.old"), WAS), "a save with no write refused: the new file and its old one");
			edit_free(d);
			break;
		}
		said = said && err == EDIT_E_ROOM;
		whole = whole && has(P("c.cfg"), WAS);
		/* The file, perhaps its old one, and the folder of the ledger: never a part */
		clean = clean && fop_sweep_parts(root) == 0 && entries(root) <= 3;
		old_ok = old_ok && (!there(P("c.cfg.old")) || has(P("c.cfg.old"), WAS));
		dirty = dirty && edit_dirty(d) && !strcmp(d->line[0].text, "volume = 60");
		edit_free(d);
	}
	/* The same with an old file of this editor's from an opening before: a
	 * save the card refuses leaves that one too, as it was */
	{
		static const char FIRST[] = "volume = 100\n";
		bool earlier = true, two = true;

		for (at = 1; at < 20; at++) {
			edit_doc *d;
			edit_err err;

			fresh();
			puts_to(P("c.cfg"), FIRST);
			d = load(P("c.cfg"));
			edit_set(d, 0, "volume = 80");
			edit_save(d, P("c.cfg"), P("data/old"), NULL, NULL, 0);
			edit_free(d);
			d = load(P("c.cfg"));
			edit_set(d, 0, "volume = 60");
			writes = 0;
			fail_at = at;
			err = edit_save(d, P("c.cfg"), P("data/old"), &filling, NULL, 0);
			edit_free(d);
			if (err == EDIT_OK) {
				CK(has(P("c.cfg"), NEW) && has(P("c.cfg.old"), WAS) && entries(root) <= 3, "a save over an old file of an opening before, no write refused: the new file, the file as it was its old one, and no third");
				break;
			}
			earlier = earlier && has(P("c.cfg"), WAS) && has(P("c.cfg.old"), FIRST);
			two = two && fop_sweep_parts(root) == 0 && entries(root) <= 3;
		}
		CK(earlier, "a card that fills at each write of a save over an old file of an opening before: the file and that old file are as they were");
		CK(two, "and nothing is left beside them");
	}
	CK(steps >= 2, "a save writes more than once: %d writes that a full card can refuse", steps);
	CK(said, "a card that fills at each write of a save: said as no room");
	CK(whole, "and the file is the one it was, whole");
	CK(clean, "and the part that was being written is removed");
	CK(old_ok, "and an old file with its name is the whole file as it was");
	CK(dirty, "and the lines still have their change");
}

/* ---- A rename the card refuses ---- */

static int renames, refuse_at;
static bool refuse_on;

/* The rename of this number, from 1, is refused, and with `refuse_on` each
 * one after it too. The names a save asks to be free are free here, so any
 * other rename is the plain one. */
static int refused_rename(void *ctx, const char *from, const char *to)
{
	(void)ctx;
	renames++;
	if (refuse_on ? renames >= refuse_at : renames == refuse_at) {
		errno = EIO;
		return -1;
	}
	return rename(from, to);
}

/* Whether the file `name`, or an old file of it, has this text */
static bool on_the_card(const char *name, const char *text)
{
	char old[NAME_MAX + 1], old2[NAME_MAX + 1];

	snprintf(old, sizeof old, "%s.old", name);
	snprintf(old2, sizeof old2, "%s.2.old", name);
	return has(P(name), text) || has(P(old), text) || has(P(old2), text);
}

static void a_rename_that_fails(void)
{
	static const char ONE[] = "one\n", TWO[] = "two\n", THREE[] = "three\n";
	const fop_hooks refusing = { .rename = refused_rename };
	char old[PATH_MAX];
	edit_doc *d;

	/* A restore: the file has the second text and its old file the first */
	for (int on = 0; on < 2; on++) {
		bool texts = true, told = true, known = true, two = true, again = true;
		int at, steps = 0;

		refuse_on = on;
		for (at = 1; at < 20; at++) {
			edit_err err;
			bool back;

			fresh();
			puts_to(P("r.cfg"), ONE);
			d = load(P("r.cfg"));
			edit_set(d, 0, "two");
			edit_save(d, P("r.cfg"), P("data/old"), NULL, NULL, 0);
			edit_free(d);
			renames = 0;
			refuse_at = at;
			err = edit_restore(P("r.cfg"), P("data/old"), &refusing);
			if (renames < at) {
				steps = at - 1;
				CK(err == EDIT_OK && has(P("r.cfg"), ONE) && has(P("r.cfg.old"), TWO), "a restore with no rename refused: the two texts have changed places");
				break;
			}
			back = has(P("r.cfg"), ONE);
			/* The answer is about the file: restored, or as it was */
			told = told && (back ? err == EDIT_OK : err != EDIT_OK && has(P("r.cfg"), TWO));
			texts = texts && fop_sweep_parts(root) == 0 && on_the_card("r.cfg", ONE) && on_the_card("r.cfg", TWO);
			/* A card that refuses every rename from here on takes no
			 * ledger either */
			if (on) continue;
			known = known && edit_old(P("r.cfg"), P("data/old"), old, sizeof old, NULL) && has(old, back ? TWO : ONE);
			edit_settle(P("r.cfg"), P("data/old"));
			two = two && entries(root) == 3 && on_the_card("r.cfg", ONE) && on_the_card("r.cfg", TWO);
			again = again && edit_restore(P("r.cfg"), P("data/old"), NULL) == EDIT_OK && has(P("r.cfg"), back ? TWO : ONE) &&
			        on_the_card("r.cfg", back ? ONE : TWO);
		}
		/* Its own three, and the ledger's two */
		CK(steps >= 5, "a restore gives a name more than once: %d renames that a card can refuse", steps);
		CK(texts, "%s of a restore refused: both texts are on the card under names of their own, and no part is left", on ? "each rename from any one on" : "each rename");
		CK(told, "and Restore says it is done where the file is the old text, and that it is not where the file is as it was");
		if (on) continue;
		CK(known, "and the old file the ledger knows is the other text, not the one the file has");
		CK(two, "and the next opening of the file leaves the two texts and no third file");
		CK(again, "and Restore after that brings the other text back");
	}

	/* A save over an old file of an opening before: three texts */
	{
		bool as_it_was = true, saved = true;
		int at, steps = 0;

		refuse_on = false;
		for (at = 1; at < 20; at++) {
			edit_err err;

			fresh();
			puts_to(P("s.cfg"), ONE);
			d = load(P("s.cfg"));
			edit_set(d, 0, "two");
			edit_save(d, P("s.cfg"), P("data/old"), NULL, NULL, 0);
			edit_free(d);
			d = load(P("s.cfg"));
			edit_set(d, 0, "three");
			renames = 0;
			refuse_at = at;
			err = edit_save(d, P("s.cfg"), P("data/old"), &refusing, NULL, 0);
			if (err == EDIT_OK) saved = saved && has(P("s.cfg"), THREE) && has(P("s.cfg.old"), TWO) && entries(root) == 3 && !edit_dirty(d);
			else as_it_was = as_it_was && has(P("s.cfg"), TWO) && has(P("s.cfg.old"), ONE) && entries(root) == 3 && edit_dirty(d) &&
			                 edit_old(P("s.cfg"), P("data/old"), old, sizeof old, NULL) && !strcmp(old, P("s.cfg.old"));
			edit_free(d);
			if (renames < at) { steps = at - 1; break; }
		}
		CK(steps >= 4, "a save over an old file of an opening before gives a name more than once: %d renames that a card can refuse", steps);
		CK(as_it_was, "a rename refused that ends such a save: the file, its old file and the ledger's word for it are as they were, the change still in the lines");
		CK(saved, "and one that does not end it leaves the new file and the file as it was beside it");
	}
}

/* ---- A folder the card does not confirm ---- */

static int syncs, unconfirmed_at, unconfirmed_as;

/* The fsync of the file's folder of this number, from 1, fails. The
 * ledger's folder is the app's own and is not counted. */
static int unconfirmed_sync(void *ctx, const char *dir)
{
	(void)ctx;
	if (strcmp(dir, root) || ++syncs != unconfirmed_at) return 0;
	errno = unconfirmed_as;
	return -1;
}

/* A name in a folder is on the card once the folder is (fsync(2)): until
 * the card says so, the file may be the one of before again after a power
 * loss, and a save is not done */
static void a_folder_not_confirmed(void)
{
	static const char ONE[] = "one\n", TWO[] = "two\n", THREE[] = "three\n";
	const fop_hooks hooks = { .sync = unconfirmed_sync };
	char old[PATH_MAX], copy[PATH_MAX];
	bool said = true, texts = true, dirty = true, again = true;
	int at, steps = 0;
	edit_doc *d;

	unconfirmed_as = EIO;
	/* A save over an old file of an opening before: three texts */
	for (at = 1; at < 20; at++) {
		edit_err err;

		fresh();
		puts_to(P("s.cfg"), ONE);
		d = load(P("s.cfg"));
		edit_set(d, 0, "two");
		edit_save(d, P("s.cfg"), P("data/old"), NULL, NULL, 0);
		edit_free(d);
		d = load(P("s.cfg"));
		edit_set(d, 0, "three");
		syncs = 0;
		unconfirmed_at = at;
		err = edit_save(d, P("s.cfg"), P("data/old"), &hooks, NULL, 0);
		if (syncs < at) {
			steps = at - 1;
			CK(err == EDIT_OK && !edit_dirty(d) && has(P("s.cfg"), THREE) && has(P("s.cfg.old"), TWO) && entries(root) == 3,
			   "a save whose every folder sync is confirmed: done, the new file and the file as it was");
			edit_free(d);
			break;
		}
		said = said && err != EDIT_OK;
		dirty = dirty && edit_dirty(d) && edit_changes(d) >= 1 && !strcmp(d->line[0].text, "three") && !edit_stale(d, P("s.cfg"));
		/* The file and the one it was; and the old file of before, which
		 * goes only once the new file is confirmed: the last sync is that
		 * removal's own */
		texts = texts && fop_sweep_parts(root) == 0 &&
		        ((has(P("s.cfg"), TWO) && has(P("s.cfg.old"), ONE) && entries(root) == 3) ||
		         (has(P("s.cfg"), THREE) && has(P("s.cfg.old"), TWO) && (at == 3 || on_the_card("s.cfg", ONE))));
		again = again && edit_save(d, P("s.cfg"), P("data/old"), NULL, NULL, 0) == EDIT_OK && !edit_dirty(d) && has(P("s.cfg"), THREE) &&
		        has(P("s.cfg.old"), TWO);
		edit_free(d);
	}
	CK(steps == 3, "a save puts the file's folder on the card after each change of a name in it: %d times", steps);
	CK(said, "a folder the card does not confirm at any of them: the save does not say it is done");
	CK(dirty, "and the lines are still to be saved, and the file is not taken for one another program wrote");
	CK(texts, "and the file as it was is on the card, as the file or as its old file, and an old file of before is there until the new file is confirmed");
	CK(again, "and Save again, with a card that confirms it, is done");

	/* A save that keeps no old file: one name, one sync */
	fresh();
	puts_to(P("s.cfg"), ONE);
	d = load(P("s.cfg"));
	edit_set(d, 0, "two");
	edit_save(d, P("s.cfg"), P("data/old"), NULL, NULL, 0);
	edit_set(d, 0, "three");
	syncs = 0;
	unconfirmed_at = 1;
	CK(edit_save(d, P("s.cfg"), P("data/old"), &hooks, NULL, 0) != EDIT_OK && edit_dirty(d) && has(P("s.cfg"), THREE) && has(P("s.cfg.old"), ONE),
	   "a later save of the same opening, not confirmed: not said to be done, and the lines are still to be saved");
	/* A driver that has no fsync for a folder: there is nothing to ask it */
	syncs = 0;
	unconfirmed_as = EINVAL;
	CK(edit_save(d, P("s.cfg"), P("data/old"), &hooks, NULL, 0) == EDIT_OK && syncs == 1 && !edit_dirty(d), "a card whose folders have no sync of their own: the save is done");
	edit_free(d);
	unconfirmed_as = EIO;

	/* A copy beside the file */
	fresh();
	puts_to(P("c.cfg"), ONE);
	d = load(P("c.cfg"));
	edit_set(d, 0, "two");
	syncs = 0;
	unconfirmed_at = 1;
	CK(edit_save_copy(d, P("c.cfg"), &hooks, copy, sizeof copy) != EDIT_OK && !strcmp(copy, P("c 2.cfg")) && has(P("c 2.cfg"), TWO) &&
	   has(P("c.cfg"), ONE) && edit_dirty(d) && !edit_stale(d, copy),
	   "a copy the card does not confirm: not said to be done, its name is given, and its lines are still to be saved");
	CK(edit_save(d, P("c 2.cfg"), P("data/old"), NULL, NULL, 0) == EDIT_OK && !edit_dirty(d) && has(P("c 2.cfg"), TWO) && entries(root) == 3,
	   "and a save of it that is confirmed is done, with no third file");
	edit_free(d);

	/* A restore: the file has the second text and its old file the first */
	said = texts = again = true;
	steps = 0;
	for (at = 1; at < 20; at++) {
		edit_err err;
		bool back;

		fresh();
		puts_to(P("r.cfg"), ONE);
		d = load(P("r.cfg"));
		edit_set(d, 0, "two");
		edit_save(d, P("r.cfg"), P("data/old"), NULL, NULL, 0);
		edit_free(d);
		syncs = 0;
		unconfirmed_at = at;
		err = edit_restore(P("r.cfg"), P("data/old"), &hooks);
		if (syncs < at) { steps = at - 1; break; }
		said = said && err != EDIT_OK;
		back = has(P("r.cfg"), ONE);
		texts = texts && fop_sweep_parts(root) == 0 && on_the_card("r.cfg", ONE) && on_the_card("r.cfg", TWO) &&
		        edit_old(P("r.cfg"), P("data/old"), old, sizeof old, NULL) && has(old, back ? TWO : ONE);
		edit_settle(P("r.cfg"), P("data/old"));
		again = again && entries(root) == 3 && edit_restore(P("r.cfg"), P("data/old"), NULL) == EDIT_OK && has(P("r.cfg"), back ? TWO : ONE) &&
		        on_the_card("r.cfg", back ? ONE : TWO);
	}
	CK(steps == 3, "a restore puts the folder on the card after each change of a name in it: %d times", steps);
	CK(said, "a folder the card does not confirm at any of them: the restore does not say it is done");
	CK(texts, "and both texts are on the card, and the ledger knows the one the file has not");
	CK(again, "and the next opening leaves the two and no third file, and Restore after that brings the other text back");
}

/* ---- What follows each rename ----
 *
 * FAT writes a new name empty, and its clusters and size with the file
 * itself: a folder that is put on the card before the file it has a new name
 * for has an empty file there, and the old name's removal with it. So at each
 * sync of a folder, every name given in it since is one whose file was synced
 * by that name, and at the end none is left that was not. */

static char given[8][PATH_MAX];   /* names given, their files not synced since */
static int ngiven, too_early, file_syncs, unsynced_at, rename_no, rename_refused;

static void given_drop(const char *path)
{
	for (int i = 0; i < ngiven; i++)
		if (!strcmp(given[i], path)) {
			memmove(given[i], given[i + 1], sizeof given[0] * (size_t)(--ngiven - i));
			return;
		}
}

/* How many of them are there still: a part or an old file that was removed
 * has nothing to put on the card */
static int given_left(const char *dir)
{
	int n = 0;

	for (int i = 0; i < ngiven; i++) {
		const size_t len = dir ? strlen(dir) : 0;

		n += there(given[i]) && (!dir || (!strncmp(given[i], dir, len) && given[i][len] == '/' && !strchr(given[i] + len + 1, '/')));
	}
	return n;
}

static int order_rename(void *ctx, const char *from, const char *to)
{
	(void)ctx;
	if (++rename_no == rename_refused) {
		errno = EIO;
		return -1;
	}
	if (rename(from, to)) return -1;
	given_drop(from);
	given_drop(to);
	if (ngiven == 7) { printf("FAILED the check itself: too many names\n"); exit(2); }
	snprintf(given[ngiven++], PATH_MAX, "%s", to);
	return 0;
}

/* The sync of the file of this number, from 1, is refused. The ledger, in
 * the app's own folder, is not counted. */
static int order_entry(void *ctx, const char *path)
{
	(void)ctx;
	if (strstr(path, "/data/") || ++file_syncs != unsynced_at) {
		given_drop(path);
		return 0;
	}
	errno = EIO;
	return -1;
}

static int order_sync(void *ctx, const char *dir)
{
	(void)ctx;
	too_early += given_left(dir);
	if (strcmp(dir, root) || ++syncs != unconfirmed_at) return 0;
	errno = EIO;
	return -1;
}

static void order_begin(void)
{
	ngiven = too_early = file_syncs = unsynced_at = rename_no = rename_refused = syncs = unconfirmed_at = 0;
}

static void each_name_is_confirmed(void)
{
	static const char ONE[] = "one\n", TWO[] = "two\n", THREE[] = "three\n";
	static const char *const WHAT[] = { "a save", "a copy", "a restore" };
	static const char *const FAULT[] = { "with no fault", "with each rename refused in turn", "with each folder's sync refused in turn",
	                                     "with each file's own sync refused in turn" };
	const fop_hooks hooks = { .rename = order_rename, .sync = order_sync, .sync_entry = order_entry };

	unconfirmed_as = EIO;
	for (int what = 0; what < 3; what++) {
		for (int fault = 0; fault < 4; fault++) {
			bool order = true, left = true, told = true, texts = true, met = true;
			int steps = 0;

			for (int at = 1; at < 20 && met; at++) {
				char copy[PATH_MAX];
				edit_err err;
				edit_doc *d;

				/* The file with the second text, its old file with the first */
				fresh();
				puts_to(P("s.cfg"), ONE);
				d = load(P("s.cfg"));
				edit_set(d, 0, "two");
				edit_save(d, P("s.cfg"), P("data/old"), NULL, NULL, 0);
				edit_free(d);
				d = load(P("s.cfg"));
				edit_set(d, 0, "three");
				order_begin();
				if (fault == 1) rename_refused = at;
				if (fault == 2) unconfirmed_at = at;
				if (fault == 3) unsynced_at = at;
				err = what == 0 ? edit_save(d, P("s.cfg"), P("data/old"), &hooks, NULL, 0) :
				      what == 1 ? edit_save_copy(d, P("s.cfg"), &hooks, copy, sizeof copy) : edit_restore(P("s.cfg"), P("data/old"), &hooks);
				met = (fault == 1 && rename_no >= at) || (fault == 2 && syncs >= at) || (fault == 3 && file_syncs >= at);
				if (met) steps++;
				order = order && !too_early;
				/* A file whose own sync is refused stays one that was not synced */
				left = left && (given_left(NULL) == 0 || (fault == 3 && met));
				if (fault == 0 || !met) told = told && err == EDIT_OK;
				else if (fault > 1) told = told && err != EDIT_OK && (what == 2 || edit_dirty(d));
				texts = texts && fop_sweep_parts(root) == 0 && on_the_card("s.cfg", TWO) && (what == 0 || on_the_card("s.cfg", ONE)) &&
				        (err != EDIT_OK || (what == 0 ? has(P("s.cfg"), THREE) : what == 1 ? has(P("s 2.cfg"), THREE) : has(P("s.cfg"), ONE)));
				edit_free(d);
			}
			CK(order, "%s %s: no folder is put on the card before the file it has a new name for", WHAT[what], FAULT[fault]);
			CK(left, "%s %s: no name is left whose file was not put on the card", WHAT[what], FAULT[fault]);
			CK(told && texts, "%s %s: done is said only where it is, and the texts are on the card", WHAT[what], FAULT[fault]);
			CK(fault == 0 || steps >= 1, "%s %s: there is one to refuse", WHAT[what], FAULT[fault]);
		}
	}
	order_begin();
}

/* ---- A file under two names ----
 *
 * What the power leaves of a rename, a link here (fops-check.c has why): a
 * save and a restore write over the file's name, and a save removes an old
 * file, so a second name of either is put aside first. */
static void a_second_name(void)
{
	static const char ONE[] = "one\n", TWO[] = "two\n", THREE[] = "three\n";
	edit_doc *d;

	fresh();
	puts_to(P("s.cfg"), ONE);
	if (link(P("s.cfg"), P(FOP_PART_PREFIX "111111"))) { perror("link"); exit(2); }
	d = load(P("s.cfg"));
	edit_set(d, 0, "two");
	CK(edit_save(d, P("s.cfg"), P("data/old"), NULL, NULL, 0) == EDIT_OK && has(P("s.cfg"), TWO) && has(P("s.cfg.old"), ONE) &&
	   has(P(".s.cfg.zyperos-kept"), ONE) && has(P(".s.cfg.zyperos-kept2"), ONE) && !there(P(FOP_PART_PREFIX "111111")),
	   "a save over a file with a part that can be its second name: the part is put aside first, and then the file, which is not written over");
	edit_free(d);
	if (link(P("s.cfg"), P(FOP_PART_PREFIX "222222"))) { perror("link"); exit(2); }
	CK(edit_restore(P("s.cfg"), P("data/old"), NULL) == EDIT_OK && has(P("s.cfg"), ONE) && has(P(".s.cfg.zyperos-kept3"), TWO) &&
	   has(P(".s.cfg.zyperos-kept4"), TWO) && !there(P(FOP_PART_PREFIX "222222")), "and a restore");
	/* The second name put aside before, and no part to say so */
	fresh();
	puts_to(P("s.cfg"), ONE);
	if (link(P("s.cfg"), P(".s.cfg.zyperos-kept"))) { perror("link"); exit(2); }
	d = load(P("s.cfg"));
	edit_set(d, 0, "two");
	CK(edit_save(d, P("s.cfg"), P("data/old"), NULL, NULL, 0) == EDIT_OK && has(P("s.cfg"), TWO) && has(P("s.cfg.old"), ONE) &&
	   has(P(".s.cfg.zyperos-kept"), ONE) && has(P(".s.cfg.zyperos-kept2"), ONE),
	   "a save over a file whose second name was put aside before: the file is put aside too, and nothing of the two is freed");
	edit_free(d);
	/* An old file that was stepping aside for a save as the power went */
	fresh();
	puts_to(P("s.cfg"), ONE);
	d = load(P("s.cfg"));
	edit_set(d, 0, "two");
	edit_save(d, P("s.cfg"), P("data/old"), NULL, NULL, 0);
	edit_free(d);
	if (link(P("s.cfg.old"), P("s.cfg.2.old"))) { perror("link"); exit(2); }
	d = load(P("s.cfg"));
	edit_set(d, 0, "three");
	CK(edit_save(d, P("s.cfg"), P("data/old"), NULL, NULL, 0) == EDIT_OK && has(P("s.cfg"), THREE) && has(P("s.cfg.old"), TWO) &&
	   has(P("s.cfg.2.old"), ONE) && has(P(".s.cfg.2.old.zyperos-kept"), ONE) && !there(P("s.cfg.3.old")),
	   "an old file that can be another old file's second name: put aside by the save that replaces it, and not removed");
	edit_free(d);
}

/* ---- A file changed on the card while it is open ---- */

static void changed_by_another(void)
{
	char copy[PATH_MAX] = "", old[PATH_MAX];
	edit_doc *d;

	fresh();
	puts_to(P("t.cfg"), "a = 1\nb = 2\n");
	d = load(P("t.cfg"));
	CK(!edit_stale(d, P("t.cfg")), "a file just opened is the card's");
	edit_set(d, 0, "a = 10");
	CK(!edit_stale(d, P("t.cfg")), "lines changed here do not make the card's file another");
	/* File Transfer puts another file there */
	puts_to(P("t.cfg"), "a = 1\nb = 2\nc = 3\n");
	CK(edit_stale(d, P("t.cfg")), "a file that another program wrote since it was opened is not the one that was opened");
	CK(edit_save_copy(d, P("t.cfg"), NULL, copy, sizeof copy) == EDIT_OK && !strcmp(copy, P("t 2.cfg")) &&
	   has(P("t 2.cfg"), "a = 10\nb = 2\n") && has(P("t.cfg"), "a = 1\nb = 2\nc = 3\n") && !edit_dirty(d),
	   "Save a Copy: the lines go to a free name beside the file, and the file the other program wrote is as it wrote it");
	CK(!edit_stale(d, copy) && !there(P("t.cfg.old")) && !there(P("t 2.cfg.old")), "the copy is the file that is open now, and no old file was made for a file that is new");
	edit_set(d, 1, "b = 20");
	puts_to(P("t 3.cfg"), "somebody's\n");
	CK(edit_save(d, copy, P("data/old"), NULL, old, sizeof old) == EDIT_OK && has(P("t 2.cfg"), "a = 10\nb = 20\n") && !*old,
	   "and a save goes to the copy from then on");
	edit_free(d);

	/* Replace: an ordinary save, and what the other program wrote is the old file */
	d = load(P("t.cfg"));
	edit_set(d, 0, "a = 100");
	puts_to(P("t.cfg"), "theirs\n");
	CK(edit_stale(d, P("t.cfg")) && edit_save(d, P("t.cfg"), P("data/old"), NULL, old, sizeof old) == EDIT_OK &&
	   has(P("t.cfg"), "a = 100\nb = 2\nc = 3\n") && has(P("t.cfg.old"), "theirs\n") && !edit_stale(d, P("t.cfg")),
	   "a save over a file another program wrote keeps that file as the old one: nothing of it is lost, and the file is the card's again");
	edit_free(d);
	/* After a save of this opening, which has its old file: what another
	 * program writes then is kept too, beside that old file and not over it */
	fresh();
	puts_to(P("k.cfg"), "first\n");
	d = load(P("k.cfg"));
	edit_set(d, 0, "second");
	edit_save(d, P("k.cfg"), P("data/old"), NULL, NULL, 0);
	edit_set(d, 0, "third");
	puts_to(P("k.cfg"), "theirs, after a save\n");
	CK(edit_stale(d, P("k.cfg")) && edit_save(d, P("k.cfg"), P("data/old"), NULL, old, sizeof old) == EDIT_OK && has(P("k.cfg"), "third\n") &&
	   has(P("k.cfg.old"), "first\n") && !strcmp(old, P("k.cfg.2.old")) && has(P("k.cfg.2.old"), "theirs, after a save\n"),
	   "a file another program wrote after this opening's first save: a save over it keeps it as an old file of its own, and the opening's old file stays");
	/* And after Save a Copy, on the copy */
	puts_to(P("k.cfg"), "theirs again\n");
	edit_set(d, 0, "fourth");
	CK(edit_save_copy(d, P("k.cfg"), NULL, copy, sizeof copy) == EDIT_OK && !strcmp(copy, P("k 2.cfg")), "a copy of it");
	edit_set(d, 0, "fifth");
	puts_to(P("k 2.cfg"), "theirs, in the copy\n");
	CK(edit_save(d, copy, P("data/old"), NULL, old, sizeof old) == EDIT_OK && has(P("k 2.cfg"), "fifth\n") && !strcmp(old, P("k 2.cfg.old")) &&
	   has(P("k 2.cfg.old"), "theirs, in the copy\n") && has(P("k.cfg"), "theirs again\n"),
	   "and what another program writes into the copy is kept as the copy's old file by the save over it");
	edit_free(d);
	fresh();
	puts_to(P("t.cfg"), "a = 100\nb = 2\nc = 3\n");
	puts_to(P("t 2.cfg"), "a = 10\nb = 20\n");
	puts_to(P("t 3.cfg"), "somebody's\n");
	/* A copy never lands on a name that is taken */
	d = load(P("t.cfg"));
	edit_set(d, 0, "x");
	CK(edit_save_copy(d, P("t.cfg"), NULL, copy, sizeof copy) == EDIT_OK && !strcmp(copy, P("t 4.cfg")) && has(P("t 3.cfg"), "somebody's\n") &&
	   has(P("t 2.cfg"), "a = 10\nb = 20\n"), "a second copy takes the next free name, and the names that are taken are left alone");
	unlink(P("t.cfg"));
	CK(!edit_stale(d, P("t.cfg")), "a file that is gone is not one another program changed: a save writes it anew");
	edit_free(d);
}

/* ---- A copy of lines that are not saved ---- */

/* The power gone at a step, in a child */
static int stop_at, ticks;

static void power(void *ctx)
{
	(void)ctx;
	if (++ticks == stop_at) _exit(0);
}

/* Whether the copy at `path` is there and is the text `want`, of the file
 * `of` with the lines `card`: read as the app reads it, and then saved to a
 * file of its own, which is held to the bytes */
static bool kept_is(const char *path, const char *of, const edit_doc *card, const char *want, size_t n, int line, bool other)
{
	edit_doc *d = NULL;
	bool changed = !other, same;
	int cur = -1;

	if (edit_kept_read(path, of, card, &d, &cur, &changed) != EDIT_OK || !d) return false;
	unlink(P("read.txt"));
	same = edit_dirty(d) && !d->nundo && cur == line && changed == other &&
	       edit_save(d, P("read.txt"), P("data/old"), NULL, NULL, 0) == EDIT_OK && is(P("read.txt"), want, n);
	edit_free(d);
	unlink(P("read.txt"));
	return same;
}

static edit_err keep(const char *path, const char *of, const edit_doc *d, int cur, const fop_hooks *hooks)
{
	size_t n = 0;
	char *bytes = edit_kept_make(d, of, cur, &n);
	const edit_err err = bytes ? edit_kept_write(path, bytes, n, hooks) : EDIT_E_MEMORY;

	free(bytes);
	return err;
}

/* A write of a copy in a child that dies at its `at`-th step: true where it
 * got to its end */
static bool kept_cut(int at, const char *path, const char *of, const edit_doc *d)
{
	const fop_hooks hooks = { .tick = power };
	int status = 0;
	pid_t pid = fork();

	if (pid < 0) { perror("fork"); exit(2); }
	if (!pid) {
		stop_at = at;
		ticks = 0;
		_exit(keep(path, of, d, 0, &hooks) == EDIT_OK ? 7 : 9);
	}
	waitpid(pid, &status, 0);
	return WIFEXITED(status) && WEXITSTATUS(status) != 0;
}

static void a_copy_of_the_lines(void)
{
	static const struct { const char *what, *was, *now; size_t was_n, now_n; } F[] = {
		{ "Unix ends", "a = 1\nb = 2\n", "a = 1\nmore\n", 12, 11 },
		{ "Windows ends and UTF-8's mark", "\xEF\xBB\xBF" "a = 1\r\nb = 2\r\n", "\xEF\xBB\xBF" "a = 1\r\nmore\r\n", 17, 16 },
		{ "an old Mac's ends", "a\rb\r", "a\rmore\r", 4, 7 },
		{ "mixed ends", "a\r\nb\nc\r", "a\r\nmore\nc\r", 7, 10 },
		{ "no end after the last line", "a\nb", "a\nmore", 3, 6 },
	};
	static const char ONE[] = "one\ntwo\nthree\n", TWO[] = "one\nmore\nthree\n", THREE[] = "one\nagain\nthree\n";
	const fop_hooks refusing = { .rename = refused_rename }, unconfirmed = { .rename = order_rename, .sync = order_sync, .sync_entry = order_entry },
	                small = { .free_bytes = small_room }, full = { .write = full_write };
	char kept[PATH_MAX], other[PATH_MAX];
	edit_doc *d, *card, *got = NULL;
	bool changed, whole = true, refused = true;
	char *bytes;
	size_t n;
	int cur, steps = 0;

	for (size_t i = 0; i < sizeof F / sizeof *F; i++) {
		fresh();
		put(P("f.cfg"), F[i].was, F[i].was_n);
		edit_kept_name(P("data"), P("f.cfg"), kept, sizeof kept);
		card = load(P("f.cfg"));
		d = load(P("f.cfg"));
		edit_set(d, 1, "more");
		CK(keep(kept, P("f.cfg"), d, 1, NULL) == EDIT_OK && kept_is(kept, P("f.cfg"), card, F[i].now, F[i].now_n, 1, false),
		   "a copy of changed lines with %s: read back byte for byte, still to be saved, with the cursor's line", F[i].what);
		CK(is(P("f.cfg"), F[i].was, F[i].was_n) && fop_sweep_parts(P("data")) == 0, "and the file is as it was, with no part left");
		edit_free(d);
		edit_free(card);
	}

	/* Which lines are changed, and the file another program wrote since */
	fresh();
	puts_to(P("k.cfg"), ONE);
	edit_kept_name(P("data"), P("k.cfg"), kept, sizeof kept);
	edit_kept_name(P("data"), P("k2.cfg"), other, sizeof other);
	CK(strcmp(kept, other) && !strncmp(kept, P("data/" EDIT_KEPT), strlen(P("data/" EDIT_KEPT))), "each file has a copy of its own name in the app's folder");
	card = load(P("k.cfg"));
	d = load(P("k.cfg"));
	edit_set(d, 1, "more");
	keep(kept, P("k.cfg"), d, 0, NULL);
	CK(edit_kept_read(kept, P("k.cfg"), card, &got, &cur, &changed) == EDIT_OK && got->line[1].changed && !got->line[0].changed && !got->line[2].changed &&
	   edit_changes(got) == 1 && !edit_stale(got, P("k.cfg")), "the line that is not the file's is marked as changed, and no other");
	edit_free(got);
	got = NULL;
	edit_insert(d, 1, "new");
	keep(kept, P("k.cfg"), d, 0, NULL);
	CK(edit_kept_read(kept, P("k.cfg"), card, &got, &cur, &changed) == EDIT_OK && got->n == 4 && !got->line[0].changed && got->line[1].changed &&
	   got->line[2].changed && !got->line[3].changed, "and with a line more than the file has, those between what is the same at both ends");
	edit_free(got);
	got = NULL;
	edit_undo(d, &cur);
	keep(kept, P("k.cfg"), d, 0, NULL);
	edit_free(card);
	puts_to(P("k.cfg"), "theirs\n");
	card = load(P("k.cfg"));
	CK(kept_is(kept, P("k.cfg"), card, TWO, strlen(TWO), 0, true), "a file that another program wrote since: said, and the lines are the copy's");
	CK(edit_kept_read(kept, P("k.cfg"), card, &got, &cur, &changed) == EDIT_OK && edit_stale(got, P("k.cfg")), "and a save of them asks first, as over any such file");
	edit_free(got);
	got = NULL;
	edit_free(card);
	puts_to(P("k.cfg"), ONE);
	card = load(P("k.cfg"));
	CK(edit_kept_read(kept, P("k2.cfg"), card, &got, &cur, &changed) == EDIT_E_GONE && there(kept), "a copy of another file is not this one's, and stays");

	/* What stops a write leaves the copy that was there, or the new one */
	edit_free(d);
	d = load(P("k.cfg"));
	edit_set(d, 1, "again");
	room_now = 20;
	CK(keep(kept, P("k.cfg"), d, 2, &small) == EDIT_E_ROOM && kept_is(kept, P("k.cfg"), card, TWO, strlen(TWO), 0, false),
	   "no room for a copy: told, and the one that was there is whole");
	writes = 0;
	fail_at = 1;
	CK(keep(kept, P("k.cfg"), d, 2, &full) != EDIT_OK && kept_is(kept, P("k.cfg"), card, TWO, strlen(TWO), 0, false) && fop_sweep_parts(P("data")) == 0,
	   "a write that fails: the same, and no part left");
	fail_at = 0;
	renames = 0;
	refuse_at = 1;
	refuse_on = false;
	CK(keep(kept, P("k.cfg"), d, 2, &refusing) != EDIT_OK && kept_is(kept, P("k.cfg"), card, TWO, strlen(TWO), 0, false) && fop_sweep_parts(P("data")) == 0,
	   "a rename that is refused: the same");
	order_begin();
	CK(keep(kept, P("k.cfg"), d, 2, &unconfirmed) == EDIT_OK && !too_early && kept_is(kept, P("k.cfg"), card, THREE, strlen(THREE), 2, false),
	   "a write that nothing stops: the new copy in its place");
	for (int at = 1; at < 40; at++) {
		bool ended;

		edit_kept_remove(kept, NULL);
		edit_free(d);
		d = load(P("k.cfg"));
		edit_set(d, 1, "more");
		keep(kept, P("k.cfg"), d, 0, NULL);
		edit_set(d, 1, "again");
		ended = kept_cut(at, kept, P("k.cfg"), d);
		whole = whole && (kept_is(kept, P("k.cfg"), card, TWO, strlen(TWO), 0, false) || kept_is(kept, P("k.cfg"), card, THREE, strlen(THREE), 0, false));
		fop_sweep_parts(P("data"));
		if (ended) { steps = at - 1; break; }
	}
	CK(steps >= 3, "a write of a copy has steps to stop at: %d", steps);
	CK(whole, "the power gone at each of them: the copy that was there or the new one, whole");

	/* A copy that is not whole is none, and goes */
	bytes = edit_kept_make(d, P("k.cfg"), 0, &n);
	for (size_t cut = 0; bytes && cut < n; cut++) {
		put(kept, bytes, cut);
		refused = refused && edit_kept_read(kept, P("k.cfg"), card, &got, &cur, &changed) == EDIT_E_GONE && !got && !there(kept);
		bytes[cut] ^= 1;
		put(kept, bytes, n);
		bytes[cut] ^= 1;
		refused = refused && edit_kept_read(kept, P("k.cfg"), card, &got, &cur, &changed) == EDIT_E_GONE && !got && !there(kept);
	}
	CK(bytes && n > strlen(THREE) && refused, "a copy cut short at any byte, or with any one byte another: refused and removed");
	free(bytes);

	/* The file has the text already: nothing of it is to be saved */
	keep(kept, P("k.cfg"), d, 0, NULL);
	edit_free(card);
	puts_to(P("k.cfg"), THREE);
	card = load(P("k.cfg"));
	CK(there(kept) && edit_kept_read(kept, P("k.cfg"), card, &got, &cur, &changed) == EDIT_E_GONE && !there(kept), "a copy of what the file has now is removed, and is none");
	keep(kept, P("k.cfg"), d, 0, NULL);
	edit_kept_remove(kept, NULL);
	CK(!there(kept), "and one that is removed is gone");
	edit_free(card);
	edit_free(d);
}

/* ---- The power, at every step ---- */

/* A save or a restore in a child that dies at its `at`-th step, as the
 * power does: true where it got to its end before that */
static bool cut(int at, bool restoring, const char *path)
{
	const fop_hooks hooks = { .tick = power };
	int status = 0;
	pid_t pid = fork();

	if (pid < 0) { perror("fork"); exit(2); }
	if (!pid) {
		edit_doc *d;

		stop_at = at;
		ticks = 0;
		if (restoring) _exit(edit_restore(path, P("data/old"), &hooks) == EDIT_OK ? 7 : 9);
		d = load(path);
		edit_set(d, 0, "volume = 60");
		edit_insert(d, 1, "added = yes");
		_exit(edit_save(d, path, P("data/old"), &hooks, NULL, 0) == EDIT_OK ? 7 : 9);
	}
	waitpid(pid, &status, 0);
	if (WIFEXITED(status) && WEXITSTATUS(status) == 9) { fails++; printf("FAILED: a save or a restore with no fault did not end well\n"); }
	return WIFEXITED(status) && WEXITSTATUS(status) == 7;
}

static void the_power(void)
{
	static const char WAS[] = "volume = 80\r\nmusic = on\r\n", NEW[] = "volume = 60\r\nadded = yes\r\nmusic = on\r\n";
	static const char MINE[] = "the player's own\n";
	bool whole = true, mine = true, loads = true, old_ok = true;
	int at, steps = 0, parts;

	for (at = 1; at < 200; at++) {
		edit_doc *d = NULL;
		bool ended;

		fresh();
		puts_to(P("s.cfg"), WAS);
		puts_to(P("s.cfg.old"), MINE);
		ended = cut(at, false, P("s.cfg"));
		/* The handheld starts again: the file is the one it was or the new one */
		whole = whole && (has(P("s.cfg"), WAS) || has(P("s.cfg"), NEW));
		mine = mine && has(P("s.cfg.old"), MINE);
		/* An old file with its name is whole: the file as it was, never a part of it */
		old_ok = old_ok && (!there(P("s.cfg.2.old")) || has(P("s.cfg.2.old"), WAS));
		loads = loads && edit_load(P("s.cfg"), &d) == EDIT_OK;
		edit_free(d);
		parts = fop_sweep_parts(root);
		if (ended) { steps = at - 1; CK(parts == 0 && has(P("s.cfg"), NEW) && has(P("s.cfg.2.old"), WAS), "a save that ran to its end: the new file, its old one, no part left"); break; }
		if (entries(root) > 4) whole = false;   /* s.cfg, s.cfg.old, s.cfg.2.old, data */
	}
	CK(steps >= 6, "a save has steps to stop at: %d", steps);
	CK(whole, "the power gone at each of a save's %d steps: the file is the one it was or the new one, whole, and what is left over goes with the parts", steps);
	CK(mine, "and the player's own file beside it is as it was at each of them");
	CK(old_ok, "and an old file that has its name is the whole file as it was");
	CK(loads, "and the file opens again after each of them");

	/* Restore */
	whole = mine = old_ok = true;
	steps = 0;
	bool newest = true, settled = true;
	for (at = 1; at < 200; at++) {
		edit_doc *d;
		bool ended;

		fresh();
		puts_to(P("s.cfg"), WAS);
		puts_to(P("other.txt"), MINE);
		d = load(P("s.cfg"));
		edit_set(d, 0, "volume = 60");
		edit_insert(d, 1, "added = yes");
		edit_save(d, P("s.cfg"), P("data/old"), NULL, NULL, 0);
		edit_free(d);
		ended = cut(at, true, P("s.cfg"));
		whole = whole && (has(P("s.cfg"), WAS) || has(P("s.cfg"), NEW));
		old_ok = old_ok && (has(P("s.cfg.old"), WAS) || has(P("s.cfg.old"), NEW));
		mine = mine && has(P("other.txt"), MINE);
		parts = fop_sweep_parts(root);
		/* After the sweep the next look at the folder does, the text of now is
		 * still on the card under a name of its own: never in a part alone */
		newest = newest && (has(P("s.cfg"), NEW) || has(P("s.cfg.old"), NEW) || has(P("s.cfg.2.old"), NEW));
		if (ended) { steps = at - 1; CK(parts == 0 && has(P("s.cfg"), WAS) && has(P("s.cfg.old"), NEW), "a restore that ran to its end: the old file is the file, the file of then the old one"); break; }
		/* Stopped before the file changed, the old file is still the old one */
		if (has(P("s.cfg"), NEW)) old_ok = old_ok && has(P("s.cfg.old"), WAS);
		/* And what the next opening of the file does with it: the restore is
		 * finished or taken back, with nothing held beside the two */
		edit_settle(P("s.cfg"), P("data/old"));
		settled = settled && !there(P("s.cfg.2.old")) &&
		          ((has(P("s.cfg"), NEW) && has(P("s.cfg.old"), WAS)) || (has(P("s.cfg"), WAS) && has(P("s.cfg.old"), NEW)));
	}
	CK(steps >= 6, "a restore has steps to stop at: %d", steps);
	CK(whole, "the power gone at each of a restore's %d steps: the file is the one of now or the old one, whole", steps);
	CK(old_ok, "and the old file is whole at each of them, and still the old one until the file is");
	CK(newest, "and the text of now is on the card under a name of its own after each of them, the parts swept: a restore never leaves it in a part alone");
	CK(settled, "and the next opening of the file finishes a stopped restore or takes it back: the two texts under the file's name and its old file's, and no third file");
	CK(mine, "and a file beside them is as it was");
}

int main(int argc, char **argv)
{
	if (argc != 2) { fprintf(stderr, "usage: edit-check SCRATCH_DIR\n"); return 2; }
	snprintf(root, sizeof root, "%s/edit-check-%d", argv[1], (int)getpid());
	round_trips();
	changes_keep_the_ends();
	what_is_not_text();
	quick_values();
	the_old_file();
	restore();
	no_room_and_kept();
	a_card_that_fills();
	a_rename_that_fails();
	a_folder_not_confirmed();
	each_name_is_confirmed();
	a_copy_of_the_lines();
	a_second_name();
	changed_by_another();
	the_power();
	{
		char cmd[PATH_MAX + 32];

		snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
		if (system(cmd)) fails++;
	}
	if (fails) printf("check-files-edit: %d FAILED, %d passed\n", fails, passes);
	else printf("check-files-edit passed: %d checks of a text file's lines, its line ends and mark kept, the quick values, the old file "
	            "kept and never a player's own, Restore, a full card, a rename refused, a folder or a file not confirmed and the power gone at every step of a save and of a restore\n", passes);
	return fails ? 1 : 0;
}
