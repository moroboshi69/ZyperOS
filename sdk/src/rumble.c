/* SPDX-License-Identifier: MIT */
/* The motor, for an app that asked for it and whose player said yes.
 *
 * On a handheld the system runs it. An app's box gives it the pad to read
 * and never to write, since a write to the pad is a press, and a motor is
 * run by a write to the pad; so the app says what it wishes and the system
 * runs the motor, from outside the box. The env ZY_RUMBLE names a pipe for
 * that, there only for an app that asked for rumble and was allowed it. A
 * wish is one record of ZY__RUMBLE_RECORD bytes, written whole or not at
 * all: the mark, a strength from 0 to 100, a length in milliseconds, its
 * low byte first. zy_rumble is true when the system has the wish: when the
 * record went into the pipe. With nobody reading the pipe, or the pipe
 * full of wishes the system has not come to, it is false.
 *
 * What the system makes of a wish is the system's: the player's level,
 * MENU > Sound > Rumble, is read by it, not taken from the app (the env
 * ZY_RUMBLE_LEVEL is what an app may show, and what the direct way below
 * goes by); it takes 20 wishes a second at the most and the last of them
 * counts; no run is over ZY__RUMBLE_MS_MOST, and the motor runs 10 s in a
 * row at the most and after that half of the time; and it stops the motor
 * the moment the app is paused or ends, whatever was wished. So a wish the
 * system took may still run weaker, shorter, or with Rumble Off not at all.
 *
 * With no ZY_RUMBLE, a computer, the motor is a pad's the direct way: the
 * pad's node under /dev/input takes force feedback, the kernel's own way to
 * run one. The node is the one the buttons are read from (input.c), opened
 * a second time for writing. One effect is given to the kernel (FF_RUMBLE,
 * both of its motors at the same strength, for as long as was asked) and
 * played; a new call changes that effect and plays it again. There the
 * player's level is over the app's strength here, from ZY_RUMBLE_LEVEL as a
 * percent (not set, 100; 0 is Off, and then nothing runs), and a level
 * above Off never makes a strength above nothing into nothing.
 *
 * It never runs on, either way. The kernel stops an effect at the end of
 * its length, and the system a wish at the end of its own; this file stops
 * it too the moment the system pauses the app or tells it to leave, and at
 * zy_close: a wish of nothing, or the effect stopped. An app that ends any
 * other way closes the pipe or the node with it, and the system stops the
 * motor when the pipe closes, as the kernel takes an effect away with the
 * file that gave it. */
#include "internal.h"

#include <SDL.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define MS_MOST ZY__RUMBLE_MS_MOST

/* The record written, and no signal for a pipe whose reader has gone: a
 * write to one is SIGPIPE, which ends a program that never asked to hear
 * it. Held back for this thread over the write, and taken here when the
 * write made one, so the app's own handling of the signal is as it was. */
bool zy__pipe_put(int fd, const unsigned char *record, size_t n)
{
	sigset_t pipe_sig, before, waiting;
	bool was;
	ssize_t w;
	int e;

	sigemptyset(&pipe_sig);
	sigaddset(&pipe_sig, SIGPIPE);
	sigpending(&waiting);
	was = sigismember(&waiting, SIGPIPE) == 1;
	pthread_sigmask(SIG_BLOCK, &pipe_sig, &before);
	do w = write(fd, record, n);
	while (w < 0 && errno == EINTR);
	e = errno;
	if (w < 0 && e == EPIPE && !was) {
#ifdef __linux__
		const struct timespec none = { 0, 0 };

		while (sigtimedwait(&pipe_sig, NULL, &none) < 0 && errno == EINTR) {}
#else
		int sig;

		sigpending(&waiting);
		if (sigismember(&waiting, SIGPIPE) == 1) sigwait(&pipe_sig, &sig);
#endif
	}
	pthread_sigmask(SIG_SETMASK, &before, NULL);
	errno = e;
	return w == (ssize_t)n;
}

/* A wish to the system: the motor at `pct` for `ms`, or a stop (0, 0). The
 * pipe is opened at the first wish and kept; with nobody reading it yet it
 * does not open, and is asked again at the next. */
