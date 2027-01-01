/* SPDX-License-Identifier: MIT */
/* editor.c: the text editor, from Files' text page: read a settings file or
 * a log, change a line, save. Its engine is edit.c, which has the file's
 * promises; this is what the buttons do with it.
 *
 * A list of the file's lines with the cursor on one. A changes that line
 * with the system's keyboard, the line over it and the line under it in
 * sight, or turns a value with two states with no keyboard. X is Details
 * for the line: add a line, copy it, paste, take it out. Y takes the last
 * step back. START is Options for the file: Save, Find, Restore the Old
 * File. B leaves, and asks first where there are changes, with Save under
 * the cursor. A card that goes out under changed lines leaves them open, and
 * Save says that it is out until it is in again.
 *
 * Nothing is written to the file before Save. Changed lines are kept in the
 * app's own folder meanwhile, and asked about as the file is opened again
 * (Keeping, below). A file that a game reads (a text file in
 * a games folder or among the saves) says so once, in a notice, as
 * the lines get their cursor. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   /* strcasestr() */
#endif
#include "files.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

/* The keyboard's text: a line of the most a line may be */
static char typed[ZY_TYPE_LINE_ROOM];

static editing *E(files *f)
{
	return &f->ed;
}

static void in_data(files *f, const char *name, char *out, size_t room)
{
	const char *dir = zy_dir(f->app, ZY_DIR_DATA);

	snprintf(out, room, "%s/%s", dir ? dir : ".", name);
}

int files_edit_line(files *f)
{
	return f->view == V_EDIT && f->ed.doc ? f->ed.cur + 1 : 0;
}

int files_edit_lines(files *f)
{
	return f->view == V_EDIT && f->ed.doc ? f->ed.doc->n : 0;
}

/* ---- Whether a file can be edited at all ---- */

void editor_check(files *f, const char *path)
{
	edit_doc *doc = NULL;
	edit_err err;

	f->text.no_edit[0] = '\0';
	if (files_in_zip(f)) {
		snprintf(f->text.no_edit, sizeof f->text.no_edit, "%s", W(f, "why.zip"));
	} else if (f->here_kept) {
		snprintf(f->text.no_edit, sizeof f->text.no_edit, "%s", files_why_kept(f, &f->at, NULL));
	} else if ((err = edit_load(path, &doc)) != EDIT_OK) {
		snprintf(f->text.no_edit, sizeof f->text.no_edit, "%s", W(f, err == EDIT_E_LARGE ? "why.edit.large" : "why.edit.nottext"));
	}
	edit_free(doc);
}

bool editor_can(files *f)
{
	return f->text.bytes && !f->text.no_edit[0];
}

/* ---- The lines ---- */

static void show(files *f)
{
	editing *e = E(f);
	const int rows = e->rows > 0 ? e->rows : 1;

	if (e->cur < 0) e->cur = 0;
	if (e->cur >= e->doc->n) e->cur = e->doc->n - 1;
	if (e->cur < e->top) e->top = e->cur;
	if (e->cur > e->top + rows - 1) e->top = e->cur - rows + 1;
	if (e->top < 0) e->top = 0;
}

static bool hit(files *f, int i)
{
	return E(f)->find[0] && strcasestr(E(f)->doc->line[i].text, E(f)->find) != NULL;
}

int editor_hits(files *f)
{
	int n = 0;

	for (int i = 0; i < E(f)->doc->n; i++) n += hit(f, i) ? 1 : 0;
	return n;
}

/* The match the cursor is on, or the one after it, counted from 1 */
static void say_hit(files *f)
{
	char at[16], all[16], words[64];
	int n = 0, here = 0;

	for (int i = 0; i < E(f)->doc->n; i++) {
		if (!hit(f, i)) continue;
		n++;
		if (i <= E(f)->cur) here = n;
	}
	snprintf(at, sizeof at, "%d", here ? here : 1);
	snprintf(all, sizeof all, "%d", n);
	say(words, sizeof words, W(f, "say.hit"), at, all, NULL);
	files_pop(f, words);
}

