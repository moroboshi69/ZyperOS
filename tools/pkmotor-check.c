/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-pkmotor: a port's rumble on a plain motor line (tools/pkmotor.h)
 * and the strength it goes on at (tools/pkcopy.h's pkcopy_share).
 *
 * The effects on a clock moved by hand: a play, its length, its end, a
 * delay, a repeat, a change while it plays, a stop, an erase, two at once,
 * every one stopped, a port that goes quiet, the clock's wrap; and a line
 * nobody asked for, which stays low and wakes nobody. Then, on Linux, the
 * helper itself on a file: started by the first play alone, high while it
 * plays, and low and gone when portkeys ends the pad, exits or is killed. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "pkcopy.h"
#include "../src/device/evcode.h"

static int fails, checks;

static void ck(int ok, const char *what)
{
	checks++;
	if (ok) return;
	fails++;
	printf("  FAIL %s\n", what);
}

static void up(pkm *k, int slot, unsigned strong, unsigned length, unsigned delay, unsigned now)
{
	pkm_take(k, &(pkm_order){ .op = PKM_UPLOAD, .slot = (uint8_t)slot, .strong = (uint16_t)strong,
	                          .length = (uint16_t)length, .delay = (uint16_t)delay }, now);
}
static void play(pkm *k, int slot, int count, unsigned now)
{
	pkm_take(k, &(pkm_order){ .op = PKM_PLAY, .slot = (uint8_t)slot, .count = count }, now);
}
static void op(pkm *k, int what, int slot, unsigned now)
{
	pkm_take(k, &(pkm_order){ .op = (uint8_t)what, .slot = (uint8_t)slot }, now);
}
/* Milliseconds high in [from, to), going by the wakes the helper would have:
 * at each it looks, and between them nothing may change */
static unsigned high(pkm *k, unsigned from, unsigned to)
{
	unsigned t = from, n = 0;

	while ((int)(to - t) > 0) {
		const bool on = pkm_pin(k, t);
		unsigned w = pkm_wake(k, t), left = to - t;

		if (w == 0) { ck(0, "a wake of 0 ms: the helper would spin"); return n; }
		if (w > left) w = left;
		if (on) n += w;
		t += w;
	}
	return n;
}

static void effects(unsigned t)
{
	pkm k;

	pkm_init(&k);
	ck(!pkm_pin(&k, t) && pkm_wake(&k, t) == BM_NEVER, "a line nobody asked for: low, and no wake");
	up(&k, 0, 0xFFFF, 64, 0, t);
	ck(!pkm_pin(&k, t) && pkm_wake(&k, t) == BM_NEVER, "an upload alone plays nothing");
	play(&k, 0, 1, t);
	ck(high(&k, t, t + 500) == 64, "Apotris's buzz: 64 ms at full strength, high for 64 ms, then low");
	ck(pkm_wake(&k, t + 500) == BM_NEVER, "and no wake after it");
	up(&k, 0, 0xFFFF, 64, 0, t + 500);
	ck(!pkm_pin(&k, t + 500), "an effect changed after its end does not play");

	pkm_init(&k); up(&k, 0, 0x8000, 0, 0, t); play(&k, 0, 1, t);
	ck(high(&k, t, t + 1000) == 500, "half strength: the line high half the time, as brick_motor.h has it");
	play(&k, 0, 0, t + 1000);
	ck(high(&k, t + 1000, t + 1500) == 0 && pkm_wake(&k, t + 1500) == BM_NEVER, "stopped: low at once");

	pkm_init(&k); up(&k, 0, 0xFFFF, 0xFFFF, 0, t); play(&k, 0, 1, t);
	up(&k, 0, 0, 0xFFFF, 0, t + 100); play(&k, 0, 1, t + 100);
	ck(high(&k, t + 100, t + 9000) == 0, "SDL's stop, the effect at strength 0 played again: low");

	pkm_init(&k); up(&k, 0, 0xFFFF, 100, 50, t); play(&k, 0, 2, t);
	ck(high(&k, t, t + 50) == 0 && high(&k, t + 50, t + 150) == 100 && high(&k, t + 150, t + 200) == 0 &&
	   high(&k, t + 200, t + 300) == 100 && high(&k, t + 300, t + 900) == 0, "a delay, and two plays of it");

	pkm_init(&k); up(&k, 0, 0xFFFF, 100, 0, t); play(&k, 0, 1, t);
	up(&k, 0, 0xFFFF, 100, 0, t + 80);
	ck(high(&k, t + 80, t + 500) == 100, "changed while it plays: its length from there");

	pkm_init(&k); up(&k, 0, 0xFFFF, 0, 0, t); up(&k, 1, 0xFFFF, 100, 0, t); play(&k, 0, 1, t); play(&k, 1, 1, t);
	op(&k, PKM_ERASE, 0, t + 50);
	ck(high(&k, t + 50, t + 500) == 50, "one of two erased, as a port's end erases them: the other to its end");
	op(&k, PKM_ERASE, 1, t + 500); play(&k, 1, 1, t + 500);
	ck(high(&k, t + 500, t + 900) == 0, "an erased effect played is nothing");

	pkm_init(&k); up(&k, 0, 0xFFFF, 0, 0, t); up(&k, 5, 0xFFFF, 0, 0, t); play(&k, 0, 1, t); play(&k, 5, 1, t);
	op(&k, PKM_HUSH, 0, t + 10);
	ck(high(&k, t + 10, t + 9000) == 0, "every one stopped (the in-game menu): low, and it stays");

	pkm_init(&k); up(&k, 0, 0xFFFF, 0, 0, t); play(&k, 0, 1, t);
	ck(high(&k, t, t + 20000) == BM_QUIET_MS, "a port that says no more: off after BM_QUIET_MS, as a Diatom game");
	play(&k, 0, 1, t + 20000);
	ck(pkm_pin(&k, t + 20000), "and on again at its next word");

	pkm_init(&k); up(&k, 200, 0xFFFF, 0, 0, t); play(&k, 200, 1, t);
	ck(!pkm_pin(&k, t), "an effect past the last is none");
}

/* A port's pad keeps its own buttons' numbers with a USB pad's sticks on it.
 * number() is SDL's: the codes from BTN_JOYSTICK on, then those below. */
#define LONG (8 * (int)sizeof(long))
static int number(const unsigned long *keys, int code)
{
	int n = 0;

	for (int i = 0; i < 0x300; i++) {
		const int k = (0x120 + i) % 0x300;

		if (k == code) return n;
		n += (int)((keys[k / LONG] >> (k % LONG)) & 1);
	}
	return -1;
}

static void clicks(void)
{
	static const struct { const char *who; bool add; int code[20]; } PADS[] = {
		{ "the Pixel 2's pad, its d-pad and MENU after them, gets no clicks", false,
		  { EVC_BTN_SOUTH, EVC_BTN_EAST, EVC_BTN_NORTH, EVC_BTN_WEST, EVC_BTN_TL, EVC_BTN_TR, EVC_BTN_TL2, EVC_BTN_TR2,
		    EVC_BTN_SELECT, EVC_BTN_START, EVC_BTN_DPAD_UP, EVC_BTN_DPAD_DOWN, EVC_BTN_DPAD_LEFT, EVC_BTN_DPAD_RIGHT,
		    EVC_BTN_TRIGGER_HAPPY1 } },
		{ "the Brick's has both already", true,
		  { EVC_BTN_SOUTH, EVC_BTN_EAST, EVC_BTN_SELECT, EVC_BTN_START, EVC_BTN_MODE, EVC_BTN_THUMBL, EVC_BTN_THUMBR,
		    EVC_BTN_DPAD_UP, EVC_BTN_DPAD_DOWN } },
		{ "one with nothing after them gets both", true, { EVC_BTN_SOUTH, EVC_BTN_EAST, EVC_BTN_START } },
		{ "one with the right click alone gets none", false, { EVC_BTN_SOUTH, EVC_BTN_THUMBR } },
		{ "one with a key below BTN_JOYSTICK, numbered last, gets none", false, { EVC_BTN_SOUTH, EVC_KEY_VOLUMEUP } },
	};

	for (int i = 0; i < (int)(sizeof PADS / sizeof PADS[0]); i++) {
		unsigned long was[0x300 / LONG + 1] = { 0 }, now[0x300 / LONG + 1];
		bool same = true;

		for (int k = 0; k < 20 && PADS[i].code[k]; k++)
			was[PADS[i].code[k] / LONG] |= 1ul << (PADS[i].code[k] % LONG);
		ck(pkcopy_clicks(was) == PADS[i].add, PADS[i].who);
		memcpy(now, was, sizeof now);
		now[EVC_BTN_THUMBL / LONG] |= 1ul << (EVC_BTN_THUMBL % LONG);
		now[EVC_BTN_THUMBR / LONG] |= 1ul << (EVC_BTN_THUMBR % LONG);
		for (int k = 0; k < 20 && PADS[i].code[k]; k++)
			same = same && number(was, PADS[i].code[k]) == number(now, PADS[i].code[k]);
		ck(same == PADS[i].add, "and only so do its own buttons keep their numbers");
	}
}

static void share(void)
{
	ck(pkcopy_share(0xFFFF, 100, 0xFFFF) == 0xFFFF && pkcopy_share(0x1234, 100, 0xFFFF) == 0x1234,
	   "Rumble Full: what the port asked");
	ck(pkcopy_share(0xFFFF, 0, 0xFFFF) == 0 && pkcopy_share(1, 0, 0xFFFF) == 0, "Rumble Off: none");
	ck(pkcopy_share(0xFFFF, 35, 0xFFFF) == 22937 && pkcopy_share(0xFFFF, 65, 0xFFFF) == 42598,
	   "Low 35%, Medium 65%, rounded");
	ck(pkcopy_share(0xFFFF, 100, 0x8000) == 0x8000 && pkcopy_share(0xFFFF, 50, 0) == 0, "times the port's own gain");
	ck(pkcopy_share(0xFFFF, 100, 0xFFFF) == 0xFFFF && pkcopy_share(0xFFFF, 200, 0xFFFF) == 0xFFFF, "never over all of it");
}

static void kernels(void)
{
	ck(!pkcopy_ff_safe("4.9.191+", false) && !pkcopy_ff_safe("4.13.0", false) && !pkcopy_ff_safe("3.10.65", false),
	   "a kernel before 4.14 that gives no sign: no rumble for the port");
	ck(pkcopy_ff_safe("4.9.191+", true), "ZyperOS's 4.9, which gives it: rumble");
	ck(pkcopy_ff_safe("4.14.0", false) && pkcopy_ff_safe("5.15.147", false) && pkcopy_ff_safe("7.1.2", false),
	   "4.14 and later need none");
	ck(!pkcopy_ff_safe("", false) && !pkcopy_ff_safe(NULL, false), "a kernel that does not say: none");
}

#ifdef __linux__
static char pin_path[] = "/tmp/pkmotor-check.XXXXXX";
static int  opens;
static int pin_open(void) { opens++; return open(pin_path, O_WRONLY | O_CLOEXEC); }
static const pkmotor_line LINE = { pin_open };

static char level(void)
{
	char c = '?';
	int fd = open(pin_path, O_RDONLY);

	if (fd >= 0) { if (read(fd, &c, 1) != 1) c = '?'; close(fd); }
	return c;
}
static void nap(int ms) { nanosleep(&(struct timespec){ ms / 1000, (ms % 1000) * 1000000L }, NULL); }
/* Until the line is at `want`, 2 s at most */
static bool comes(char want)
{
	for (int i = 0; i < 200; i++) { if (level() == want) return true; nap(10); }
	return false;
}
static void start(pkmotor *m)
{
	ck(pkmotor_starts(m), "the first play starts the helper");
	pkmotor_order(m, &(pkm_order){ .op = PKM_UPLOAD, .strong = 0xFFFF });
	pkmotor_order(m, &(pkm_order){ .op = PKM_PLAY, .count = 1 });
}

/* pkcopy_hush over a motor with force feedback: a stop for each effect that
 * was asked to play, also one that should have ended by its own time, as an
 * upload may have made it longer; nothing for the others, and once */
static void hush(void)
{
	static pkcopy c;
	struct input_event e[8];
	int p[2];
	ssize_t n;

	if (pipe2(p, O_NONBLOCK)) { ck(0, "a pipe for the motor's events"); return; }
	c.fd = -1;
	c.ff = p[1];
	c.pct = 100;
	for (int k = 0; k < PKCOPY_EFFECTS; k++) c.real_id[k] = (int16_t)(20 + k);
	c.have[0] = c.have[1] = c.have[2] = true;
	c.count[0] = 1;
	c.until[0] = 1;                 /* long past */
	c.fx[0].replay.length = 100;
	c.count[2] = 3;
	c.until[2] = -1;                /* never ends by itself */
	c.count[3] = 1;                 /* erased */
	pkcopy_hush(&c);
	n = read(p[0], e, sizeof e);
	ck(n == 2 * (ssize_t)sizeof e[0] && e[0].type == EV_FF && e[0].code == 20 && e[0].value == 0 &&
	   e[1].type == EV_FF && e[1].code == 22 && e[1].value == 0,
	   "the in-game menu stops each effect asked to play, whatever its time says, and no other");
	pkcopy_hush(&c);
	ck(read(p[0], e, sizeof e) < 0, "and one that is stopped gets no second stop");
	close(p[0]);
	close(p[1]);
}

static void helper(void)
{
	pkmotor m;
	pid_t kid;
	int fd = mkstemp(pin_path), held, st;

	if (fd < 0 || write(fd, "0", 1) != 1) { ck(0, "a file for the line"); return; }
	close(fd);
	pkmotor_init(&m, NULL);
	ck(!pkmotor_starts(&m), "no line, no helper");
	pkmotor_init(&m, &LINE);
	pkmotor_order(&m, &(pkm_order){ .op = PKM_UPLOAD, .strong = 0xFFFF });
	ck(opens == 0 && m.to < 0, "a port that never plays opens no line and starts nothing");
	start(&m);
	ck(comes('1') && opens == 1, "it sets the line high");
	ck(!pkmotor_starts(&m), "one helper, not two");
	/* portkeys sets it low itself, and so does the helper as it ends: each
	 * seen, so the helper is through with the line before the next one */
	held = dup(m.to);
	pkmotor_end(&m);
	ck(level() == '0', "the pad closed: low");
	if ((fd = open(pin_path, O_WRONLY)) >= 0) { ck(pwrite(fd, "x", 1, 0) == 1, "a mark on the line"); close(fd); }
	close(held);
	ck(comes('0'), "and the helper sets it low as it ends");
	/* portkeys gone in every way it can go, the motor on */
	for (int how = 0; how < 3; how++) {
		static const char *const WHAT[] = { "portkeys exits: low", "portkeys is killed (KILL): low",
			                            "a TERM for everyone, portkeys and the helper: low" };
		int seen[2];
		char c;

		/* It exits when the line was seen high, however slow the computer:
		 * after a fixed time the line could be low again before the look */
		if (pipe(seen)) { ck(0, "a pipe"); return; }
		if ((kid = fork()) == 0) {
			close(seen[1]);
			pkmotor_init(&m, &LINE);
			setpgid(0, 0);
			start(&m);
			if (how == 0) { while (read(seen[0], &c, 1) < 0 && errno == EINTR) ; _exit(0); }
			for (;;) nap(1000);
		}
		close(seen[0]);
		setpgid(kid, kid);
		ck(comes('1'), "high while it lives");
		close(seen[1]);
		if (how == 1) kill(kid, SIGKILL);
		if (how == 2) kill(-kid, SIGTERM);
		while (waitpid(kid, &st, 0) < 0 && errno == EINTR) ;
		ck(comes('0'), WHAT[how]);
		nap(60);
		ck(level() == '0', "and it stays low");
	}
	unlink(pin_path);
}
#endif

int main(void)
{
	effects(1000);
	effects(0u - 300u);     /* the clock wraps inside each case */
	share();
	clicks();
	kernels();
#ifdef __linux__
	hush();
	helper();
#else
	printf("pkmotor: the helper's own part is Linux's, skipped here\n");
#endif
	if (fails) { printf("pkmotor: %d of %d FAILED\n", fails, checks); return 1; }
	printf("pkmotor: ok (%d checks)\n", checks);
	return 0;
}
