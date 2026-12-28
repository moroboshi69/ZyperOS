/* SPDX-License-Identifier: MIT */
/* A script for the buttons: an app driven with no hand on it, for a check,
 * for pictures of its screens, and for whoever tries an app before it is
 * listed.
 *
 *   ZY_KEYS=FILE      the script
 *   ZY_SHOTS=DIR      where its pictures go; not set, beside the script
 *
 * A line is a step: when, then what.
 *
 *   # the list, three rows down
 *   30 DOWN press        at frame 30: DOWN goes down, and comes up a frame later
 *   +2 DOWN press        2 frames after the step over it
 *   +2 DOWN press
 *   +10 shot list        that frame's picture, as list.bmp
 *   +1 A down            a button held...
 *   +40 A up             ...for 40 frames
 *   +5 quit              the app is told to leave (ZY_EV_QUIT)
 *   +5 card2 out         on a computer: the stand-in's second card comes out
 *   +1 until copied 600  go on once the app has said zy_mark(app, "copied")
 *   +1 pause             ZY_EV_PAUSE, as MENU's menu opening over the app...
 *   +6 resume            ...and ZY_EV_RESUME, as it closes
 *   +1 type New Name     the open keyboard's field becomes this text
 *
 * When is a frame's number, the first frame being 1 (as ZY_SHOT counts
 * them), or + and the frames to wait after the step over it (after the
 * start, for the first). A step is never earlier than the one over it.
 * What is a button (A B X Y L1 R1 L2 R2 L3 R3 START SELECT UP DOWN LEFT
 * RIGHT, in any case) with down, up or press; `shot NAME`, NAME of
 * letters, digits, "-" and "_"; `quit`; or `card2 in` and `card2 out`,
 * which put the second card of a computer's stand-in (dirs.c) in or take
 * it out: one ZY_EV_CARD each time that changes anything, and nothing on a
 * handheld, where the card in the slot is the card; `pause` and `resume`,
 * the two events the system gives an app around MENU's menu; `until NAME`,
 * which waits for the app; and `type TEXT`, for the keyboard. A line of
 * anything else is no script: zy_open fails and says the line's number, so
 * a script with a mistake never runs half.
 *
 * Waiting for the app. What an app does on a thread of its own (a copy, a
 * page set) takes the time it takes, and a script that waited for it in
 * frames would guess. So the app says when it is done, zy_mark(app, NAME),
 * a call that does nothing without a script, and `until NAME` goes on once
 * it has: at once where the mark came before the step did, each mark
 * taken by one `until`. While it waits the script's frames stand still:
 * the app's loop turns, its frames are shown at a panel's pace, and none is
 * counted, so zy_time stands and the step under the `until` is at the
 * same frame however long the work took. A wait has an end: the number
 * after NAME is the most it lasts, in frames of a panel by the clock (60 a
 * second; ZY__UNTIL_MOST where the line gives none), and a mark that has
 * not come by then ends the run there, with the script's line on stderr
 * and the status ZY__KEYS_STATUS.
 *
 * A wait begins once the screen is the app's. A question or the keyboard
 * leaves the screen by the script's clock (ask.c, type.c), and the app
 * cannot do its work, or mark it, before zy_ask or zy_type has returned:
 * an `until` written right under the answer or under Done would stop the
 * clock the leaving runs by, and wait for a mark that cannot come. So
 * while a question or the keyboard is open an `until` holds the steps
 * under it and does not yet wait: the frames go on, as many as the leaving
 * takes, which is the same number in every run, and the wait begins in
 * the round after it has left. The other way, a motion of the library's
 * that keeps moving through a wait, would move by the clock on the wall
 * for as long as the app's work took, and the frames after the wait would
 * differ from run to run. What the app itself times with zy_time before
 * it starts its work is the script's to give frames: `+N until`.
 *
 * And nobody holds a button through a wait: the release of a `press` does
 * not wait for an `until` written between its two halves. It comes a
 * frame after the press where frames go on, and in the round after the
 * wait began where they stand. A button held on purpose (`A down`, the
 * `until`, `A up`) stays down.
 *
 * The keyboard. `type TEXT` is for the frame a keyboard is open in
 * (zy_type): its field is emptied, however long it was, and TEXT is typed
 * by the keyboard's own rules, a character it refuses left out as a press
 * of its key would leave it. TEXT is the rest of the line, with spaces
 * inside it; a line with none empties the field. With no keyboard open the
 * run ends as a wait past its end does.
 *
 * What a frame is. An app's loop is a round after a round: it reads its
 * events until zy_poll says there is none, and then does something with
 * them. Under a script each round is one frame, whatever the app does in
 * it:
 *
 *   it draws and calls zy_present    the frame is counted there, and is
 *                                    the picture shown
 *   it shows nothing (a still        the frame is counted as zy_poll is
 *   screen, a piece of work, a       called again, after it said there was
 *   wait of its own)                 no event; its picture is the one last
 *                                    shown
 *   it opens a question or the       each frame the library shows in there
 *   keyboard                         is one, and the round they were
 *                                    opened in is one more as it ends
 *
 * So an app that draws only when something changes meets every step of a
 * script, at the frame the script names, and reads zy_time moving while
 * its screen stands still; and one that reads its events with several
 * calls in a round is counted once a round, not once a call. No call of
 * the library waits for an event (zy_poll never does, zy_present waits
 * for the panel alone, and a question or the keyboard shows a frame at
 * each turn of its own loop), so nothing has a wait to shorten; a wait of
 * the app's own between two rounds takes the time it takes and counts as
 * no frame. In a run with no window (SDL's dummy video driver) there is no
 * panel either, and zy_present does not wait for one: the frames are
 * counted as fast as the app makes them, and are the same frames. An app needs no code for any of this, and has no call that
 * says a script runs.
 *
 * A step for frame N is given to the zy_poll calls that make frame N, so
 * frame N shows what it did; a shot is frame N as it was shown. The steps
 * keep their order: one waits for the ones over it.
 *
 * With a script the pad and the keyboard are not read, and the library's
 * clock is the frames counted, 60 to the second (zy_time, and every
 * motion and repeat the library times itself): the same script draws the
 * same frames on any machine, however long each took. The signals stay
 * real.
 *
 * Who may give one. On a computer, whoever starts the app. On a handheld a
 * script is the system's to give and never an app's: it is read only from
 * a file system the app has read only, and an app's box has no such place
 * it can write (its folders, the card and /tmp are the ones it writes, and
 * a script in any of them is refused); and never from the app's own pack,
 * the one read-only place whose files are the app's maker's. A handheld is
 * where the image's own facts are, which no app can take away. */