zy_sound_id editor_match(files *f, int dir)
{
	editing *e = E(f);
	const int n = e->doc->n;

	if (editor_hits(f) < 2) return ZY_SOUND_EDGE;
	for (int k = 1; k <= n; k++) {
		const int i = ((e->cur + dir * k) % n + n) % n;

		if (!hit(f, i)) continue;
		e->cur = i;
		show(f);
		say_hit(f);
		return ZY_SOUND_MOVE;
	}
	return ZY_SOUND_EDGE;
}

bool editor_quick(files *f, bool *on)
{
	static char out[ZY_TYPE_LINE_ROOM];

	return edit_quick(E(f)->doc->line[E(f)->cur].text, out, sizeof out, on);
}

zy_sound_id editor_step(files *f, int by, bool page, bool again)
{
	editing *e = E(f);
	const int n = e->doc->n, was = e->cur;
	int to = e->cur + by;

	if (!page && (to < 0 || to >= n)) {
		/* Round the ends on a press, and no further when held */
		if (again) return (zy_sound_id)-1;
		to = (to + n) % n;
	}
	if (to < 0) to = 0;
	if (to >= n) to = n - 1;
	if (to == was) {
		if (again && f->edged) return (zy_sound_id)-1;
		f->edged = true;
		return ZY_SOUND_EDGE;
	}
	f->edged = false;
	if (page) e->top += by;
	e->cur = to;
	show(f);
	return ZY_SOUND_MOVE;
}

/* ---- In and out ---- */

/* A text file a game reads: one in a games folder, or among the saves or
 * the save states. The system says which folder is which. */
static bool for_a_game(files *f)
{
	const char *key;

	if (f->at.n < 1) return false;
	if (zy_card_top_kind(f->app, f->at.part[0]) == ZY_TOP_GAMES) return true;
	key = zy_card_art(f->app, f->at.card == CARD_SECOND ? ZY_DIR_CARD2 : ZY_DIR_CARD, f->at.part[0]);
	return key && (!strcmp(key, "SAVES") || !strcmp(key, "STATES"));
}

/* ---- Keeping lines that are not saved ----
 *
 * The system gives a pause about 100 ms before the app is stopped, and says
 * itself that what is saved there should be small (zyper.h, zy_save). A text
 * is up to 1 MB, and a write of it with its syncs has no such limit on a card.
 * So the copy is not begun at the pause: each change starts one, on a thread,
 * and a change made while one is written has the next. At a pause and at a
 * quit the one on its way is waited for, and the last change is written if it
 * has none. Where the system stops the app in the middle of that, it goes on
 * with it as the app does: at the resume, or at the quit that a power-off
 * is, with 2 s. Only the power gone under a pause with no quit cuts it, and
 * then the copy before that change is there, whole. */

static void kept_path(files *f, char *out, size_t room)
{
	const char *dir = zy_dir(f->app, ZY_DIR_DATA);

	edit_kept_name(dir ? dir : ".", E(f)->path, out, room);
}

static void *keep_run(void *arg)
{
	keeping *k = arg;

	k->err = edit_kept_write(k->path, k->bytes, k->n, files_hooks);
	atomic_store(&k->over, true);
	return NULL;
}

/* What became of a copy that was written, or could not be */
static void keep_result(files *f, edit_err err, unsigned rev)
{
	editing *e = E(f);

	e->not_kept = err != EDIT_OK && err != EDIT_E_UNSURE;
	if (e->not_kept) return;
	e->kept = true;
	e->kept_rev = rev;
}

/* The copy on its way is waited for. Before anything else of the editor's
 * is written in the app's folder, too: that sweeps the parts there. */
static void keep_end(files *f)
{
	keeping *k = &E(f)->keep;

	if (!k->on) return;
	pthread_join(k->thread, NULL);
	k->on = false;
	free(k->bytes);
	k->bytes = NULL;
	keep_result(f, k->err, k->rev);
}

/* The copy of these lines is no longer wanted */
static void keep_drop(files *f)
{
	char path[PATH_ROOM];

	keep_end(f);
	if (!E(f)->kept) return;
	kept_path(f, path, sizeof path);
	edit_kept_remove(path, files_hooks);
	E(f)->kept = false;
}

