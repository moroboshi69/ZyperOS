/* SPDX-License-Identifier: MIT */
/* The buttons and the sticks.
 *
 * On a handheld they come from the pad's own node under /dev/input, which
 * the facts name (facts.c): opened read only, read without waiting, and
 * never grabbed, since the system reads the same pad for MENU and the
 * volume. Each report is looked up in the facts; a code the facts do not
 * give a button (MENU, a brightness key) is not an app's and is dropped
 * here.
 *
 * With no such pad (a computer), the keyboard is the buttons, by the keys'
 * places on a US keyboard, the map ZyperOS's own desk mode has:
 *
 *   arrows              the d-pad
 *   X, Z                A, B
 *   S, A                X, Y
 *   Q, W                L1, R1
 *   E, R                L2, R2
 *   Return              START
 *   Right Shift, Backspace   SELECT
 */
#include "internal.h"

#include <SDL.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifdef __linux__
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <linux/input.h>
#define ZY_EV_SYN_ EV_SYN
#define ZY_EV_KEY_ EV_KEY
#define ZY_EV_ABS_ EV_ABS
#else
/* The kernel's numbers for the kinds of report, where its header is not */
#define ZY_EV_SYN_ 0
#define ZY_EV_KEY_ 1
#define ZY_EV_ABS_ 3
#endif

static void push(zy_app *app, zy_event_type type, zy_button_id b)
{
	struct zy_input *in = &app->input;
	zy_event *slot;

	if (in->count == ZY_QUEUE) {
		/* Nobody polled for ZY_QUEUE events: the oldest goes, and it is
		 * said once for as long as the queue stays that full. zy_button
		 * stays right, since it is the state and not the queue */
		if (!in->dropping)
			fprintf(stderr, "libzyper: %d button events waited and nobody read them (zy_poll): "
			                "the oldest are dropped from here on\n", ZY_QUEUE);
		in->dropping = true;
		in->head = (in->head + 1) % ZY_QUEUE;
		in->count--;
	}
	slot = &in->queue[(in->head + in->count) % ZY_QUEUE];
	slot->type = type;
	slot->button = b;
	in->count++;
}

static void set(zy_app *app, zy_button_id b, bool down)
{
	if (app->input.down[b] == down) return;
	app->input.down[b] = down;
	if (!down && app->input.swallow[b]) {
		/* Pressed inside a question or the keyboard: its release is not
		 * the app's */
		app->input.swallow[b] = false;
		return;
	}
	push(app, down ? ZY_EV_DOWN : ZY_EV_UP, b);
}

void zy__input_set(zy_app *app, zy_button_id b, bool down)
{
	if (b >= 0 && b < ZY_BUTTONS && app->facts.button[b].how != ZY_HOW_NONE) set(app, b, down);
}

bool zy__input_room(zy_app *app, int n)
{
	return app->input.count + n <= ZY_QUEUE;
}

void zy__input_reset(zy_app *app)
{
	memset(app->input.down, 0, sizeof app->input.down);
	memset(app->input.swallow, 0, sizeof app->input.swallow);
}

void zy__modal_open(zy_app *app, struct zy_modal *m)
{
	memcpy(m->down, app->input.down, sizeof m->down);
	app->modals++;
}

void zy__modal_close(zy_app *app, const struct zy_modal *m)
{
	struct zy_input *in = &app->input;
	int b;

	if (app->modals > 0) app->modals--;
	/* What still waits was pressed while it was open */
	in->head = in->count = 0;
	in->dropping = false;
	for (b = 0; b < ZY_BUTTONS; b++) {
		if (m->down[b] && !in->down[b]) push(app, ZY_EV_UP, (zy_button_id)b);
		in->swallow[b] = !m->down[b] && in->down[b];
	}
}

bool zy__modal_cut(zy_app *app, zy_event_type type)
{
	if (type == ZY_EV_PAUSE || type == ZY_EV_QUIT) return true;
	/* The second card out: what was asked may be about a file on it */
	return type == ZY_EV_CARD && !zy_dir(app, ZY_DIR_CARD2);
}

void zy__input_range(zy_app *app, zy_stick_id stick, int min, int max, int flat)
{
	int a;

	for (a = 0; a < 2; a++) {
		struct zy_axis *ax = &app->input.stick_axis[stick][a];

		ax->min = min;
		ax->max = max;
		ax->flat = flat;
		ax->value = (min + max) / 2;
		ax->known = max > min;
	}
}

