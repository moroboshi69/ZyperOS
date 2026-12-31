/* SPDX-License-Identifier: GPL-3.0-only */
/* zyhome over a pad another program takes for itself (EVIOCGRAB): the whole
 * of tools/zyhome.c, its main and all, on a stand-in pad and clock. A let-go
 * zyhome is not told of ends the hold all the same: START+SELECT let go of
 * under the grab makes nothing the MENU Button at ten seconds, and MENU let
 * go of there does not make START alone go home later. A hold that goes on
 * is counted on, grab or none. Linux only (its evdev headers). */
#ifdef __linux__
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <setjmp.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include "../src/ctl.h"

static char home_flag[128], menu_flag[128];
#undef CTL_HOME_FLAG
#define CTL_HOME_FLAG home_flag
#undef CTL_MENU_FLAG
#define CTL_MENU_FLAG menu_flag

/* What the player and the other program do, each at its time */
typedef enum { DOWN, UP, GRAB, LET_GO, FORGET, END } act;   /* FORGET: as if nothing was made MENU yet */
typedef struct { long at; act a; int code; } step;
enum { PAD = 1000 };                      /* the pad's files, from here on */

static const step *script;
static long clock_ms;
static bool grabbed;
static unsigned long state[(KEY_MAX + 1) / (8 * sizeof(long)) + 1];
static struct input_event queued;
static bool has_queued;
static int entries, files, opened, looks;
static jmp_buf over;

static int clock_double(clockid_t c, struct timespec *t)
{
	(void)c;
	t->tv_sec = clock_ms / 1000;
	t->tv_nsec = clock_ms % 1000 * 1000000;
	return 0;
}
static int sleep_double(const struct timespec *t, struct timespec *rem)
{
	(void)rem;
	clock_ms += t->tv_sec * 1000 + t->tv_nsec / 1000000;
	return 0;
}
static DIR *opendir_double(const char *p)
{
	if (strcmp(p, "/dev/input")) return NULL;   /* no program is looked for */
	entries = 0;
	return (DIR *)&entries;
}
static struct dirent *readdir_double(DIR *d)
{
	static struct dirent e;

	(void)d;
	if (entries++) return NULL;
	strcpy(e.d_name, "event0");
	return &e;
}
static int closedir_double(DIR *d) { (void)d; return 0; }
static int open_double(const char *p)
{
	if (strcmp(p, "/dev/input/event0")) { errno = ENOENT; return -1; }
	opened++;
	return PAD + files++;
}
static int close_double(int fd)
{
	if (fd < PAD) return close(fd);
	opened--;
	return 0;
}
static int ioctl_double(int fd, unsigned long r, void *p)
{
	(void)fd;
	if (_IOC_NR(r) == _IOC_NR(EVIOCGBIT(EV_KEY, 0))) memset(p, 0xff, _IOC_SIZE(r));
	else if (_IOC_NR(r) == _IOC_NR(EVIOCGKEY(0))) {
		looks++;
		memcpy(p, state, _IOC_SIZE(r) < sizeof state ? _IOC_SIZE(r) : sizeof state);
	} else return -1;
	return 0;
}
static ssize_t read_double(int fd, void *p, size_t n)
{
	if (fd < PAD) return read(fd, p, n);
	if (fd != PAD || !has_queued) { errno = EAGAIN; return -1; }
	has_queued = false;
	memcpy(p, &queued, sizeof queued);
	return sizeof queued;
}
/* Asleep until the next event zyhome is told of, or as long as it asked: the
 * pad's state goes on meanwhile, whoever holds the pad */