void editor_keep(files *f, bool now)
{
	editing *e = E(f);
	keeping *k = &e->keep;

	if (!e->doc) return;
	if (k->on && (now || atomic_load(&k->over))) keep_end(f);
	if (k->on) return;
	if (!edit_dirty(e->doc)) {
		keep_drop(f);
		return;
	}
	/* Said once, and not as the system stops the app: nobody reads it */
	if (e->not_kept && !e->told && !now) {
		e->told = true;
		files_fail(f, "more.edit", W(f, "say.edit.notkept"));
		return;
	}
	if (e->kept && e->kept_rev == e->doc->rev) return;
	/* A state that could not be written is tried again only at the end */
	if (!now && e->tried && e->tried_rev == e->doc->rev) return;
	e->tried = true;
	e->tried_rev = e->doc->rev;
	kept_path(f, k->path, sizeof k->path);
	if (!(k->bytes = edit_kept_make(e->doc, e->path, e->cur, &k->n))) {
		keep_result(f, EDIT_E_MEMORY, 0);
		return;
	}
	k->rev = e->doc->rev;
	atomic_store(&k->over, false);
	if (!edit_kept_room(k->path, k->n, files_hooks)) k->err = EDIT_E_ROOM;
	else if (!now && !pthread_create(&k->thread, NULL, keep_run, k)) k->on = true;
	else keep_run(k);
	if (k->on) return;
	free(k->bytes);
	k->bytes = NULL;
	keep_result(f, k->err, k->rev);
}

void editor_close(files *f)
{
	editing *e = E(f);

	keep_end(f);
	/* Taken back in the frame it is left in */
	if (e->doc && !edit_dirty(e->doc)) keep_drop(f);
	edit_free(e->last);
	edit_free(e->doc);
	free(e->clip);
	memset(e, 0, sizeof *e);
}

zy_sound_id editor_open(files *f)
{
	editing *e = E(f);
	char dir[PATH_ROOM], mark[PATH_ROOM], ledger[PATH_ROOM], kept[PATH_ROOM], was[PATH_ROOM] = "";
	bool as_it_was = false;
	unsigned long n = 0;
	unsigned sum = 0;
	FILE *in;

	if (!editor_can(f)) return ZY_SOUND_DENY;
	editor_close(f);
	files_here(f, dir, sizeof dir);
	snprintf(e->path, sizeof e->path, "%s/%s", dir, f->text.e.name);
	/* A restore the power stopped is finished or taken back first */
	in_data(f, "old-files", ledger, sizeof ledger);
	edit_settle(e->path, ledger);
	if (edit_load(e->path, &e->doc) != EDIT_OK) {
		/* Readable a moment ago: the card or the file went */
		files_fail(f, "more.edit", W(f, "say.gone"));
		memset(e, 0, sizeof *e);
		return (zy_sound_id)-1;
	}
	e->e = f->text.e;
	e->game = for_a_game(f);
	f->view = V_EDIT;
	/* A save of this file that the power stopped. The mark alone does not
	 * say where: the power can take back its removal too. The file says it:
	 * where it is the one the save began with, that is told, once. */
	in_data(f, "saving", mark, sizeof mark);
	if ((in = fopen(mark, "r"))) {
		if (!fgets(was, sizeof was, in) || fscanf(in, "%8x %lu", &sum, &n) != 2) was[0] = '\0';
		was[strcspn(was, "\n")] = '\0';
		fclose(in);
	}
	if (*was && !strcmp(was, e->path)) {
		unlink(mark);
		as_it_was = n == e->doc->card_n && sum == e->doc->card_sum;
	}
	e->notice = as_it_was ? "say.unfinished" : e->game ? "say.game" : NULL;
	/* Lines from the last time are asked about first, once the frame has
	 * this file's under the question */
	kept_path(f, kept, sizeof kept);
	if (edit_kept_read(kept, e->path, e->doc, &e->last, &e->last_cur, &e->last_changed) == EDIT_OK) {
		f->modal = M_EDIT_LAST;
		return ZY_SOUND_ACCEPT;
	}
	if (!e->notice) return ZY_SOUND_ACCEPT;
	/* Read over the lines before the first of them is changed; the notice
	 * has its own sound */
	files_fail(f, "more.edit", W(f, e->notice));
	return (zy_sound_id)-1;
}

/* Whether the card of the file is not in now */
static bool card_out(files *f)
{
	return !cards_path(f->app, f->at.card);
}

bool editor_holds(files *f)
{
	return f->view == V_EDIT && E(f)->doc && card_out(f) && edit_dirty(E(f)->doc);
}