void zy__input_report(zy_app *app, int type, int code, int value)
{
	const struct zy_facts *f = &app->facts;
	int b, s;

	if (type == ZY_EV_KEY_) {
		/* 2 is the kernel's own repeat of a held key: no news */
		if (value == 2) return;
		for (b = 0; b < ZY_BUTTONS; b++)
			if (f->button[b].how == ZY_HOW_KEY && f->button[b].code == code)
				set(app, (zy_button_id)b, value != 0);
		return;
	}
	if (type != ZY_EV_ABS_) return;
	/* A d-pad that is a hat: one axis is two buttons */
	for (b = 0; b < ZY_BUTTONS; b++)
		if (f->button[b].how == ZY_HOW_AXIS && f->button[b].code == code)
			set(app, (zy_button_id)b, f->button[b].sign < 0 ? value < 0 : value > 0);
	for (s = 0; s < 2; s++) {
		if (!f->stick[s].present) continue;
		if (f->stick[s].axis_x == code) app->input.stick_axis[s][0].value = value;
		if (f->stick[s].axis_y == code) app->input.stick_axis[s][1].value = value;
	}
}

/* The keyboard, by SDL's scancodes */
static const struct { int scancode; zy_button_id b; } KEYS[] = {
	{ SDL_SCANCODE_UP, ZY_UP },       { SDL_SCANCODE_DOWN, ZY_DOWN },
	{ SDL_SCANCODE_LEFT, ZY_LEFT },   { SDL_SCANCODE_RIGHT, ZY_RIGHT },
	{ SDL_SCANCODE_X, ZY_A },         { SDL_SCANCODE_Z, ZY_B },
	{ SDL_SCANCODE_S, ZY_X },         { SDL_SCANCODE_A, ZY_Y },
	{ SDL_SCANCODE_Q, ZY_L1 },        { SDL_SCANCODE_W, ZY_R1 },
	{ SDL_SCANCODE_E, ZY_L2 },        { SDL_SCANCODE_R, ZY_R2 },
	{ SDL_SCANCODE_RETURN, ZY_START }, { SDL_SCANCODE_KP_ENTER, ZY_START },
	{ SDL_SCANCODE_RSHIFT, ZY_SELECT }, { SDL_SCANCODE_BACKSPACE, ZY_SELECT },
};

void zy__input_key(zy_app *app, int scancode, bool down)
{
	size_t i;

	/* The pad is the buttons where there is one */
	if (app->input.fd >= 0) return;
	for (i = 0; i < sizeof KEYS / sizeof KEYS[0]; i++)
		if (KEYS[i].scancode == scancode && app->facts.button[KEYS[i].b].how != ZY_HOW_NONE)
			set(app, KEYS[i].b, down);
}

#ifdef __linux__

#define BITS(n) (((n) + 8 * sizeof(unsigned long) - 1) / (8 * sizeof(unsigned long)))

static bool bit(const unsigned long *bits, int n)
{
	const size_t per = 8 * sizeof(unsigned long);

	return n >= 0 && ((bits[(size_t)n / per] >> ((size_t)n % per)) & 1ul) != 0;
}

/* Whether the node sends the codes the facts give A, B and START: the pad,
 * where the facts name none */
static bool sends_the_buttons(const struct zy_facts *f, const unsigned long *keys)
{
	static const zy_button_id need[] = { ZY_A, ZY_B, ZY_START };
	size_t i;

	for (i = 0; i < sizeof need / sizeof need[0]; i++) {
		const struct zy_fact_button *b = &f->button[need[i]];

		if (b->how != ZY_HOW_KEY || b->code < 0 || b->code > KEY_MAX || !bit(keys, b->code))
			return false;
	}
	return true;
}

/* What is held and where the sticks are, asked of the node itself: at the
 * start, and after the kernel says reports were lost (SYN_DROPPED) */