#include "internal.h"

#include <SDL.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <unistd.h>

/* A script's most bytes: a line a frame for an hour is less */
#define SCRIPT_MOST (4u << 20)

bool zy__keys_allowed(const char *path, const char *pack, bool handheld, char *why, size_t room)
{
	char *real, *real_pack;
	struct statvfs v;
	bool inside = false;
	size_t n;

	if (!handheld) return true;
	if (statvfs(path, &v) != 0) {
		snprintf(why, room, "it cannot be asked where it is");
		return false;
	}
	if (!(v.f_flag & ST_RDONLY)) {
		snprintf(why, room, "on a handheld a script is the system's to give, from a place an app has read only");
		return false;
	}
	/* The pack is read only too, and its files are the app's own */
	real = realpath(path, NULL);
	real_pack = pack ? realpath(pack, NULL) : NULL;
	if (real && real_pack) {
		n = strlen(real_pack);
		inside = strncmp(real, real_pack, n) == 0 && (real[n] == '/' || real[n] == '\0' || (n && real_pack[n - 1] == '/'));
	}
	free(real_pack);
	if (!real || inside) {
		snprintf(why, room, "on a handheld a script is the system's to give, and not a file of the app's own pack");
		free(real);
		return false;
	}
	free(real);
	return true;
}

static bool same_word(const char *a, size_t n, const char *b)
{
	size_t i;

	if (strlen(b) != n) return false;
	for (i = 0; i < n; i++)
		if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;
	return true;
}

