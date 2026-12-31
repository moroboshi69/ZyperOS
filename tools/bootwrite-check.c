/* The boot screen's words on a thread of their own (src/bootwrite.h): each case in a process of its own. A
 * "slow card" is a write that waits on a gate the test opens. */
#include "../src/bootwrite.h"
#include "../src/boottheme.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static char wrote[8][BOOTTHEME_MAX], files[8][BOOTTHEME_MAX];
static atomic_int n, at_work, both, gate_open;
static pthread_t ran_on;

static void write_it(const char *file, const char *line)
{
	if (atomic_fetch_add(&at_work, 1)) both = 1;
	ran_on = pthread_self();
	while (!gate_open) usleep(1000);
	snprintf(files[n], sizeof files[n], "%s", file);
	snprintf(wrote[n], sizeof wrote[n], "%s", line);
	n++;
	atomic_fetch_sub(&at_work, 1);
}

static void until_at_work(void) { while (!at_work) usleep(1000); }

/* A card that takes its time: the caller is not held, and the write is on another thread */
static int c_slow(void)
{
	bootwrite_put("f1", "one", write_it);
	until_at_work();
	if (bootwrite_done() || n) return 1;
	gate_open = 1;
	bootwrite_wait();
	if (n != 1 || strcmp(wrote[0], "one") || strcmp(files[0], "f1") || !bootwrite_done()) return 2;
	return pthread_equal(ran_on, pthread_self()) ? 3 : 0;
}

/* Words that come while a write goes on: the last of them alone, after it, and never two writes at once */
static int c_latest(void)
{
	bootwrite_put("f1", "one", write_it);
	until_at_work();
	bootwrite_put("f2", "two", write_it);
	bootwrite_put("f3", "three", write_it);
	bootwrite_put("f4", "four", write_it);
	if (n) return 1;
	gate_open = 1;
	bootwrite_wait();
	if (n != 2 || strcmp(wrote[0], "one") || strcmp(wrote[1], "four") || strcmp(files[1], "f4")) return 2;
	return both ? 3 : 0;
}

static void *open_later(void *arg)
{
	usleep(150000);
	gate_open = 1;
	return arg;
}

/* The launcher's end: it comes back only with the last words written, and at once with none */
static int c_end(void)
{
	pthread_t t;

	if (!bootwrite_done()) return 1;
	bootwrite_wait();
	bootwrite_put("f1", "one", write_it);
	until_at_work();
	bootwrite_put("f2", "two", write_it);
	pthread_create(&t, NULL, open_later, NULL);
	bootwrite_wait();
	if (n != 2 || strcmp(wrote[1], "two")) return 2;
	pthread_join(t, NULL);
	return 0;
}

/* Again and again, as a player steps the brightness: the last words are always the last written */
static int c_many(void)
{
	char line[32];

	gate_open = 1;
	for (int i = 0; i < 2000; i++) {
		n = 0;
		snprintf(line, sizeof line, "%d", i);
		bootwrite_put(line, "before", write_it);
		if (i % 3) usleep(i % 50);
		bootwrite_put(line, line, write_it);
		bootwrite_wait();
		if (n < 1 || n > 2 || strcmp(wrote[n - 1], line)) return 1;
	}
	return both ? 2 : 0;
}

static char card[8][8], order[32];   /* what the card has of each kind, and the kinds as they were written */
static atomic_int same;

/* As the launcher's small files: written only when the card has something else, which is looked up at the write */
static void small(int kind, const void *data)
{
	if (atomic_fetch_add(&at_work, 1)) both = 1;
	ran_on = pthread_self();
	while (!gate_open) usleep(1000);
	if (!strcmp(card[kind], data)) same++;
	else {
		snprintf(card[kind], sizeof card[kind], "%s", (const char *)data);
		snprintf(order + strlen(order), sizeof order - strlen(order), "%d%s ", kind, card[kind]);
	}
	atomic_fetch_sub(&at_work, 1);
}

static void light(const void *data, size_t len) { (void)len; small(BOOTWRITE_LIGHT, data); }
static void colors(const void *data, size_t len) { (void)len; small(BOOTWRITE_COLORS, data); }