static int poll_double(struct pollfd *f, nfds_t n, int wait)
{
	const long till = clock_ms + (wait < 0 ? 1000000 : wait);

	(void)n;
	f[0].revents = 0;
	for (; script->at <= till; script++) {
		const size_t w = (size_t)script->code / (8 * sizeof(long));
		const unsigned long bit = 1ul << (size_t)script->code % (8 * sizeof(long));

		if (script->at > clock_ms) clock_ms = script->at;
		if (script->a == END) longjmp(over, 1);
		if (script->a == GRAB || script->a == LET_GO) { grabbed = script->a == GRAB; continue; }
		if (script->a == FORGET) {
			unlink(menu_flag);
			ctl_menu_write(ctl_dir(), "menu");
			continue;
		}
		if (script->a == DOWN) state[w] |= bit;
		else state[w] &= ~bit;
		if (grabbed) continue;
		memset(&queued, 0, sizeof queued);
		queued.type = EV_KEY;
		queued.code = (unsigned short)script->code;
		queued.value = script->a == DOWN;
		has_queued = true;
		script++;
		f[0].revents = POLLIN;
		return 1;
	}
	clock_ms = till;
	return 0;
}
static int kill_double(pid_t p, int s) { (void)p; (void)s; return -1; }

#define clock_gettime clock_double
#define nanosleep sleep_double
#define opendir opendir_double
#define readdir readdir_double
#define closedir closedir_double
#define open(p, ...) open_double(p)
#define close close_double
#define ioctl(fd, r, p) ioctl_double(fd, (unsigned long)(r), p)
#define read read_double
#define poll poll_double
#define kill kill_double
#define main zyhome_main
#define ZYHOME_INPUT_H "../src/device/pixel2_input.h"
#define ZYHOME_INPUT PIXEL2_IMAGE_INPUT
#include "zyhome.c"
#undef main

#define MENU   EVC_BTN_TRIGGER_HAPPY1
#define START  EVC_BTN_START
#define SELECT EVC_BTN_SELECT

static int fails;
static void ck(bool ok, const char *what)
{
	if (!ok) { printf("FAIL: %s\n", what); fails++; }
}
static bool homed, selected;
static int left_open;
/* zyhome from its start, with the MENU Button `as`, to the script's end */
static void run(const char *as, const step *s)
{
	char w[16];

	unlink(home_flag);
	unlink(menu_flag);
	ctl_menu_write(ctl_dir(), as);
	memset(state, 0, sizeof state);
	clock_ms = 100000;
	grabbed = has_queued = false;
	files = opened = looks = 0;
	static step at[32];
	int n = 0;

	do {
		at[n] = s[n];
		at[n].at += clock_ms;
	} while (s[n++].a != END);
	script = at;
	if (!setjmp(over)) zyhome_main();
	left_open = opened;
	homed = access(home_flag, F_OK) == 0;
	selected = access(menu_flag, F_OK) == 0 && ctl_menu_read(ctl_dir(), w, sizeof w) && !strcmp(w, "select");
}
#define RUN(as, ...) run(as, (const step[]){ __VA_ARGS__, { 60000, END, 0 } })

