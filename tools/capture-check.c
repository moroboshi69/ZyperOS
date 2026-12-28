/* SPDX-License-Identifier: GPL-3.0-only */
/* The recorder's side of the capture (src/zyrec/capture.h) against one made
 * here, whose sound is a count: none of it is lost while the recorder waits for
 * the card, or for a picture, longer than the capture itself keeps it. */
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "../src/capshare.h"
#include "../src/zyrec/capture.h"

#define RATE 48000

static char g_sock[200];
static uint8_t *g_mem;
static int g_door, g_ro;
static atomic_bool g_end;
static int checks, failures;

static void ck(bool ok, const char *what, const char *fmt, long n)
{
	checks++;
	if (ok) return;
	failures++;
	printf("  FAIL %s (", what);
	printf(fmt, n);
	printf(")\n");
}

static int64_t now_ns(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000000000ll + t.tv_nsec;
}

static void nap(int ms) { nanosleep(&(struct timespec){ ms / 1000, ms % 1000 * 1000000L }, NULL); }

/* Never 0, which is what a hole is */
static int16_t sound_at(int64_t at) { return (int16_t)(at % 30000 + 1); }

static bool share_make(void)
{
	char name[64];
	int fd;

	snprintf(name, sizeof name, "/zycapt.%d", (int)getpid());
	if ((fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600)) < 0) return false;
	g_ro = shm_open(name, O_RDONLY, 0);
	shm_unlink(name);
	if (g_ro < 0 || ftruncate(fd, (off_t)CAP_SIZE) != 0) return false;
	g_mem = mmap(NULL, CAP_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	close(fd);
	return g_mem != MAP_FAILED;
}

/* The capture: its welcome, then sound as it is heard */
static void *serve(void *arg)
{
	cap_head *h = (cap_head *)g_mem;
	int16_t *ring = (int16_t *)(g_mem + CAP_SOUND_AT);
	const int64_t t0 = now_ns();
	const cap_welcome w = { CAP_MAGIC, CAP_VERSION, 1, 30, CAP_WHOLE };
	union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr h; } c = { .b = { 0 } };
	struct iovec v = { (void *)(uintptr_t)&w, sizeof w };
	struct msghdr m = { .msg_iov = &v, .msg_iovlen = 1, .msg_control = c.b, .msg_controllen = sizeof c.b };
	cap_hello hello;
	int64_t end = 0;
	int fd;

	(void)arg;
	h->magic = CAP_MAGIC;
	h->version = CAP_VERSION;
	h->rate = RATE;
	h->tick_ns = t0;
	if ((fd = accept(g_door, NULL, NULL)) < 0 || recv(fd, &hello, sizeof hello, MSG_WAITALL) != (ssize_t)sizeof hello) return NULL;
	c.h.cmsg_level = SOL_SOCKET;
	c.h.cmsg_type = SCM_RIGHTS;
	c.h.cmsg_len = CMSG_LEN(sizeof(int));
	memcpy(CMSG_DATA(&c.h), &g_ro, sizeof g_ro);
	sendmsg(fd, &m, 0);
	while (!atomic_load(&g_end)) {
		const int64_t to = (now_ns() - t0) * RATE / 1000000000ll;

		for (; end < to; end++) ring[2 * ((uint64_t)end % CAP_RING)] = ring[2 * ((uint64_t)end % CAP_RING) + 1] = sound_at(end);
		__atomic_store_n(&h->sound_end, end, __ATOMIC_RELEASE);
		nap(10);
	}
	close(fd);
	return NULL;
}

/* All there is now: how many frames, those that are silence, and those that are
 * another place's */
static long take(capture *c, int64_t *next, long *hole, long *wrong)
{
	const int16_t *pcm;
	int64_t at;
	long all = 0;
	int n;

	while ((n = capture_sound(c, &pcm, &at)) > 0) {
		if (*next >= 0 && at != *next) *hole += at - *next;
		for (int i = 0; i < n; i++) {
			if (!pcm[2 * i]) (*hole)++;
			else if (pcm[2 * i] != sound_at(at + i) || pcm[2 * i + 1] != pcm[2 * i]) (*wrong)++;
		}
		*next = at + n;
		all += n;
	}
	return all;
}

int main(void)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	const char *err;
	pthread_t th;
	capture *c;
	int64_t from, next = -1;
	long all, hole = 0, wrong = 0, late;

	snprintf(g_sock, sizeof g_sock, "/tmp/zycapt-%d.sock", (int)getpid());
	unlink(g_sock);
	snprintf(a.sun_path, sizeof a.sun_path, "%.90s", g_sock);
	if (!share_make() || (g_door = socket(AF_UNIX, CAP_SOCK_KIND, 0)) < 0 || bind(g_door, (struct sockaddr *)&a, sizeof a) != 0 ||
	    listen(g_door, 1) != 0 || pthread_create(&th, NULL, serve, NULL) != 0) {
		perror("capture-check");
		return 2;
	}
	c = capture_open(g_sock, 30, false, &err);
	unlink(g_sock);
	if (!c) {
		printf("  FAIL capture_open: %s\n", err);
		return 1;
	}
	from = capture_now(c);
	/* The time the picture's size may take to be known: nothing is asked for */
	nap(900);
	capture_from(c, from);
	next = from;
	all = take(c, &next, &hole, &wrong);
	ck(!hole && !wrong && all > RATE / 2, "the first 0.9 s, before the size is known, are all there", "%ld lost", hole);
	/* As a recorder that sits in a write to a card that does not take it */
	nap(4000);
	all = take(c, &next, &hole, &wrong);
	ck(!hole, "four seconds of waiting for the card lose none of the sound", "%ld frames of silence", hole);
	ck(!wrong && all > 3 * RATE, "and it is the sound of its place", "%ld wrong", wrong);
	/* At its end it is as near as the capture's own */
	late = (long)(capture_now(c) - next);
	ck(late < RATE / 10, "the last of it is there at the end too", "%ld frames short", late);
	for (int i = 0; i < 20; i++) {
		nap(20);
		take(c, &next, &hole, &wrong);
	}
	ck(!hole && !wrong, "and on, piece by piece", "%ld lost", hole);
	capture_close(c);
	atomic_store(&g_end, true);
	pthread_join(th, NULL);
	printf("capture: %d checks, %d failed\n", checks, failures);
	return failures ? 1 : 0;
}