static bool wish(zy_app *app, const char *pipe, int pct, int ms)
{
	struct zy_rumble *r = &app->rumble;
	const unsigned char record[ZY__RUMBLE_RECORD] = {
		ZY__RUMBLE_MARK, (unsigned char)pct, (unsigned char)(ms & 0xff), (unsigned char)(ms >> 8),
	};

	if (r->pipe < 0) r->pipe = open(pipe, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (r->pipe < 0) return false;
	if (zy__pipe_put(r->pipe, record, sizeof record)) return true;
	if (errno == EPIPE) {
		/* Its reader has gone: asked anew at the next wish */
		close(r->pipe);
		r->pipe = -1;
	}
	return false;
}

/* "The pause is taken", said to the system once for a pause (internal.h,
 * ZY__PAUSED_MARK). The pipe is the motor's, opened once and kept for the
 * whole run: the system does not ask a pipe again for a second after its
 * writer closed it, so an end opened and closed for each word would make a
 * wish for the motor wait. With no ZY_PAUSED (a computer, an older system)
 * nothing is said, and the system stops the app after its 100 ms. */
static void paused_say(zy_app *app)
{
	static const unsigned char record[ZY__RUMBLE_RECORD] = { ZY__PAUSED_MARK, 0, 0, 0 };
	const char *pipe = getenv("ZY_PAUSED");
	struct zy_rumble *r = &app->rumble;

	if (!pipe || !*pipe) return;
	if (r->pipe < 0) r->pipe = open(pipe, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (r->pipe < 0) return;
	if (!zy__pipe_put(r->pipe, record, sizeof record) && errno == EPIPE) {
		/* Its reader has gone: asked anew at the next word or wish */
		close(r->pipe);
		r->pipe = -1;
	}
}

static void paused_answer(zy_app *app)
{
	/* The pause is over already (the app was stopped before it came here,
	 * and runs again): nothing is said late. The resume, when the app
	 * reads it, ends the wait. */
	if (zy__life_waits(app, ZY_EV_RESUME)) return;
	app->paused.told = false;
	app->paused.rounds = 0;
	/* The frame is shown; the library's sound comes to rest, and then the
	 * word, the last thing before the system stops the app */
	zy__sound_rest(true);
	paused_say(app);
}

void zy__paused_event(zy_app *app, zy_event_type type)
{
	if (type == ZY_EV_PAUSE) {
		/* Taken by a question, Details or the keyboard, which is cut by it
		 * and hands it on: the app's own loop has not seen it, and has
		 * saved nothing. It counts when the app's own zy_poll gives it. */
		if (app->modals > 0) return;
		app->paused.told = true;
		app->paused.rounds = 0;
	} else if (type == ZY_EV_RESUME) {
		/* Stopped and running again, answered or not */
		app->paused.told = false;
		app->paused.rounds = 0;
		zy__sound_rest(false);
	}
}

void zy__paused_shown(zy_app *app)
{
	/* A frame is the sign only once zy_poll has said "no event" since the
	 * pause: one shown from inside the app's handling of the event (a
	 * "Saving..." before the save) is not */
	if (app->paused.told && app->paused.rounds >= 1) paused_answer(app);
}

void zy__paused_round(zy_app *app)
{
	/* An app that shows no frame after a pause (nothing changed on its
	 * screen): the second time it finds no event, it has acted on the
	 * pause and is waiting */
	if (app->paused.told && ++app->paused.rounds >= 2) paused_answer(app);
}

/* The system's pipe, where the app was given one */
static const char *asked(void)
{
	const char *pipe = getenv("ZY_RUMBLE");

	return pipe && *pipe ? pipe : NULL;
}

/* The player's level as a share, 0 to 1 */
static float level(void)
{
	const char *env = getenv("ZY_RUMBLE_LEVEL");
	char *end;
	long v;

	if (!env || !*env) return 1.0f;
	v = strtol(env, &end, 10);
	if (*end || v < 0 || v > 100) return 1.0f;
	return (float)v / 100.0f;
}

#ifdef __linux__

#include <sys/ioctl.h>
#include <linux/input.h>

#define BITS(n) (((n) + 8 * sizeof(unsigned long) - 1) / (8 * sizeof(unsigned long)))

/* The pad's node, open for writing, where it has a motor; -1 where not */
static int node(zy_app *app)
{
	struct zy_rumble *r = &app->rumble;
	unsigned long ff[BITS(FF_MAX + 1)];
	const size_t per = 8 * sizeof(unsigned long);

	if (r->fd >= 0 || r->tried) return r->fd;
	r->tried = true;
	if (!app->input.node[0]) return -1;
	r->fd = open(app->input.node, O_RDWR | O_NONBLOCK | O_CLOEXEC);
	if (r->fd < 0) return -1;
	memset(ff, 0, sizeof ff);
	if (ioctl(r->fd, EVIOCGBIT(EV_FF, sizeof ff), ff) < 0 || !((ff[FF_RUMBLE / per] >> (FF_RUMBLE % per)) & 1ul)) {
		close(r->fd);
		r->fd = -1;
	}
	return r->fd;
}

/* The effect started (1) or stopped (0) */
static bool play(zy_app *app, int value)
{
	struct zy_rumble *r = &app->rumble;
	struct input_event ev;
	ssize_t n;

	memset(&ev, 0, sizeof ev);
	ev.type = EV_FF;
	ev.code = (unsigned short)r->effect;
	ev.value = value;
	do n = write(r->fd, &ev, sizeof ev);
	while (n < 0 && errno == EINTR);
	return n == (ssize_t)sizeof ev;
}

static bool run(zy_app *app, float strength, int ms)
{
	struct zy_rumble *r = &app->rumble;
	struct ff_effect e;
	unsigned magnitude = (unsigned)(strength * 65535.0f + 0.5f);

	if (node(app) < 0) return false;
	memset(&e, 0, sizeof e);
	e.type = FF_RUMBLE;
	/* -1 the first time: the kernel gives the effect its number, and the
	 * same number changes it from then on */
	e.id = (short)r->effect;
	e.replay.length = (unsigned short)ms;
	if (magnitude < 1) magnitude = 1;
	if (magnitude > 65535) magnitude = 65535;
	e.u.rumble.strong_magnitude = (unsigned short)magnitude;
	e.u.rumble.weak_magnitude = (unsigned short)magnitude;
	if (ioctl(r->fd, EVIOCSFF, &e) < 0) return false;
	r->effect = e.id;
	return play(app, 1);
}

/* The direct way stopped and let go of */
static void halt(zy_app *app)
{
	struct zy_rumble *r = &app->rumble;

	if (r->fd >= 0 && r->effect >= 0) play(app, 0);
}

static void drop(zy_app *app)
{
	struct zy_rumble *r = &app->rumble;

	/* Closing the node takes the effect away with it */
	if (r->fd >= 0) close(r->fd);
	r->fd = -1;
	r->effect = -1;
	r->tried = false;
}

#else

static bool run(zy_app *app, float strength, int ms)
{
	(void)app;
	(void)strength;
	(void)ms;
	return false;
}

static void halt(zy_app *app) { (void)app; }
static void drop(zy_app *app) { (void)app; }

#endif

void zy__rumble_stop(zy_app *app)
{
	struct zy_rumble *r = &app->rumble;

	if (!r->on) return;
	r->on = false;
	/* The system is told, where it runs the motor; a wish it does not take
	 * changes nothing, since it stops the motor itself when the app is
	 * paused or ends */
	if (r->pipe >= 0) wish(app, "", 0, 0);
	else halt(app);
}

void zy__rumble_close(zy_app *app)
{
	struct zy_rumble *r = &app->rumble;

	zy__rumble_stop(app);
	if (r->pipe >= 0) close(r->pipe);
	r->pipe = -1;
	drop(app);
}

void zy__rumble_tick(zy_app *app)
{
	struct zy_rumble *r = &app->rumble;

	if (!r->on || (Sint32)(SDL_GetTicks() - r->until) < 0) return;
	/* Its time is over. The system ended its own run by itself: nothing
	 * to tell it */
	if (r->pipe >= 0) r->on = false;
	else zy__rumble_stop(app);
}

bool zy_rumble(zy_app *app, float strength, int ms)
{
	const char *pipe = asked();

	if (!app || !app->facts.rumble || !zy_allowed(app, "rumble")) return false;
	if (!(strength > 0) || ms <= 0) {
		zy__rumble_stop(app);
		return false;
	}
	if (strength > 1) strength = 1;
	if (ms > MS_MOST) ms = MS_MOST;
	if (pipe) {
		/* The system's to run, at the player's level as the system has it */
		int pct = (int)(strength * 100.0f + 0.5f);

		if (!wish(app, pipe, pct < 1 ? 1 : pct, ms)) return false;
	} else {
		const float share = level();

		if (share <= 0 || !run(app, strength * share, ms)) return false;
	}
	app->rumble.on = true;
	app->rumble.until = SDL_GetTicks() + (Uint32)ms;
	return true;
}
