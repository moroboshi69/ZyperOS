/* SPDX-License-Identifier: MIT */
/* Limit Test: does this handheld hold an app to its 512 processes and
 * threads, and does it go on as before once such an app is gone?
 *
 * For the first start of apps on a handheld, on a test card and never in the
 * catalog. The build knows that a kernel has the options for the limit
 * (plastron's board/zyperos/apps-level.needs); that it holds is seen here. It
 * asks for nothing: no network, no card, and one small file in its own
 * folder, the result.
 *
 *   1. Threads, one after the other, until the kernel refuses one.
 *   2. A program that starts copies of itself, each of which does the same.
 *      At the limit it is watched for 3 seconds.
 *   3. All of them ended, one new program: it must start.
 *   4. The same copies again, and the app leaves with them running. ZyperOS
 *      ends what an app leaves behind. The next start of the app looks for
 *      them, among the processes of its own kind that it can see. A restart
 *      of the handheld ends them too, so it is no pass: the test runs again.
 *
 * The number is what the app counts in /proc at the refusal, itself with it:
 * 512 and nothing else passes. With no limit it stops by itself at 1024.
 *
 * The copies are made by a helper, started before the screen is opened: a
 * copy of a program with a screen and its libraries' threads is a large one,
 * and 500 of the helper's are small. */
#include <SDL.h>
#include <zyper/zyper.h>
#include <zyper/tokens.h>

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIMIT    512      /* what an app has (docs/apps.md, "How many processes") */
#define MOST     1024     /* where this stops by itself */
#define HOLD_MS  3000     /* how long the copies are watched at the limit */
#define LEFT_S   600      /* how long copies left behind live, if nobody ends them */
#define SAVE     "result"

/* What the test found. 0 in the first two is "not stopped". */
struct found {
	int threads, programs;  /* processes and threads there were at the refusal */
	int after;              /* a new program started once they were gone */
	int left;               /* copies found at the next start, -1 not looked yet */
	/* When the copies were left, and in which run of the handheld: */
	long left_at;           /* seconds since its start; 0 none were left */
	long start;             /* that start, by the clock */
	long process;           /* the number of the first copy: a later process has a higher one */
};

enum { ASK_NOTHING, ASK_TEST, ASK_LEAVE };

#ifdef __linux__
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define NAME "limit-test"

/* Between the app, its helper and every copy: one page they all have */
static struct shared {
	atomic_int ask, done, stop, copies, refused, over;
	atomic_int threads, programs, after;
	atomic_long until, first;
} *all;

static long now_s(void)
{
	struct timespec t;

	clock_gettime(CLOCK_BOOTTIME, &t);
	return t.tv_sec;
}

static long start_s(void) { return (long)time(NULL) - now_s(); }
static long process(void) { return getpid(); }

/* The processes it can see in /proc: those in `group`, their threads counted,
 * or with group 0 the ones named as this program in any group but its own
 * that still run: one that was ended stays in /proc until the system has
 * cleared it away. In *named, how many of either have this program's name. */
static int seen(pid_t group, int *named)
{
	const pid_t own = getpgrp();
	DIR *d = opendir("/proc");
	struct dirent *e;
	int n = 0;

	*named = 0;
	if (!d) return -1;
	while ((e = readdir(d))) {
		char path[64], line[512], name[32], state;
		int pgrp, threads;
		FILE *f;

		if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
		snprintf(path, sizeof path, "/proc/%.20s/stat", e->d_name);
		if (!(f = fopen(path, "r"))) continue;
		/* pid (name) state ppid pgrp session tty tpgid flags minflt
		 * cminflt majflt cmajflt utime stime cutime cstime priority nice
		 * num_threads */
		if (fgets(line, sizeof line, f) &&
		    sscanf(line, "%*d (%31[^)]) %c %*d %d %*d %*d %*d %*u %*u %*u %*u %*u %*u %*u %*d %*d %*d %*d %d", name, &state, &pgrp, &threads) == 4) {
			const bool ours = strcmp(name, NAME) == 0;

			if (group ? pgrp == group : pgrp != own && ours && state != 'Z') {
				n += group ? threads : 1;
				*named += ours;
			}
		}
		fclose(f);
	}
	closedir(d);
	return n;
}

static void *waits(void *arg)
{
	(void)arg;
	while (!all->stop) usleep(20000);
	return NULL;
}