/* Back to the text page, which reads the file as the card has it now. With
 * the card out there is no page of it, and it is the first card's top. */
static void to_reading(files *f)
{
	const entry was = E(f)->e;

	if (card_out(f)) {
		files_off_card(f);
		return;
	}
	editor_close(f);
	f->view = V_TEXT;
	files_reread(f, &was);
}

/* ---- Saving ---- */

/* What a save could not do, as a notice */
static void save_failed(files *f, edit_err err)
{
	files_fail(f, "edit.save", err == EDIT_E_ROOM ? W(f, "say.edit.room") : err == EDIT_E_KEPT ? files_why_kept(f, &f->at, NULL) :
	                           err == EDIT_E_GONE ? W(f, "say.gone") : W(f, err == EDIT_E_UNSURE ? "say.edit.unsure" : "say.edit.failed"));
}

/* With the card out nothing is written, and that is said */
static bool card_out_said(files *f)
{
	if (!card_out(f)) return false;
	files_fail(f, "edit.save", W(f, "say.edit.cardout"));
	files_done(f);
	return true;
}

/* Save. A file that another program wrote since it was opened (File
 * Transfer) is not written over without a word: unless `over` says that
 * the player chose so, the save waits for the question's answer. */
static zy_sound_id save(files *f, bool leaving, bool over)
{
	editing *e = E(f);
	char ledger[PATH_ROOM], mark[PATH_ROOM], old[PATH_ROOM] = "", name[96], words[200];
	edit_err err;
	FILE *out;

	if (card_out_said(f)) return ZY_SOUND_DENY;
	keep_end(f);
	if (!over && edit_stale(e->doc, e->path)) {
		e->leaving = leaving;
		f->modal = M_EDIT_STALE;
		return ZY_SOUND_ACCEPT;
	}
	in_data(f, "old-files", ledger, sizeof ledger);
	in_data(f, "saving", mark, sizeof mark);
	/* What is saved, and the file it begins with, for the opening after a
	 * power loss (editor_open). Lines that the file has already and the card
	 * did not confirm are the same text before and after: no mark then. */
	if (e->doc->rev != e->doc->saved && (out = fopen(mark, "w"))) {
		fprintf(out, "%s\n%08x %lu\n", e->path, e->doc->card_sum, (unsigned long)e->doc->card_n);
		fflush(out);
		fsync(fileno(out));
		fclose(out);
	}
	err = edit_save(e->doc, e->path, ledger, files_hooks, old, sizeof old);
	unlink(mark);
	files_done(f);
	if (err != EDIT_OK) {
		/* Not confirmed, the file has the new text all the same: the list
		 * under the lines has its size, and an old file made for it */
		if (err == EDIT_E_UNSURE) files_list(f, e->e.name);
		save_failed(f, err);
		return ZY_SOUND_DENY;
	}
	keep_drop(f);
	if (*old) {
		const char *slash = strrchr(old, '/');

		short_name(slash ? slash + 1 : old, 30, name, sizeof name);
		say(words, sizeof words, W(f, "say.saved.old"), name, NULL, NULL);
		files_pop(f, words);
		/* The folder has a file more: its list shows it when it is back */
		files_list(f, e->e.name);
	} else {
		files_pop(f, W(f, "say.saved"));
	}
	if (leaving) to_reading(f);
	return ZY_SOUND_REWARD;
}

zy_sound_id editor_leave(files *f)
{
	editing *e = E(f);

	if (e->find[0]) {
		e->find[0] = '\0';
		return ZY_SOUND_BACK;
	}
	if (!edit_dirty(e->doc)) {
		to_reading(f);
		return ZY_SOUND_BACK;
	}
	f->modal = M_EDIT_LEAVE;
	return ZY_SOUND_ACCEPT;
}

/* ---- Changing ---- */

zy_sound_id editor_undo(files *f)
{
	int at = E(f)->cur;

	if (!edit_undo(E(f)->doc, &at)) return ZY_SOUND_DENY;
	E(f)->cur = at;
	show(f);
	files_pop(f, W(f, "say.undone"));
	return ZY_SOUND_BACK;
}