int main(void)
{
	char dir[] = "/tmp/zyhome-grab.XXXXXX", p[160];

	if (!mkdtemp(dir)) return 1;
	setenv("ZYPEROS_CTL_DIR", dir, 1);
	snprintf(home_flag, sizeof home_flag, "%s/home", dir);
	snprintf(menu_flag, sizeof menu_flag, "%s/select", dir);
	if (!freopen("/dev/null", "w", stderr)) return 1;

	RUN("menu", { 0, DOWN, SELECT }, { 50, DOWN, START }, { 10500, UP, START }, { 10500, UP, SELECT });
	ck(selected && !homed, "START+SELECT held ten seconds makes SELECT held the MENU Button");
	RUN("menu", { 0, DOWN, SELECT }, { 50, DOWN, START }, { 9900, UP, START }, { 9900, UP, SELECT });
	ck(!selected, "held less, it does not");
	RUN("menu", { 0, DOWN, START }, { 1500, DOWN, MENU }, { 2700, UP, MENU }, { 2700, UP, START });
	ck(homed && !selected, "MENU+START held goes home");
	ck(left_open == 1, "and only the pad's own file stays open");

	/* Hold to Unlock over a port, the two held on past it, and portkeys
	 * holds the pad again */
	RUN("menu", { 0, DOWN, SELECT }, { 50, DOWN, START }, { 3500, GRAB, 0 }, { 5000, UP, START }, { 5000, UP, SELECT });
	ck(!selected, "START+SELECT let go of while another program holds the pad: the hold is over");
	RUN("menu", { 0, DOWN, SELECT }, { 50, DOWN, START }, { 3500, GRAB, 0 }, { 5000, UP, START }, { 5000, UP, SELECT },
	    { 9000, DOWN, START }, { 9000, DOWN, SELECT }, { 11000, UP, START }, { 11000, UP, SELECT });
	ck(!selected, "nor do two holds there make one");
	RUN("menu", { 0, DOWN, SELECT }, { 50, DOWN, START }, { 3500, GRAB, 0 }, { 5000, UP, START }, { 5000, UP, SELECT },
	    { 20000, LET_GO, 0 }, { 30000, DOWN, START }, { 30000, DOWN, SELECT }, { 40500, UP, START }, { 40500, UP, SELECT });
	ck(selected, "and the next hold zyhome sees is counted");
	RUN("menu", { 0, DOWN, SELECT }, { 50, DOWN, START }, { 3500, GRAB, 0 }, { 10500, UP, START }, { 10500, UP, SELECT });
	ck(selected, "held on through the grab, it is a whole hold");
	RUN("menu", { 0, DOWN, SELECT }, { 50, DOWN, START }, { 3500, GRAB, 0 }, { 10500, UP, START }, { 10500, UP, SELECT },
	    { 20000, LET_GO, 0 }, { 20000, FORGET, 0 }, { 30000, DOWN, START }, { 30050, DOWN, SELECT },
	    { 40500, UP, START }, { 40500, UP, SELECT });
	ck(selected, "and the hold after it is one of its own");
	RUN("menu", { 0, DOWN, EVC_BTN_SOUTH }, { 100, GRAB, 0 }, { 300, UP, EVC_BTN_SOUTH }, { 20000, LET_GO, 0 },
	    { 30000, DOWN, START }, { 30050, DOWN, SELECT }, { 40500, UP, START }, { 40500, UP, SELECT });
	ck(selected, "a button let go of while another program holds the pad is not with a later START+SELECT");
	RUN("menu", { 0, DOWN, SELECT }, { 50, DOWN, START }, { 100, DOWN, EVC_BTN_SOUTH }, { 200, UP, EVC_BTN_SOUTH },
	    { 10150, UP, START }, { 10150, UP, SELECT });
	ck(!selected, "another button with them starts the wait again");

	/* MENU let go of there, then START alone, long after */
	RUN("menu", { 0, DOWN, MENU }, { 100, GRAB, 0 }, { 300, UP, MENU }, { 20000, LET_GO, 0 },
	    { 30000, DOWN, START }, { 33000, UP, START });
	ck(!homed, "MENU let go of while another program holds the pad: START alone goes nowhere");
	RUN("menu", { 0, DOWN, MENU }, { 100, DOWN, START }, { 200, GRAB, 0 }, { 600, UP, START }, { 600, UP, MENU });
	ck(!homed, "MENU+START tapped as the pad is taken goes nowhere");
	RUN("select", { 0, DOWN, SELECT }, { 200, GRAB, 0 }, { 400, UP, SELECT }, { 20000, LET_GO, 0 },
	    { 30000, DOWN, START }, { 33000, UP, START });
	ck(!homed, "nor does SELECT, where it is the MENU Button");

	RUN("menu", { 0, DOWN, START }, { 30000, UP, START });
	ck(!looks, "no hold counted: the pad's state is not looked at");

	unlink(home_flag);
	unlink(menu_flag);
	snprintf(p, sizeof p, "%s/%s", dir, CTL_MENU_NAME);
	unlink(p);
	rmdir(dir);
	if (!fails) printf("zyhome: a hold ended while another program holds the pad is over\n");
	return fails != 0;
}
#else
#include <stdio.h>
int main(void) { printf("zyhome-grab: Linux only\n"); return 0; }
#endif