/* The light's file and the colors' record beside the words: no caller is held, each kind keeps its latest, and one
 * at a time */
static int c_kinds(void)
{
	bootwrite_begin();
	bootwrite_keep(BOOTWRITE_LIGHT, "a", 2, light);
	until_at_work();
	bootwrite_put("f1", "one", write_it);
	bootwrite_keep(BOOTWRITE_COLORS, "x", 2, colors);
	bootwrite_keep(BOOTWRITE_LIGHT, "b", 2, light);
	bootwrite_keep(BOOTWRITE_COLORS, "y", 2, colors);
	bootwrite_keep(BOOTWRITE_LIGHT, "c", 2, light);
	if (order[0] || n || bootwrite_done()) return 1;
	gate_open = 1;
	bootwrite_wait();
	if (strcmp(order, "0a 0c 2y ") || n != 1 || strcmp(wrote[0], "one") || both) return 2;
	return pthread_equal(ran_on, pthread_self()) ? 3 : 0;
}

/* A step up and back down while the step up is being written: the card ends with the light it is back at */
static int c_back(void)
{
	strcpy(card[BOOTWRITE_LIGHT], "5");
	bootwrite_begin();
	bootwrite_keep(BOOTWRITE_LIGHT, "6", 2, light);
	until_at_work();
	bootwrite_keep(BOOTWRITE_LIGHT, "5", 2, light);
	gate_open = 1;
	bootwrite_wait();
	return strcmp(card[BOOTWRITE_LIGHT], "5") || strcmp(order, "06 05 ") ? 1 : 0;
}

/* A process that ends without the wait: written before the call is back */
static int c_here(void)
{
	gate_open = 1;
	bootwrite_keep(BOOTWRITE_COLORS, "x", 2, colors);
	return strcmp(order, "2x ") || !pthread_equal(ran_on, pthread_self()) || !bootwrite_done() ? 1 : 0;
}

static void *steps(void *arg)
{
	char v[8];

	for (int i = 0; i < 2000; i++) {
		snprintf(v, sizeof v, "%d", i);
		bootwrite_keep(BOOTWRITE_COLORS, v, sizeof v, colors);
		if (i % 7 == 0) usleep(20);
	}
	return arg;
}

/* The start's settings thread and the launcher's hand over at once: the last of each is there */
static int c_two(void)
{
	pthread_t t;
	char v[8];

	gate_open = 1;
	order[sizeof order - 1] = 0;
	bootwrite_begin();
	pthread_create(&t, NULL, steps, NULL);
	for (int i = 0; i < 2000; i++) {
		snprintf(v, sizeof v, "%d", i);
		bootwrite_keep(BOOTWRITE_LIGHT, v, sizeof v, light);
		if (i % 5 == 0) usleep(20);
	}
	pthread_join(t, NULL);
	bootwrite_wait();
	return strcmp(card[BOOTWRITE_LIGHT], "1999") || strcmp(card[BOOTWRITE_COLORS], "1999") || both || !bootwrite_done();
}

int main(void)
{
	static const struct { const char *say; int (*f)(void); } C[] = {
		{ "a slow card does not hold the launcher's thread", c_slow },
		{ "the latest words win, one write at a time", c_latest },
		{ "the launcher's end waits for the last words", c_end },
		{ "two thousand steps, the last words last each time", c_many },
		{ "the light and the colors beside the words: nobody is held, the latest of each", c_kinds },
		{ "a step up and back while the first is written: the card has the last", c_back },
		{ "a process that does not wait at its end writes at once", c_here },
		{ "two threads hand over at once, the last of each is there", c_two },
	};
	int bad = 0;

	for (unsigned i = 0; i < sizeof C / sizeof *C; i++) {
		pid_t p = fork();
		int st = -1;

		if (!p) {
			alarm(60);
			_exit(C[i].f());
		}
		if (p < 0 || waitpid(p, &st, 0) != p || !WIFEXITED(st) || WEXITSTATUS(st)) {
			printf("  FAIL %s (%d)\n", C[i].say, st >= 0 && WIFEXITED(st) ? WEXITSTATUS(st) : -1);
			bad = 1;
		} else printf("  ok   %s\n", C[i].say);
	}
	return bad;
}