zy_sound_id editor_change(files *f)
{
	static char out[ZY_TYPE_LINE_ROOM];
	editing *e = E(f);

	if (edit_quick(e->doc->line[e->cur].text, out, sizeof out, NULL)) {
		edit_set(e->doc, e->cur, out);
		return ZY_SOUND_ACCEPT;
	}
	if (strlen(e->doc->line[e->cur].text) >= ZY_TYPE_LINE_ROOM) {
		files_pop(f, W(f, "why.edit.longline"));
		return ZY_SOUND_DENY;
	}
	f->modal = M_EDIT_LINE;
	return (zy_sound_id)-1;
}

/* The keyboard on the cursor's line, the lines around it in sight */
static void type_line(files *f)
{
	editing *e = E(f);
	const edit_doc *d = e->doc;
	const bool fresh = e->fresh, above = e->fresh_above;
	char heading[96], n[16];
	zy_typing t = { .text = typed, .room = sizeof typed, .flags = ZY_TYPE_LINE, .start = d->line[e->cur].text,
		        .above = e->cur > 0 ? d->line[e->cur - 1].text : NULL, .below = e->cur + 1 < d->n ? d->line[e->cur + 1].text : NULL,
		        .number = e->cur + 1 };

	e->fresh = e->fresh_above = false;
	snprintf(n, sizeof n, "%d", e->cur + 1);
	if (fresh) snprintf(heading, sizeof heading, "%s", W(f, "edit.newline"));
	else say(heading, sizeof heading, W(f, "edit.line"), n, NULL, NULL);
	t.heading = heading;
	/* A line among lines too long for the keyboard's rows has none around it */
	if (t.above && strlen(t.above) >= sizeof typed) t.above = "";
	if (t.below && strlen(t.below) >= sizeof typed) t.below = "";
	if (!zy_type(f->app, &t)) {
		/* A new line left with nothing typed was never there */
		if (fresh) {
			edit_undo(e->doc, NULL);
			e->cur -= above ? 0 : 1;
			show(f);
		}
		return;
	}
	if (edit_set(e->doc, e->cur, typed) && fresh) edit_join(e->doc);
}

static const char *find_check(const char *text, void *with)
{
	files *f = with;
	const edit_doc *d = E(f)->doc;

	if (!*text) return NULL;
	for (int i = 0; i < d->n; i++)
		if (strcasestr(d->line[i].text, text)) return NULL;
	return W(f, "edit.none");
}

static void type_find(files *f)
{
	editing *e = E(f);
	char text[sizeof e->find];
	zy_typing t = { .heading = W(f, "edit.find"), .text = text, .room = sizeof text, .start = e->find, .check = find_check, .with = f };

	if (!zy_type(f->app, &t)) return;
	snprintf(e->find, sizeof e->find, "%s", text);
	if (!e->find[0]) return;
	/* The first match at the cursor or after it; round to the first of all */
	for (int k = 0; k < e->doc->n; k++) {
		const int i = (e->cur + k) % e->doc->n;

		if (!hit(f, i)) continue;
		e->cur = i;
		break;
	}
	show(f);
	say_hit(f);
}

static void add_line(files *f, bool above)
{
	editing *e = E(f);
	const int at = e->cur + (above ? 0 : 1);

	if (!edit_insert(e->doc, at, "")) return;
	e->cur = at;
	show(f);
	e->fresh = true;
	e->fresh_above = above;
	f->modal = M_EDIT_LINE;
}