static void read_state(zy_app *app, bool say)
{
	const struct zy_facts *f = &app->facts;
	unsigned long keys[BITS(KEY_MAX + 1)];
	struct input_absinfo abs;
	int b, s;

	memset(keys, 0, sizeof keys);
	if (ioctl(app->input.fd, EVIOCGKEY(sizeof keys), keys) >= 0) {
		for (b = 0; b < ZY_BUTTONS; b++) {
			const bool down = f->button[b].how == ZY_HOW_KEY && f->button[b].code <= KEY_MAX &&
			                  bit(keys, f->button[b].code);

			if (f->button[b].how != ZY_HOW_KEY) continue;
			if (say) set(app, (zy_button_id)b, down);
			else app->input.down[b] = down;
		}
	}
	for (b = 0; b < ZY_BUTTONS; b++) {
		if (f->button[b].how != ZY_HOW_AXIS) continue;
		if (ioctl(app->input.fd, EVIOCGABS(f->button[b].code), &abs) < 0) continue;
		if (say) zy__input_report(app, EV_ABS, f->button[b].code, abs.value);
		else app->input.down[b] = f->button[b].sign < 0 ? abs.value < 0 : abs.value > 0;
	}
	for (s = 0; s < 2; s++) {
		const int code[2] = { f->stick[s].axis_x, f->stick[s].axis_y };
		int a;

		if (!f->stick[s].present) continue;
		for (a = 0; a < 2; a++) {
			struct zy_axis *ax = &app->input.stick_axis[s][a];

			if (ioctl(app->input.fd, EVIOCGABS(code[a]), &abs) < 0) continue;
			ax->min = abs.minimum;
			ax->max = abs.maximum;
			ax->flat = abs.flat;
			ax->value = abs.value;
			ax->known = abs.maximum > abs.minimum;
		}
	}
}

void zy__input_open(zy_app *app)
{
	const struct zy_facts *f = &app->facts;
	struct dirent *e;
	DIR *d;

	app->input.fd = -1;
	app->input.node[0] = '\0';
	if (!(d = opendir("/dev/input"))) return;
	while ((e = readdir(d))) {
		unsigned long keys[BITS(KEY_MAX + 1)];
		char path[300], name[128] = "";
		int fd;

		if (strncmp(e->d_name, "event", 5) != 0) continue;
		snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
		fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0) continue;
		memset(keys, 0, sizeof keys);
		if (f->pad[0]) {
			/* The facts name the pad: that node and no other */
			if (ioctl(fd, EVIOCGNAME(sizeof name - 1), name) >= 0 && strcmp(name, f->pad) == 0) {
				app->input.fd = fd;
				break;
			}
		} else if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) >= 0 && sends_the_buttons(f, keys)) {
			app->input.fd = fd;
			break;
		}
		close(fd);
	}
	/* The node's path is kept for the motor, which is the pad's own */
	if (app->input.fd >= 0 && e) snprintf(app->input.node, sizeof app->input.node, "/dev/input/%.40s", e->d_name);
	closedir(d);
	if (app->input.fd >= 0) read_state(app, false);
}

void zy__input_close(zy_app *app)
{
	if (app->input.fd >= 0) close(app->input.fd);
	app->input.fd = -1;
}

/* What the pad sent while the app was stopped was pressed in the system's
 * menu over it, not in the app: read past it, and ask the pad what is held
 * now */
static void resume_pad(zy_app *app)
{
	struct input_event ev[32];

	if (app->input.fd < 0) return;
	for (;;) {
		const ssize_t n = read(app->input.fd, ev, sizeof ev);

		if (n < 0 && errno == EINTR) continue;
		if (n <= 0) break;
	}
	read_state(app, false);
}

static void pump_pad(zy_app *app)
{
	struct input_event ev[32];

	while (app->input.fd >= 0) {
		const ssize_t n = read(app->input.fd, ev, sizeof ev);
		size_t i;

		if (n < 0 && errno == EINTR) continue;
		if (n < 0 && errno == EAGAIN) return;
		if (n <= 0) {
			/* The pad is gone (ENODEV): nothing is held any more */
			int b;

			for (b = 0; b < ZY_BUTTONS; b++) set(app, (zy_button_id)b, false);
			zy__input_close(app);
			return;
		}
		for (i = 0; i < (size_t)n / sizeof ev[0]; i++) {
			if (ev[i].type == EV_SYN && ev[i].code == SYN_DROPPED) read_state(app, true);
			else zy__input_report(app, ev[i].type, ev[i].code, ev[i].value);
		}
	}
}

#else