/* The next word of a line: its start and length; false at the line's end */
static bool word(const char **at, const char **start, size_t *n)
{
	const char *p = *at;

	while (*p == ' ' || *p == '\t') p++;
	*start = p;
	while (*p && *p != ' ' && *p != '\t') p++;
	*n = (size_t)(p - *start);
	*at = p;
	return *n > 0;
}

static bool add(struct zy_step **steps, int *n, int *room, long frame, int what, int button, const char *name, size_t len,
                int line)
{
	struct zy_step *s;
	int at;

	if (*n == *room) {
		const int more = *room ? *room * 2 : 64;

		if (!(s = realloc(*steps, (size_t)more * sizeof *s))) return false;
		*steps = s;
		*room = more;
	}
	/* By frame, and among one frame's in the order they were written: a
	 * press's release is a frame after it, which may be past the next line */
	for (at = *n; at > 0 && (*steps)[at - 1].frame > frame; at--) (*steps)[at] = (*steps)[at - 1];
	s = &(*steps)[at];
	memset(s, 0, sizeof *s);
	s->frame = frame;
	s->what = what;
	s->button = button;
	s->line = line;
	if (name) memcpy(s->name, name, len);
	(*n)++;
	return true;
}

/* A name a shot's file and a mark have: letters, digits, "-" and "_" */
static bool plain_name(const char *w, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (!isalnum((unsigned char)w[i]) && w[i] != '-' && w[i] != '_') return false;
	return n > 0;
}