/* Details of a line: the system's panel, with only what can be done */
static void line_details(files *f)
{
	editing *e = E(f);
	const char *id[ZY_DETAILS_ROWS], *row[ZY_DETAILS_ROWS];
	char heading[96], n[16];
	int rows = 0, got;

	if (editor_quick(f, NULL)) { id[rows] = "text"; row[rows++] = W(f, "edit.text"); }
	id[rows] = "below"; row[rows++] = W(f, "edit.below");
	id[rows] = "above"; row[rows++] = W(f, "edit.above");
	id[rows] = "copy"; row[rows++] = W(f, "edit.copy");
	if (e->clip) { id[rows] = "paste"; row[rows++] = W(f, "edit.paste"); }
	id[rows] = "remove"; row[rows++] = W(f, "edit.remove");
	snprintf(n, sizeof n, "%d", e->cur + 1);
	say(heading, sizeof heading, W(f, "edit.line"), n, NULL, NULL);
	{
		const zy_details_menu menu = { .heading = heading, .rows = row, .n = rows };

		got = zy_details(f->app, &menu);
	}
	if (got < 0 || got >= rows) return;
	if (!strcmp(id[got], "text")) {
		if (strlen(e->doc->line[e->cur].text) >= ZY_TYPE_LINE_ROOM) files_pop(f, W(f, "why.edit.longline"));
		else f->modal = M_EDIT_LINE;
	} else if (!strcmp(id[got], "below") || !strcmp(id[got], "above")) {
		add_line(f, id[got][0] == 'a');
	} else if (!strcmp(id[got], "copy")) {
		free(e->clip);
		e->clip = strdup(e->doc->line[e->cur].text);
		files_pop(f, W(f, "say.copied"));
	} else if (!strcmp(id[got], "paste")) {
		if (edit_insert(e->doc, e->cur + 1, e->clip)) e->cur++;
		show(f);
	} else {
		edit_remove(e->doc, e->cur);
		show(f);
	}
}

static void ask_leave(files *f)
{
	editing *e = E(f);
	char words[400], name[80], n[16];
	const int changes = edit_changes(e->doc);
	zy_question q = { .heading = W(f, "edit.leave"), .words = words, .safe = W(f, "edit.save"), .other = W(f, "edit.dont"), .loses = true };
	int answer;

	short_name(e->e.name, 30, name, sizeof name);
	snprintf(n, sizeof n, "%d", changes);
	say(words, sizeof words, W(f, changes == 1 ? "edit.leave.one" : "edit.leave.many"), name, n, NULL);
	/* B is neither: the lines stay open, with their changes */
	answer = files_ask_back(f, &q);
	if (answer == ZY_ANSWER_SAFE) save(f, true, false);
	else if (answer == ZY_ANSWER_OTHER) {
		/* After a save the card did not confirm, the file is changed */
		const bool changed = e->doc->unsure;

		keep_drop(f);
		to_reading(f);
		if (!changed) files_pop(f, W(f, "say.nothing"));
	}
}

static void ask_restore(files *f)
{
	editing *e = E(f);
	char ledger[PATH_ROOM], old[PATH_ROOM], words[400], name[80], when[64];
	zy_question q = { .heading = W(f, "edit.restore"), .words = words, .safe = W(f, "cancel"), .other = W(f, "edit.restore.do"), .loses = true };
	time_t at = 0;
	edit_err err;

	in_data(f, "old-files", ledger, sizeof ledger);
	if (!edit_old(e->path, ledger, old, sizeof old, &at)) return;
	short_name(e->e.name, 30, name, sizeof name);
	date_words(f, (long long)at, when, sizeof when);
	say(words, sizeof words, W(f, "edit.restore.words"), name, when, NULL);
	/* The card can go as the question closes: its event is the next one */
	if (zy_ask(f->app, &q) != ZY_ANSWER_OTHER || card_out(f)) return;
	keep_end(f);
	err = edit_restore(e->path, ledger, files_hooks);
	files_done(f);
	if (err != EDIT_OK && err != EDIT_E_UNSURE) {
		files_fail(f, "edit.restore", err == EDIT_E_ROOM ? W(f, "say.edit.room") : W(f, "say.edit.failed"));
		return;
	}
	/* The lines are the old file's now */
	edit_free(e->doc);
	e->doc = NULL;
	if (edit_load(e->path, &e->doc) != EDIT_OK) {
		to_reading(f);
		return;
	}
	show(f);
	if (err == EDIT_E_UNSURE) files_fail(f, "edit.restore", W(f, "say.restore.unsure"));
	else files_pop(f, W(f, "say.restored"));
}

/* The file is not the one that was opened: a copy beside it, which keeps
 * both, is the answer under the cursor; Replace saves over it, and what
 * the other program wrote is then the old file */