void zy__input_open(zy_app *app) { app->input.fd = -1; }
void zy__input_close(zy_app *app) { app->input.fd = -1; }
static void pump_pad(zy_app *app) { (void)app; }
static void resume_pad(zy_app *app) { (void)app; }

#endif

void zy__input_resume(zy_app *app)
{
	app->input.head = app->input.count = 0;
	app->input.dropping = false;
	zy__input_reset(app);
	resume_pad(app);
}

void zy__input_pump(zy_app *app)
{
	SDL_Event e;

	/* With a script, the script is the buttons: nobody's hand changes what
	 * it draws */
	if (app->script.on) zy__keys_pump(app);
	else pump_pad(app);
	while (SDL_PollEvent(&e)) {
		if (e.type == SDL_QUIT) zy__life_push(app, ZY_EV_QUIT);
		else if (app->script.on) continue;
		else if (e.type == SDL_KEYDOWN && !e.key.repeat) zy__input_key(app, e.key.keysym.scancode, true);
		else if (e.type == SDL_KEYUP) zy__input_key(app, e.key.keysym.scancode, false);
	}
}

/* ---- What an app calls ---- */

/* What the system said since the last look (life.c), into the app's queue
 * of such events, in its order */
static void life_pull(zy_app *app)
{
	zy_event_type life;

	while ((life = zy__life_next()) != ZY_EV_NONE) {
		if (life == ZY_EV_RESUME) zy__input_resume(app);
		/* The app is about to be stopped or to leave: the motor stops
		 * now, not when the app next runs */
		else zy__rumble_stop(app);
		zy__life_push(app, life);
	}
}

bool zy_poll(zy_app *app, zy_event *event)
{
	zy_event none = { ZY_EV_NONE, ZY_A, 0, ZY_CARD_DONE, ZY_SEND_NONE };
	zy_event_type life;
	struct zy_input *in;

	if (event) *event = none;
	if (!app) return false;
	in = &app->input;
	/* Under a script a frame is one round of the app's loop. The round
	 * before this one ended with no event left and showed nothing: it is
	 * counted here, as the next begins, once however often the app asks
	 * in a round. */
	/* A round that showed nothing has its cost said as it ends, where
	 * that is asked for: what an app made ready between two frames */
	if (app->drained) zy__cost_say(app, false);
	if (app->script.on && app->drained) zy__frame_unshown(app);
	life_pull(app);
	zy__rumble_tick(app);
	if (zy__dirs_tick(app)) zy__life_push(app, ZY_EV_CARD);
	if ((life = zy__card_tick(app)) != ZY_EV_NONE) zy__life_push(app, life);
	if (zy__image_tick(app)) zy__life_push(app, ZY_EV_IMAGE);
	if (zy__send_tick(app)) zy__life_push(app, ZY_EV_SEND_DONE);
	if (zy__lookup_tick(app)) zy__life_push(app, ZY_EV_LOOKUP);
	if (zy__net_tick(app)) zy__life_push(app, ZY_EV_NET);
	zy__input_pump(app);
	while (app->life_count) {
		none.type = app->life[app->life_head];
		app->life_head = (app->life_head + 1) % ZY_LIFE;
		app->life_count--;
		if (none.type == ZY_EV_CARD_DONE) zy__card_take(app, &none.id, &none.result);
		/* How far a copy is, of the copy that is still at work: one that
		 * has ended since has its ZY_EV_CARD_DONE, and no more of these */
		if (none.type == ZY_EV_CARD_PROGRESS && !(none.id = zy__card_pending(app))) {
			none.type = ZY_EV_NONE;
			continue;
		}
		/* A picture decoded: one cancelled since has no event */
		if (none.type == ZY_EV_IMAGE && !(none.id = zy__image_said(app))) {
			none.type = ZY_EV_NONE;
			continue;
		}
		/* A send's end: its number and what came of it */
		if (none.type == ZY_EV_SEND_DONE && !zy__send_take(app, &none.id, &none.send)) {
			none.type = ZY_EV_NONE;
			continue;
		}
		/* A name looked up: the same */
		if (none.type == ZY_EV_LOOKUP && !(none.id = zy__lookup_said(app))) {
			none.type = ZY_EV_NONE;
			continue;
		}
		/* A pause that goes to the app is answered to the system once the
		 * app has acted on it (rumble.c, "the pause is taken") */
		zy__paused_event(app, none.type);
		if (event) *event = none;
		return true;
	}
	if (!in->count) {
		in->dropping = false;
		/* The round's events are read: what comes now is the next round's */
		app->drained = true;
		app->rounds++;
		zy__paused_round(app);
		return false;
	}
	if (event) *event = in->queue[in->head];
	in->head = (in->head + 1) % ZY_QUEUE;
	in->count--;
	return true;
}