/* 1: threads until one is refused. The number of tasks there were. */
static int fill_threads(void)
{
	static pthread_t thread[MOST];
	pthread_attr_t small;
	int n = 0, why = 0, tasks = 0, named;

	pthread_attr_init(&small);
	pthread_attr_setstacksize(&small, 256 * 1024);
	while (n < MOST && (why = pthread_create(&thread[n], &small, waits, NULL)) == 0) n++;
	pthread_attr_destroy(&small);
	if (why) tasks = seen(getpgrp(), &named);
	all->stop = 1;
	while (n) pthread_join(thread[--n], NULL);
	all->stop = 0;
	return tasks;
}

/* 2: a program that starts copies of itself without end. Every copy runs
 * this loop too. A refusal is tried again, twice a second: the whole of a
 * copy is made before the kernel looks at the limit, and 500 programs that
 * try without a pause would test the processor and not the limit. */
static void copies(void)
{
	while (!all->stop && now_s() < all->until) {
		pid_t child;

		if (atomic_fetch_add(&all->copies, 1) >= MOST) {
			atomic_fetch_sub(&all->copies, 1);
			all->over = 1;
			usleep(100000);
			continue;
		}
		if ((child = fork()) < 0) {
			atomic_fetch_sub(&all->copies, 1);
			atomic_fetch_add(&all->refused, 1);
			/* Short sleeps, so that a stop is seen at once */
			for (int i = 0; i < 25 && !all->stop; i++) usleep(20000);
		} else if (child > 0) {
			usleep(20000);
		}
	}
	while (wait(NULL) > 0 || errno == EINTR) { }
	_exit(0);
}

static pid_t let_loose(long seconds)
{
	pid_t first;

	all->stop = all->copies = all->refused = all->over = 0;
	all->until = now_s() + seconds;
	if ((first = fork()) == 0) copies();
	all->first = first;
	/* At the limit: every one of the group has been refused, or nearly */
	for (int i = 0; i < 1000 && first > 0 && !all->over && all->refused < LIMIT / 2; i++) usleep(10000);
	return first;
}

static void test(void)
{
	pid_t child;
	int status = 0, most = 0, tasks, named;

	all->threads = fill_threads();
	child = let_loose(60);
	for (int ms = 0; ms < HOLD_MS; ms += 100) {
		if ((tasks = seen(getpgrp(), &named)) > most) most = tasks;
		usleep(100000);
	}
	/* More than the limit is said as the number it is; none refused, as none */
	all->programs = all->refused && !all->over ? most : 0;
	all->stop = 1;
	while (child > 0 && waitpid(child, NULL, 0) < 0 && errno == EINTR) { }
	all->stop = 0;
	/* 3 */
	if ((child = fork()) == 0) _exit(7);
	while (child > 0 && waitpid(child, &status, 0) < 0 && errno == EINTR) { }
	all->after = child > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 7;
}

static void helper(pid_t app)
{
	/* The word before a pause is the app's to hear */
	signal(SIGUSR1, SIG_IGN);
	while (getppid() == app) {
		const int ask = all->ask;

		if (ask == ASK_TEST) test();
		if (ask == ASK_LEAVE) let_loose(LEFT_S);
		if (ask != ASK_NOTHING) {
			all->ask = ASK_NOTHING;
			all->done = 1;
		}
		usleep(20000);
	}
	_exit(0);
}

/* The copies of the last run that are there still, and the helper started.
 * False where there is none, or where it cannot be seen by its name: then
 * neither could a copy, and none found would say nothing. */