bool zy__keys_parse(zy_app *app, const char *text, struct zy_step **steps, int *n, char *why, size_t room)
{
	const char *line = text;
	long before = 0;
	int have = 0, lineno = 0;

	*steps = NULL;
	*n = 0;
	why[0] = '\0';
	while (*line) {
		const char *end = strchr(line, '\n'), *at, *w, *start = line;
		char buf[160];
		size_t len = end ? (size_t)(end - line) : strlen(line), wn, i;
		long frame;
		char *stop;
		int b;

		lineno++;
		if (len && line[len - 1] == '\r') len--;
		if (len >= sizeof buf) {
			snprintf(why, room, "line %d: longer than a step is", lineno);
			goto bad;
		}
		memcpy(buf, line, len);
		buf[len] = '\0';
		line = end ? end + 1 : line + strlen(line);
		at = buf;
		if (!word(&at, &w, &wn) || *w == '#') continue;

		/* When */
		if (*w == '+') {
			frame = strtol(w + 1, &stop, 10);
			if (wn < 2 || !isdigit((unsigned char)w[1]) || stop != w + wn || frame > 100000000L) {
				snprintf(why, room, "line %d: \"%.*s\" is no wait: + and a number of frames", lineno, (int)wn, w);
				goto bad;
			}
			frame += before;
		} else {
			frame = strtol(w, &stop, 10);
			if (!isdigit((unsigned char)*w) || stop != w + wn || frame < 1 || frame > 100000000L) {
				snprintf(why, room, "line %d: \"%.*s\" is no frame: a number, the first frame being 1, or + and a wait",
				         lineno, (int)wn, w);
				goto bad;
			}
			if (frame < before) {
				snprintf(why, room, "line %d: frame %ld is before the step over it, at frame %ld", lineno, frame, before);
				goto bad;
			}
		}
		before = frame;

		/* What */
		if (!word(&at, &w, &wn)) {
			snprintf(why, room, "line %d: a frame and no step: a button, shot NAME, until NAME, type TEXT, pause, resume or quit", lineno);
			goto bad;
		}
		if (same_word(w, wn, "quit")) {
			if (!add(steps, n, &have, frame, ZY_STEP_QUIT, 0, NULL, 0, lineno)) goto memory;
		} else if (same_word(w, wn, "pause")) {
			if (!add(steps, n, &have, frame, ZY_STEP_PAUSE, 0, NULL, 0, lineno)) goto memory;
		} else if (same_word(w, wn, "resume")) {
			if (!add(steps, n, &have, frame, ZY_STEP_RESUME, 0, NULL, 0, lineno)) goto memory;
		} else if (same_word(w, wn, "until")) {
			const char *name, *more = NULL;
			size_t nn, mn = 0;
			long most = ZY__UNTIL_MOST;

			if (!word(&at, &name, &nn) || nn >= sizeof (*steps)->name - 4 || !plain_name(name, nn)) {
				snprintf(why, room, "line %d: until takes a mark's name, of letters, digits, - and _, 40 at the most", lineno);
				goto bad;
			}
			w = at;
			if (word(&w, &more, &mn) && *more != '#') {
				most = strtol(more, &stop, 10);
				if (!isdigit((unsigned char)*more) || stop != more + mn || most < 1 || most > 1000000L) {
					snprintf(why, room, "line %d: \"%.*s\" is not the most frames a wait lasts: 1 to 1000000", lineno, (int)mn, more);
					goto bad;
				}
				at = w;
			}
			if (!add(steps, n, &have, frame, ZY_STEP_UNTIL, (int)most, name, nn, lineno)) goto memory;
		} else if (same_word(w, wn, "type")) {
			/* The rest of the line is the text, its own spaces and a "#"
			 * among them: the keyboard's keys, which are ASCII */
			const char *from = at, *to = buf + len;
			int place;

			while (*from == ' ' || *from == '\t') from++;
			while (to > from && (to[-1] == ' ' || to[-1] == '\t')) to--;
			for (i = 0; from + i < to; i++) {
				if ((unsigned char)from[i] >= ' ' && (unsigned char)from[i] < 0x7f) continue;
				snprintf(why, room, "line %d: type takes what the keyboard has keys for: letters, digits and signs of ASCII", lineno);
				goto bad;
			}
			if (!add(steps, n, &have, frame, ZY_STEP_TYPE, 0, NULL, 0, lineno)) goto memory;
			/* Kept where the script's own text has it */
			for (place = *n - 1; (*steps)[place].what != ZY_STEP_TYPE || (*steps)[place].line != lineno; place--) {}
			(*steps)[place].text = start + (from - buf);
			(*steps)[place].text_n = (int)(to - from);
			continue;
		} else if (same_word(w, wn, "card2")) {
			if (!word(&at, &w, &wn) || (!same_word(w, wn, "in") && !same_word(w, wn, "out"))) {
				snprintf(why, room, "line %d: card2 in, or card2 out", lineno);
				goto bad;
			}
			if (!add(steps, n, &have, frame, ZY_STEP_CARD2, same_word(w, wn, "in"), NULL, 0, lineno)) goto memory;
		} else if (same_word(w, wn, "shot")) {
			if (!word(&at, &w, &wn) || wn >= sizeof (*steps)->name - 4) {
				snprintf(why, room, "line %d: shot takes a name, of 40 characters at the most", lineno);
				goto bad;
			}
			if (!plain_name(w, wn)) {
				snprintf(why, room, "line %d: a shot's name is letters, digits, - and _: \"%.*s\" is not", lineno, (int)wn, w);
				goto bad;
			}
			if (!add(steps, n, &have, frame, ZY_STEP_SHOT, 0, w, wn, lineno)) goto memory;
		} else {
			const char *bw = w;
			const size_t bn = wn;

			for (b = 0; b < ZY_BUTTONS; b++)
				if (same_word(w, wn, zy__button_word((zy_button_id)b))) break;
			if (b == ZY_BUTTONS) {
				snprintf(why, room, "line %d: \"%.*s\" is no button, and not shot, quit, card2, until, pause, resume or type", lineno, (int)wn, w);
				goto bad;
			}
			if (app->facts.button[b].how == ZY_HOW_NONE) {
				snprintf(why, room, "line %d: this handheld has no %.*s", lineno, (int)wn, w);
				goto bad;
			}
			if (!word(&at, &w, &wn)) {
				snprintf(why, room, "line %d: %.*s what: down, up or press", lineno, (int)bn, bw);
				goto bad;
			}
			if (same_word(w, wn, "down")) {
				if (!add(steps, n, &have, frame, ZY_STEP_DOWN, b, NULL, 0, lineno)) goto memory;
			} else if (same_word(w, wn, "up")) {
				if (!add(steps, n, &have, frame, ZY_STEP_UP, b, NULL, 0, lineno)) goto memory;
			} else if (same_word(w, wn, "press")) {
				int place;

				if (!add(steps, n, &have, frame, ZY_STEP_DOWN, b, NULL, 0, lineno) ||
				    !add(steps, n, &have, frame + 1, ZY_STEP_UP, b, NULL, 0, lineno))
					goto memory;
				/* The two halves of one press, each knowing it is one */
				for (place = *n - 1; place >= 0; place--)
					if ((*steps)[place].line == lineno && (*steps)[place].button == b &&
					    ((*steps)[place].what == ZY_STEP_DOWN || (*steps)[place].what == ZY_STEP_UP))
						(*steps)[place].of_press = true;
			} else {
				snprintf(why, room, "line %d: \"%.*s\" is not down, up or press", lineno, (int)wn, w);
				goto bad;
			}
		}
		if (word(&at, &w, &wn) && *w != '#') {
			snprintf(why, room, "line %d: \"%.*s\" after the step: a line is one step", lineno, (int)wn, w);
			goto bad;
		}
	}
	return true;
memory:
	snprintf(why, room, "line %d: no memory", lineno);
bad:
	free(*steps);
	*steps = NULL;
	*n = 0;
	return false;
}