bool zy__life_waits(zy_app *app, zy_event_type type)
{
	int i;

	life_pull(app);
	for (i = 0; i < app->life_count; i++)
		if (app->life[(app->life_head + i) % ZY_LIFE] == type) return true;
	return false;
}

bool zy_button(zy_app *app, zy_button_id button)
{
	return app && button >= 0 && button < ZY_BUTTONS && app->input.down[button];
}

bool zy_stick(zy_app *app, zy_stick_id stick, float *x, float *y)
{
	const struct zy_axis *ax;
	float v[2], len, dead, reach, k;
	int a;

	if (x) *x = 0.0f;
	if (y) *y = 0.0f;
	if (!app || (stick != ZY_STICK_LEFT && stick != ZY_STICK_RIGHT) || !app->facts.stick[stick].present)
		return false;
	ax = app->input.stick_axis[stick];
	if (!ax[0].known || !ax[1].known) return true;
	/* Each axis from its middle, in the pad's units; the reach is the
	 * shorter of the two half ranges, so a full push is 1 both ways */
	reach = 0.0f;
	dead = (float)app->facts.stick[stick].dead;
	for (a = 0; a < 2; a++) {
		const float half = (float)(ax[a].max - ax[a].min) / 2.0f;

		v[a] = (float)ax[a].value - (float)(ax[a].max + ax[a].min) / 2.0f;
		if (a == 0 || half < reach) reach = half;
		if ((float)ax[a].flat > dead) dead = (float)ax[a].flat;
	}
	len = sqrtf(v[0] * v[0] + v[1] * v[1]);
	if (len <= dead || reach <= dead) return true;
	/* The dead middle is a circle, and the push starts from 0 at its edge:
	 * no jump, and a diagonal is as free as a straight push */
	k = (len - dead) / (reach - dead) / len;
	for (a = 0; a < 2; a++) {
		v[a] *= k;
		if (v[a] > 1.0f) v[a] = 1.0f;
		if (v[a] < -1.0f) v[a] = -1.0f;
	}
	if (x) *x = v[0];
	if (y) *y = v[1];
	return true;
}

bool zy_has(zy_app *app, unsigned what)
{
	static const struct { unsigned bit; zy_button_id b; } BUTTON[] = {
		{ ZY_HAS_L2, ZY_L2 }, { ZY_HAS_R2, ZY_R2 }, { ZY_HAS_L3, ZY_L3 }, { ZY_HAS_R3, ZY_R3 },
	};
	const unsigned known = ZY_HAS_LSTICK | ZY_HAS_RSTICK | ZY_HAS_L2 | ZY_HAS_R2 | ZY_HAS_L3 |
	                       ZY_HAS_R3 | ZY_HAS_RUMBLE | ZY_HAS_LIGHTS;
	size_t i;

	/* A bit of a later level: this library cannot say the handheld has it */
	if (!app || !what || (what & ~known)) return false;
	if ((what & ZY_HAS_LSTICK) && !app->facts.stick[ZY_STICK_LEFT].present) return false;
	if ((what & ZY_HAS_RSTICK) && !app->facts.stick[ZY_STICK_RIGHT].present) return false;
	if ((what & ZY_HAS_RUMBLE) && !app->facts.rumble) return false;
	if ((what & ZY_HAS_LIGHTS) && !app->facts.lights) return false;
	for (i = 0; i < sizeof BUTTON / sizeof BUTTON[0]; i++)
		if ((what & BUTTON[i].bit) && app->facts.button[BUTTON[i].b].how == ZY_HOW_NONE) return false;
	return true;
}

const char *zy_button_label(zy_app *app, zy_button_id button)
{
	if (!app || button < 0 || button >= ZY_BUTTONS || app->facts.button[button].how == ZY_HOW_NONE)
		return "";
	return app->facts.button[button].label;
}