static void ask_stale(files *f)
{
	editing *e = E(f);
	char words[400], name[80], copy[PATH_ROOM] = "";
	zy_question q = { .heading = W(f, "edit.stale"), .words = words, .safe = W(f, "edit.stale.copy"), .other = W(f, "edit.stale.replace"), .loses = true };
	const bool leaving = e->leaving;
	const char *slash;
	edit_err err;
	int answer;

	e->leaving = false;
	short_name(e->e.name, 30, name, sizeof name);
	say(words, sizeof words, W(f, "edit.stale.words"), name, NULL, NULL);
	/* B is neither: nothing is written, and the lines stay open */
	answer = files_ask_back(f, &q);
	if (answer == ZY_ANSWER_OTHER) {
		save(f, leaving, true);
		return;
	}
	if (answer != ZY_ANSWER_SAFE || card_out_said(f)) return;
	keep_end(f);
	err = edit_save_copy(e->doc, e->path, files_hooks, copy, sizeof copy);
	files_done(f);
	if (err != EDIT_OK && err != EDIT_E_UNSURE) {
		save_failed(f, err);
		return;
	}
	/* The copy is the file that is open from now on, and lines of it that
	 * the card did not confirm are kept under its name */
	keep_drop(f);
	e->tried = false;
	slash = strrchr(copy, '/');
	snprintf(e->path, sizeof e->path, "%s", copy);
	snprintf(e->e.name, sizeof e->e.name, "%s", slash ? slash + 1 : copy);
	short_name(e->e.name, 30, name, sizeof name);
	files_list(f, e->e.name);
	if (err == EDIT_E_UNSURE) {
		save_failed(f, err);
		return;
	}
	say(words, sizeof words, W(f, "say.saved.copy"), name, NULL, NULL);
	files_pop(f, words);
	if (leaving) to_reading(f);
}

/* Lines that were not saved the last time. The system's menu, where B is
 * neither row: what no answer was given for is asked at the next opening. Its heading
 * is the file's name, so the second row says that it is the changes that are
 * deleted. */
static void ask_last(files *f)
{
	editing *e = E(f);
	const char *const row[] = { W(f, "edit.last.back"), W(f, "edit.last.delete") };
	char heading[96], path[PATH_ROOM];
	zy_details_menu menu = { .heading = heading, .rows = row, .n = 2, .note = f->menu_note };
	int got;

	short_name(e->e.name, 26, heading, sizeof heading);
	snprintf(f->menu_ids, sizeof f->menu_ids, "back drop");
	snprintf(f->menu_note, sizeof f->menu_note, "%s", W(f, e->last_changed ? "edit.last.changed" : "edit.last"));
	got = zy_details(f->app, &menu);
	if (got == 0) {
		edit_free(e->doc);
		e->doc = e->last;
		e->last = NULL;
		e->cur = e->last_cur;
		/* The copy that is there is of these lines, and stays while they
		 * are not saved: written anew it would be the same one */
		e->kept = true;
		e->kept_rev = e->doc->rev;
		show(f);
	} else if (got == 1) {
		edit_free(e->last);
		e->last = NULL;
		kept_path(f, path, sizeof path);
		edit_kept_remove(path, files_hooks);
	} else {
		to_reading(f);
		return;
	}
	if (e->notice) files_fail(f, "more.edit", W(f, e->notice));
}

void editor_modal(files *f, modal_id what)
{
	switch (what) {
	case M_EDIT_STALE: ask_stale(f); break;
	case M_EDIT_LAST: ask_last(f); break;
	case M_EDIT_LINE: type_line(f); break;
	case M_EDIT_FIND: type_find(f); break;
	case M_EDIT_DETAILS: line_details(f); break;
	case M_EDIT_LEAVE: ask_leave(f); break;
	case M_EDIT_RESTORE: ask_restore(f); break;
	default: break;
	}
}

/* ---- Options: what to do with the file ---- */

bool editor_has_old(files *f)
{
	char ledger[PATH_ROOM];

	if (card_out(f)) return false;
	in_data(f, "old-files", ledger, sizeof ledger);
	return edit_old(E(f)->path, ledger, NULL, 0, NULL);
}

zy_sound_id editor_take(files *f, const char *id)
{
	if (!strcmp(id, "esave")) return save(f, false, false);
	if (!strcmp(id, "efind")) {
		f->modal = M_EDIT_FIND;
		return ZY_SOUND_ACCEPT;
	}
	if (!strcmp(id, "erestore")) {
		f->modal = M_EDIT_RESTORE;
		return ZY_SOUND_ACCEPT;
	}
	return (zy_sound_id)-1;
}