bool zy__keys_open(zy_app *app)
{
	const char *path = getenv("ZY_KEYS"), *shots = getenv("ZY_SHOTS"), *slash;
	struct zy_script *k = &app->script;
	char why[200] = "", *text;
	long size;
	FILE *f;
	int i;

	memset(k, 0, sizeof *k);
	if (!path || !*path) return true;
	if (!zy__keys_allowed(path, app->dirs.path[ZY_DIR_APP], zy__on_handheld(), why, sizeof why)) {
		zy__fail("ZY_KEYS: %s is not read: %s", path, why);
		return false;
	}
	if (!(f = fopen(path, "rb"))) {
		zy__fail("ZY_KEYS: no script at %s", path);
		return false;
	}
	if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || (unsigned long)size > SCRIPT_MOST ||
	    fseek(f, 0, SEEK_SET) != 0 || !(text = malloc((size_t)size + 1))) {
		fclose(f);
		zy__fail("ZY_KEYS: %s is not a script that can be read (%u bytes at the most)", path, SCRIPT_MOST);
		return false;
	}
	if (fread(text, 1, (size_t)size, f) != (size_t)size || memchr(text, '\0', (size_t)size)) {
		fclose(f);
		free(text);
		zy__fail("ZY_KEYS: %s is not a text that can be read", path);
		return false;
	}
	fclose(f);
	text[size] = '\0';
	if (!zy__keys_parse(app, text, &k->step, &k->n, why, sizeof why)) {
		free(text);
		zy__fail("ZY_KEYS: %s %s", path, why);
		return false;
	}
	/* A step that types has its text in it */
	k->text = text;
	snprintf(k->file, sizeof k->file, "%s", path);
	for (i = 0; i < k->n; i++) {
		int m;

		if (k->step[i].what != ZY_STEP_UNTIL) continue;
		for (m = 0; m < k->marks && strcmp(k->mark[m].name, k->step[i].name) != 0; m++) {}
		if (m < k->marks) continue;
		if (k->marks == ZY__MARKS) {
			zy__fail("ZY_KEYS: %s line %d: more than %d marks to wait for", path, k->step[i].line, ZY__MARKS);
			zy__keys_close(app);
			return false;
		}
		snprintf(k->mark[k->marks++].name, sizeof k->mark[0].name, "%s", k->step[i].name);
	}
	if (shots && *shots) {
		snprintf(k->shots, sizeof k->shots, "%s", shots);
	} else if ((slash = strrchr(path, '/')) && slash > path) {
		snprintf(k->shots, sizeof k->shots, "%.*s", (int)(slash - path), path);
	} else if (slash) {
		snprintf(k->shots, sizeof k->shots, "/");
	} else {
		snprintf(k->shots, sizeof k->shots, ".");
	}
	k->on = true;
	return true;
}

