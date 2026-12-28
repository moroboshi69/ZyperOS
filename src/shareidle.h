/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SHAREIDLE_H
#define ZYPEROS_SHAREIDLE_H

/* A share that nobody touches ends by itself.
 *
 * While somebody watches Share Screen, Auto Off waits (src/taskhold.h): a
 * film or a slow game is watched with no button pressed. A page left open in
 * another room, or a TV left on, is somebody watching too, so a handheld put
 * down with a share on ran until its battery was empty. So the share itself
 * ends after an hour with no button pressed and nothing playing, a share to
 * a browser and one to a TV alike, and Auto Off then works as always.
 *
 * The rule alone, with no clock and no SDL: the launcher asks it on the home,
 * in the menus and over a game; over a port portkeys, which has the keys
 * there, asks the same rule. The time since the last use is src/idle.h's
 * (idle_unused_ms), the clock Auto Off goes by, and "something plays" is what holds Auto Off as
 * playing: MP4, its songs and its films. Menu music is not: it plays for as
 * long as the handheld is on. tools/shareidle-check.c holds it. */

#include <stdbool.h>

#include "screenshare.h"
#include "speakerquiet.h"

/* An hour: longer than anybody looks at a screen where nothing is pressed
 * and nothing plays, and short beside a full battery */
#define SCREENSHARE_ALONE_MS     (60u * 60u * 1000u)
/* From the pop-up to the end: a TV shows the handheld's picture, so for it
 * to show the pop-up the share must still be there for as long */
#define SCREENSHARE_ALONE_SAY_MS 3000u

/* Whether a share is left alone: `on`, with nothing playing, and `unused_ms`
 * since the last button or the last moment something played */
static inline bool screenshare_left_alone(bool on, bool plays, unsigned unused_ms)
{
	return on && !plays && unused_ms >= SCREENSHARE_ALONE_MS;
}

typedef enum {
	SCREENSHARE_ALONE_NOTHING,
	SCREENSHARE_ALONE_SAY,        /* the pop-up, now */
	SCREENSHARE_ALONE_END,        /* the share ends, now */
} screenshare_alone_do;

typedef struct {
	bool     said, ended;
	unsigned at;            /* when it was said, in ms */
} screenshare_alone;

/* One look at `now_ms`: each of the two is answered once. What was said is
 * done: a button pressed after the pop-up does not take it back. */
static inline screenshare_alone_do screenshare_alone_step(screenshare_alone *s, bool on, bool plays, unsigned unused_ms, unsigned now_ms)
{
	if (!on) {
		s->said = s->ended = false;
		return SCREENSHARE_ALONE_NOTHING;
	}
	if (!s->said) {
		if (!screenshare_left_alone(on, plays, unused_ms)) return SCREENSHARE_ALONE_NOTHING;
		s->said = true;
		s->at = now_ms;
		return SCREENSHARE_ALONE_SAY;
	}
	if (s->ended || now_ms - s->at < SCREENSHARE_ALONE_SAY_MS) return SCREENSHARE_ALONE_NOTHING;
	s->ended = true;
	return SCREENSHARE_ALONE_END;
}

/* ---- the share's programs, for portkeys, which has only their files --------- */

/* The pid of the `name` (zystream, zycast) that lives, by its state in
 * `file`, else 0 */
static inline long screenshare_pid_in(const char *file, const char *name)
{
	char text[64];
	int fd = open(file, O_RDONLY | O_CLOEXEC);
	ssize_t n;
	long pid = 0;

	if (fd < 0) return 0;
	n = read(fd, text, sizeof text - 1);
	close(fd);
	if (n <= 0) return 0;
	text[n] = '\0';
	return sscanf(text, "pid %ld\n", &pid) == 1 && screenshare_alive(pid, name) ? pid : 0;
}

/* A share runs, to browsers or to a TV. `tv`, here and below: this image can
 * share to one (src/sharesign.h, sharesign_tv_in); a TV's file is not opened
 * where it cannot. */
static inline bool screenshare_runs_now(bool tv)
{
	return screenshare_pid_in(SCREENSHARE_STATE, "zystream") || (tv && screenshare_pid_in(SHARETV_STATE, "zycast"));
}

/* Both told to end. What they leave in /tmp the launcher takes away when it
 * is back (screenshare_tick, sharetv_tick). */
static inline void screenshare_programs_end(bool tv)
{
	const long browsers = screenshare_pid_in(SCREENSHARE_STATE, "zystream"), cast = tv ? screenshare_pid_in(SHARETV_STATE, "zycast") : 0;

	if (browsers) kill((pid_t)browsers, SIGTERM);
	if (cast) kill((pid_t)cast, SIGTERM);
}

#endif