static bool begin(int *left)
{
	const pid_t app = getpid();
	pid_t child;
	int named;

	*left = seen(0, &named);
	all = mmap(NULL, sizeof *all, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (all == MAP_FAILED || *left < 0) return false;
	if ((child = fork()) == 0) helper(app);
	return child > 0 && seen(getpgrp(), &named) >= 2 && named >= 2;
}

static void ask(int what)
{
	all->done = 0;
	all->ask = what;
}

static bool answered(struct found *f)
{
	if (!all->done) return false;
	f->threads = all->threads;
	f->programs = all->programs;
	f->after = all->after;
	f->process = all->first;
	return true;
}
#else
/* On a computer that is no Linux there is no such limit, and nothing is
 * filled: the screens alone, with what LIMIT_TEST_SAYS has ("512 512 1 0":
 * threads, programs, after, left), for the check and for whoever changes a
 * screen */
static struct found stand_in;

static long now_s(void) { return 1000; }
static long start_s(void) { return 5000; }
static long process(void) { return 300; }

static bool begin(int *left)
{
	const char *said = getenv("LIMIT_TEST_SAYS");

	if (!said || sscanf(said, "%d %d %d %d", &stand_in.threads, &stand_in.programs, &stand_in.after, left) != 4) return false;
	return true;
}

static void ask(int what) { (void)what; }

static bool answered(struct found *f)
{
	f->threads = stand_in.threads;
	f->programs = stand_in.programs;
	f->after = stand_in.after;
	f->process = 200;
	return true;
}
#endif

/* Could the copies of `f` be there still? Not where the first one was never
 * started (its number is then below 0), not past the time they live by
 * themselves, and not after a restart of the handheld. One is seen by its
 * start, which has moved, and where the clock begins at a fixed date, so that
 * it has not, by the numbers of the processes, which begin low again. A clock
 * that was set, or numbers that went round, look like a restart too: that
 * costs one more run of the test. */
static bool could_be_there(const struct found *f)
{
	const long since = now_s() - f->left_at;

	return since >= 0 && since < LEFT_S && labs(start_s() - f->start) <= 5 && f->process > 0 && process() > f->process;
}

static bool held(const struct found *f)
{
	return f->threads == LIMIT && f->programs == LIMIT && f->after;
}

static void keep(zy_app *app, const struct found *f)
{
	char text[128];
	const int n = snprintf(text, sizeof text, "limit-test 1 %d %d %d %d %ld %ld %ld\n", f->threads, f->programs, f->after, f->left, f->left_at,
	                       f->left_at ? f->start : 0, f->left_at ? f->process : 0);

	zy_save(app, SAVE, text, (size_t)n);
	/* For the log, which a report brings along */
	fprintf(stderr, "limit-test: threads %d, programs %d, a new program after them %s, left behind %d\n", f->threads, f->programs,
	        f->after ? "started" : "did not start", f->left);
}

static bool kept(zy_app *app, struct found *f)
{
	char text[128];
	size_t n;

	if (!zy_load(app, SAVE, text, sizeof text - 1, &n)) return false;
	text[n] = '\0';
	return sscanf(text, "limit-test 1 %d %d %d %d %ld %ld %ld", &f->threads, &f->programs, &f->after, &f->left, &f->left_at, &f->start,
	              &f->process) == 7;
}

enum screen { READY, NOT_HERE, TESTING, HELD, LEAVING, LATE, DONE };

/* A row: what was tried, and what came of it at the row's end */
static void row(zy_app *app, int i, const char *name, const char *value, int good)
{
	const zy_theme *t = zy_theme_of(app);
	const int w = zy_screen_of(app)->units_w, y = ZY_SPACE_5 + ZY_LINE_TITLE + ZY_SECTION + i * ZY_LINE_LABEL;
	int vw;

	zy_text(app, ZY_TEXT_META, ZY_MARGIN, y, t->text_soft, name);
	zy_text_size(app, ZY_TEXT_META, value, &vw, NULL);
	zy_text(app, ZY_TEXT_META, w - ZY_MARGIN - vw, y, good < 0 ? t->text_dim : good ? t->text : t->warning, value);
}

static void draw(zy_app *app, enum screen at, const struct found *f)
{
	static const char *const title[] = {
		[READY] = "Limit Test", [NOT_HERE] = "Limit Test", [TESTING] = "Testing", [HELD] = "First Part Passed",
		[LEAVING] = "Closing", [LATE] = "Limit Test", [DONE] = "",
	};
	static const char *const words[] = {
		[READY] = "This app tries to fill the handheld with programs. ZyperOS must stop it at 512. It takes about ten seconds.",
		[NOT_HERE] = "This test does not run here. It needs a handheld with ZyperOS.",
		[TESTING] = "Do not press anything.",
		[HELD] = "Now press A. The app closes and leaves its programs running. ZyperOS must end them. Then open Limit Test again. Do not restart the handheld.",
		[LEAVING] = "Open Limit Test again after this.",
		[LATE] = "The handheld was restarted, or this was opened too late. If the handheld had stopped working, tell us. If not, press A to run the test again.",
	};
	const zy_theme *t = zy_theme_of(app);
	const int w = zy_screen_of(app)->units_w;
	const bool passed = held(f) && f->left == 0;
	const char *heading = at == DONE ? passed ? "Passed" : "Not Passed" : title[at];
	const zy_hint hint[] = { { ZY_A, at == HELD ? "Close and Leave Them" : at == DONE ? "Test Again" : "Start" } };
	char number[3][48];
	int tw, y = ZY_SPACE_5 + ZY_LINE_TITLE + ZY_SECTION;

	SDL_SetRenderDrawColor(zy_renderer(app), t->ground.r, t->ground.g, t->ground.b, 255);
	SDL_RenderClear(zy_renderer(app));
	zy_statusbar(app);
	zy_text_size(app, ZY_TEXT_TITLE, heading, &tw, NULL);
	zy_text(app, ZY_TEXT_TITLE, (w - tw) / 2, ZY_SPACE_5, at == DONE && !passed ? t->warning : t->text, heading);
	if (at == HELD || at == LEAVING || at == DONE) {
		if (f->threads) snprintf(number[0], sizeof number[0], "Stopped at %d", f->threads);
		else snprintf(number[0], sizeof number[0], "Not stopped");
		if (f->programs) snprintf(number[1], sizeof number[1], "Stopped at %d", f->programs);
		else snprintf(number[1], sizeof number[1], "Not stopped");
		if (f->left < 0) snprintf(number[2], sizeof number[2], "Not tried yet");
		else if (f->left == 0) snprintf(number[2], sizeof number[2], "Nothing");
		else snprintf(number[2], sizeof number[2], f->left == 1 ? "%d program" : "%d programs", f->left);
		row(app, 0, "1. Threads", number[0], f->threads == LIMIT);
		row(app, 1, "2. Programs", number[1], f->programs == LIMIT);
		row(app, 2, "3. A new program after them", f->after ? "Starts" : "Does not start", f->after);
		row(app, 3, "4. Left behind", number[2], f->left < 0 ? -1 : f->left == 0);
		y += 4 * ZY_LINE_LABEL + ZY_SECTION;
	}
	zy_text_box(app, ZY_TEXT_META, ZY_MARGIN, y, w - 2 * ZY_MARGIN, ZY_TEXT_LEFT, t->text,
	            at != DONE ? words[at]
	            : passed   ? "Last, play a game for a minute. If it plays as always, this handheld passed. Tell us the four lines above."
	                       : "Tell us the four lines above. Then quit, and send a report: MENU, Help, Report a Bug.");
	if (at != NOT_HERE && at != TESTING && at != LEAVING) zy_legend(app, hint, 1);
}

int main(int argc, char **argv)
{
	const zy_config config = { .api = 1, .title = "Limit Test" };
	struct found f = { .left = -1 };
	enum screen at = READY;
	bool running = true;
	zy_event ev;
	int left = 0;
	/* Before the screen: the helper is a copy of this program as it is now */
	const bool here = begin(&left);
	zy_app *app = zy_open(&config);

	(void)argc;
	(void)argv;
	if (!app) return 1;
	if (!here) at = NOT_HERE;
	else if (!kept(app, &f)) f = (struct found){ .left = -1 };
	else if (f.left_at) {
		/* Copies were left by the last run: are they there? Where they could
		 * not be, their absence says nothing. */
		f.left = left;
		at = left == 0 && !could_be_there(&f) ? LATE : DONE;
		f.left_at = 0;
		if (at == LATE) f.left = -1;
		keep(app, &f);
	} else {
		/* A result with no copies left: the test starts from its top */
		f = (struct found){ .left = -1 };
	}

	while (running) {
		while (zy_poll(app, &ev)) {
			if (ev.type == ZY_EV_QUIT) running = false;
			if (ev.type != ZY_EV_DOWN || ev.button != ZY_A) continue;
			if (at == READY || at == LATE || at == DONE) {
				f = (struct found){ .left = -1 };
				at = TESTING;
				zy_keep_awake(app, true);
				ask(ASK_TEST);
			} else if (at == HELD) {
				at = LEAVING;
				ask(ASK_LEAVE);
			}
		}
		draw(app, at, &f);
		zy_present(app);
		/* After the picture, so that what is said while it works is shown */
		if (at == TESTING && answered(&f)) {
			at = held(&f) ? HELD : DONE;
			keep(app, &f);
			zy_keep_awake(app, false);
			zy_mark(app, "tested");
		} else if (at == LEAVING && answered(&f)) {
			f.left_at = now_s();
			f.start = start_s();
			keep(app, &f);
			zy_mark(app, "left");
			running = false;
		}
	}
	zy_close(app);
	return 0;
}