void zy__keys_close(zy_app *app)
{
	if (app->kept) SDL_FreeSurface(app->kept);
	app->kept = NULL;
	free(app->script.step);
	free(app->script.text);
	memset(&app->script, 0, sizeof app->script);
}

void zy__keys_fail(zy_app *app, const struct zy_step *step, const char *why)
{
	/* The script cannot go on, and what it was to show would be another
	 * run's: said with its line, and the run ends here, with a status a
	 * check reads. The app is not asked: what it would save is a half run. */
	fprintf(stderr, "libzyper: ZY_KEYS: %s line %d: %s\n", app->script.file[0] ? app->script.file : "the script",
	        step->line, why);
	fflush(stderr);
	_exit(ZY__KEYS_STATUS);
}

bool zy__keys_counts(zy_app *app)
{
	return !app->script.on || !app->script.waiting;
}

/* The steps that were given before their turn are behind the script */
static void skip_done(struct zy_script *k)
{
	while (k->next < k->n && k->step[k->next].done) k->next++;
}

/* The releases of the presses already made, given past an `until` that
 * holds the steps: the ones a frame has come for, or with `standing`,
 * where no frame comes, all of them */
static void releases(zy_app *app, struct zy_script *k, bool standing)
{
	int i;

	for (i = k->next + 1; i < k->n; i++) {
		struct zy_step *s = &k->step[i];

		if (s->what != ZY_STEP_UP || !s->armed || s->done) continue;
		if (!standing && s->frame > app->frames + 1) continue;
		if (!zy__input_room(app, 1)) return;
		zy__input_set(app, (zy_button_id)s->button, false);
		s->done = true;
	}
}

const char *zy__keys_typed(zy_app *app, int *n)
{
	struct zy_script *k = &app->script;
	const struct zy_step *s = k->typing;

	if (!s) return NULL;
	/* The step is done as the keyboard takes it */
	k->typing = NULL;
	if (k->next < k->n && &k->step[k->next] == s) k->next++;
	skip_done(k);
	*n = s->text_n;
	return s->text ? s->text : "";
}

void zy_mark(zy_app *app, const char *name)
{
	struct zy_script *k;
	int m;

	/* Nothing without a script, and nothing for a name no step waits for */
	if (!app || !name || !app->script.on) return;
	k = &app->script;
	for (m = 0; m < k->marks; m++)
		if (strcmp(k->mark[m].name, name) == 0 && k->mark[m].count < 1000000u) k->mark[m].count++;
}

void zy__keys_pump(zy_app *app)
{
	struct zy_script *k = &app->script;

	/* The frame being made is the one after the last counted */
	for (skip_done(k); k->next < k->n && k->step[k->next].frame <= app->frames + 1; skip_done(k)) {
		struct zy_step *s = &k->step[k->next];

		/* A picture is of a frame as it is counted (zy__keys_frame), and
		 * what is under it waits for it */
		if (s->what == ZY_STEP_SHOT) return;
		if (s->what == ZY_STEP_QUIT) {
			zy__life_push(app, ZY_EV_QUIT);
		} else if (s->what == ZY_STEP_PAUSE) {
			/* As the signal's: the motor stops now */
			zy__rumble_stop(app);
			zy__life_push(app, ZY_EV_PAUSE);
		} else if (s->what == ZY_STEP_RESUME) {
			zy__input_resume(app);
			zy__life_push(app, ZY_EV_RESUME);
		} else if (s->what == ZY_STEP_UNTIL) {
			int m;

			for (m = 0; m < k->marks && strcmp(k->mark[m].name, s->name) != 0; m++) {}
			if (m == k->marks || !k->mark[m].count) {
				char why[200];

				if (app->modals && !k->waiting) {
					/* A question or the keyboard is on the screen, and
					 * leaves it by the script's clock: the frames go on
					 * until it has left, and the wait begins then. One
					 * that nobody answers does not hold a run for ever. */
					if (!k->held_at) k->held_at = app->frames + 1;
					releases(app, k, false);
					if (app->frames + 1 - k->held_at < s->button) return;
					snprintf(why, sizeof why, "until \"%s\": a question or the keyboard is still open %d frames on, and "
					         "the app marks nothing before it has an answer", s->name, s->button);
					zy__keys_fail(app, s, why);
				}
				/* Not yet: the script's frames stand until it comes, and
				 * the wait is by the clock, as the app's work is */
				if (!k->waiting) {
					k->waiting = true;
					k->wait_ms = SDL_GetTicks();
					k->wait_round = app->rounds;
				}
				/* A press made before it is let go in the round after */
				if (app->rounds != k->wait_round) releases(app, k, true);
				if ((Uint32)(SDL_GetTicks() - k->wait_ms) < (Uint32)((long long)s->button * 1000 / 60)) return;
				snprintf(why, sizeof why, "the app did not mark \"%s\" in %d frames (zy_mark)", s->name, s->button);
				zy__keys_fail(app, s, why);
			}
			k->mark[m].count--;
			k->waiting = false;
			k->held_at = 0;
		} else if (s->what == ZY_STEP_TYPE) {
			if (!app->keyboards) zy__keys_fail(app, s, "type: no keyboard is open at this frame (zy_type)");
			/* The keyboard takes it in its own loop, this frame; what is
			 * under it waits for that */
			k->typing = s;
			return;
		} else if (s->what == ZY_STEP_CARD2) {
			if (zy__dirs_card2(app, s->button != 0)) zy__life_push(app, ZY_EV_CARD);
		} else {
			/* No step is lost to a full queue: it waits for the next read */
			if (!zy__input_room(app, 1)) return;
			zy__input_set(app, (zy_button_id)s->button, s->what == ZY_STEP_DOWN);
			if (s->what == ZY_STEP_DOWN && s->of_press) {
				int i;

				/* Its release may pass an `until` from here */
				for (i = k->next + 1; i < k->n; i++)
					if (k->step[i].what == ZY_STEP_UP && k->step[i].of_press && k->step[i].line == s->line &&
					    k->step[i].button == s->button && !k->step[i].armed) {
						k->step[i].armed = true;
						break;
					}
			}
		}
		k->next++;
	}
}

void zy__keys_frame(zy_app *app, bool unshown)
{
	struct zy_script *k = &app->script;

	for (skip_done(k); k->next < k->n && k->step[k->next].what == ZY_STEP_SHOT && k->step[k->next].frame <= app->frames;
	     skip_done(k)) {
		const struct zy_step *s = &k->step[k->next++];
		char file[600];

		snprintf(file, sizeof file, "%.500s/%s.bmp", k->shots, s->name);
		if (!app->renderer)
			fprintf(stderr, "libzyper: ZY_KEYS: shot %s: this app draws with its own OpenGL context, so there is no picture to write\n", s->name);
		else if (!(unshown ? zy__shot_write_kept(app, file) : zy__shot_write(app, file)))
			fprintf(stderr, "libzyper: ZY_KEYS: shot %s was not written to %s: %s\n", s->name, file, SDL_GetError());
	}
}

void zy__keys_keep(zy_app *app)
{
	const struct zy_script *k = &app->script;
	bool wanted = app->shot_at > app->frames;
	int i;

	/* Only while a picture is still to be taken: a renderer's frame is its
	 * own again once it is shown, and a round that shows nothing has none
	 * to read */
	if (!k->on || !app->renderer) return;
	for (i = k->next; !wanted && i < k->n; i++) wanted = k->step[i].what == ZY_STEP_SHOT;
	if (!wanted) return;
	if (!app->kept)
		app->kept = SDL_CreateRGBSurfaceWithFormat(0, app->screen.w, app->screen.h, 32, SDL_PIXELFORMAT_ARGB8888);
	if (app->kept && SDL_RenderReadPixels(app->renderer, NULL, SDL_PIXELFORMAT_ARGB8888, app->kept->pixels,
	                                      app->kept->pitch) != 0) {
		SDL_FreeSurface(app->kept);
		app->kept = NULL;
	}
}
