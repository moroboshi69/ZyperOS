/* SPDX-License-Identifier: GPL-3.0-only */
/* See capture.h. */
#include "capture.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define PIECE   4096                  /* frames of sound at a time */
#define JOIN_MS 3000                  /* for a capture that is starting */
/* The sound kept here, frames, a power of two: 21 s at 48000, where the capture
 * keeps 1.4. A card can hold a write for seconds, and a picture that comes late
 * only stays longer, where sound that is not taken in time is gone. Its own
 * thread takes it. Memory that is never come to costs none. */
#define KEEP    (1u << 20)
#define TAKE_MS 100

struct capture {
	int         fd;
	const void *base;
	uint8_t    *px[2];                /* the last picture given, and room for the next */
	size_t      cap[2];
	int         last;
	uint64_t    have;
	int64_t     at;
	int16_t     pcm[2 * PIECE];
	pthread_mutex_t mu;               /* what is below: the thread's, and capture_sound's */
	pthread_cond_t  cv;
	pthread_t   th;
	bool        on, quit;
	int16_t    *kept;
	int64_t     end;                  /* it has all of it up to here */
	int16_t     in[2 * PIECE];
};

static int64_t now_ns(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000000000ll + t.tv_nsec;
}

static int join(const char *sock, int64_t until)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };

	if (strlen(sock) >= sizeof a.sun_path) return -1;
	snprintf(a.sun_path, sizeof a.sun_path, "%s", sock);
	do {
		const int fd = socket(AF_UNIX, CAP_SOCK_KIND, 0);

		if (fd < 0) return -1;
		if (connect(fd, (struct sockaddr *)&a, sizeof a) == 0) return fd;
		close(fd);
		nanosleep(&(struct timespec){ 0, 20000000 }, NULL);
	} while (now_ns() < until);
	return -1;
}

/* The welcome, and the memory that comes with it; -1 for neither */
static int welcomed(int fd)
{
	union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr h; } c;
	cap_welcome w;
	struct iovec v = { &w, sizeof w };
	struct msghdr m = { .msg_iov = &v, .msg_iovlen = 1, .msg_control = c.b, .msg_controllen = sizeof c.b };
	struct pollfd p = { fd, POLLIN, 0 };
	struct cmsghdr *h;
	int mem = -1;

	if (poll(&p, 1, JOIN_MS) != 1 || recvmsg(fd, &m, 0) != (ssize_t)sizeof w) return -1;
	h = CMSG_FIRSTHDR(&m);
	if (h && h->cmsg_level == SOL_SOCKET && h->cmsg_type == SCM_RIGHTS) memcpy(&mem, CMSG_DATA(h), sizeof mem);
	if (w.magic == CAP_MAGIC && w.version == CAP_VERSION && w.ok) return mem;
	if (mem >= 0) close(mem);
	return -1;
}

/* What the capture has more of now, into `kept`; `mu` is held */
static void take(capture *c)
{
	int64_t lost;
	uint32_t n;

	while ((n = cap_sound(c->base, &c->end, c->in, PIECE, &lost)) > 0 || lost) {
		const int64_t at = c->end - n;

		/* More than the capture keeps went by: silence, in its place */
		if (lost > KEEP) lost = KEEP;
		for (int64_t i = at - lost; i < at; i++) memset(c->kept + 2 * ((uint64_t)i % KEEP), 0, 4);
		for (uint32_t i = 0; i < n; i++) memcpy(c->kept + 2 * ((uint64_t)(at + i) % KEEP), c->in + 2 * i, 4);
	}
}

static void *taker(void *arg)
{
	capture *c = arg;

	pthread_mutex_lock(&c->mu);
	while (!c->quit) {
		struct timespec t;

		take(c);
		clock_gettime(CLOCK_REALTIME, &t);
		t.tv_nsec += TAKE_MS * 1000000l;
		if (t.tv_nsec >= 1000000000l) t.tv_nsec -= 1000000000l, t.tv_sec++;
		pthread_cond_timedwait(&c->cv, &c->mu, &t);
	}
	pthread_mutex_unlock(&c->mu);
	return NULL;
}

capture *capture_open(const char *sock, int fps, bool half, const char **err)
{
	const cap_hello hello = { CAP_MAGIC, CAP_VERSION, CAP_READER, (uint32_t)fps, half ? CAP_HALF : CAP_WHOLE, 0, "zyrec" };
	capture *c = calloc(1, sizeof *c);
	const int64_t until = now_ns() + JOIN_MS * 1000000ll;
	void *m = MAP_FAILED;
	int mem = -1;

	*err = "no memory";
	if (!c) return NULL;
	pthread_mutex_init(&c->mu, NULL);
	pthread_cond_init(&c->cv, NULL);
	*err = "the capture does not answer";
	/* One that was leaving took the call and gave no welcome: the next one is
	 * on its way (src/zycap/serve.c) */
	while ((c->fd = join(sock, until)) >= 0) {
		if (send(c->fd, &hello, sizeof hello, MSG_NOSIGNAL) == (ssize_t)sizeof hello && (mem = welcomed(c->fd)) >= 0) break;
		close(c->fd);
		c->fd = -1;
		if (now_ns() >= until) break;
		nanosleep(&(struct timespec){ 0, 20000000 }, NULL);
	}
	if (mem >= 0) {
		m = mmap(NULL, CAP_SIZE, PROT_READ, MAP_SHARED, mem, 0);
		close(mem);
	}
	if (m == MAP_FAILED) {
		capture_close(c);
		return NULL;
	}
	c->base = m;
	c->end = c->at = capture_now(c);
	*err = "no memory";
	if (!(c->kept = malloc(2 * KEEP * sizeof *c->kept)) || !(c->on = pthread_create(&c->th, NULL, taker, c) == 0)) {
		capture_close(c);
		return NULL;
	}
	fcntl(c->fd, F_SETFL, fcntl(c->fd, F_GETFL) | O_NONBLOCK);
	*err = NULL;
	return c;
}

void capture_close(capture *c)
{
	if (!c) return;
	if (c->on) {
		pthread_mutex_lock(&c->mu);
		c->quit = true;
		pthread_cond_signal(&c->cv);
		pthread_mutex_unlock(&c->mu);
		pthread_join(c->th, NULL);
	}
	free(c->kept);
	pthread_cond_destroy(&c->cv);
	pthread_mutex_destroy(&c->mu);
	if (c->base) munmap((void *)(uintptr_t)c->base, CAP_SIZE);
	if (c->fd >= 0) close(c->fd);
	free(c->px[0]);
	free(c->px[1]);
	free(c);
}

int capture_wait(capture *c, const struct pollfd *also, int also_n)
{
	struct pollfd p[1 + CAPTURE_FDS] = { { c->fd, POLLIN, 0 } };
	cap_note n;
	int what = 0;

	if (also_n > CAPTURE_FDS) also_n = CAPTURE_FDS;
	if (also_n) memcpy(p + 1, also, (size_t)also_n * sizeof *also);
	if (poll(p, (nfds_t)also_n + 1, 500) <= 0) return 0;
	for (int i = 1; i <= also_n; i++)
		if (p[i].revents) what |= CAPTURE_ALSO;
	while (p[0].revents) {
		const ssize_t k = recv(c->fd, &n, sizeof n, 0);

		if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
		if (k < 0 && errno == EINTR) continue;
		if (k != (ssize_t)sizeof n || (n.what & CAP_END)) return what | CAPTURE_OVER;
		if (n.what & CAP_NEW_FRAME) what |= CAPTURE_PICTURE;
		if (n.what & CAP_NEW_SOUND) what |= CAPTURE_SOUND;
	}
	return what;
}

const uint8_t *capture_picture(capture *c, cap_slot *is)
{
	const cap_head *h = c->base;
	const int i = !c->last;           /* one written over as it is read spoils no other */
	size_t n;

	/* The room for it first: cap_frame gives no picture that is larger */
	*is = h->slot[__atomic_load_n(&h->latest, __ATOMIC_ACQUIRE) % CAP_SLOTS];
	n = cap_bytes(is);
	if (n > c->cap[i]) {
		uint8_t *b = realloc(c->px[i], n);

		if (!b) return NULL;
		c->px[i] = b;
		c->cap[i] = n;
	}
	if (!c->cap[i] || !cap_frame(c->base, c->have, c->px[i], c->cap[i], is)) return NULL;
	c->have = is->frame;
	c->last = i;
	return c->px[i];
}

void capture_from(capture *c, int64_t at) { c->at = at; }

int capture_sound(capture *c, const int16_t **pcm, int64_t *at)
{
	int64_t n;

	pthread_mutex_lock(&c->mu);
	take(c);                          /* the thread's last look may be a while ago */
	if (c->end - c->at > KEEP) c->at = c->end - KEEP;
	n = c->end - c->at;
	n = n < 0 ? 0 : n > PIECE ? PIECE : n;
	for (int64_t i = 0; i < n; i++) memcpy(c->pcm + 2 * i, c->kept + 2 * ((uint64_t)(c->at + i) % KEEP), 4);
	pthread_mutex_unlock(&c->mu);
	c->at += n;
	*pcm = c->pcm;
	*at = c->at - n;
	return (int)n;
}

int64_t capture_now(const capture *c) { return cap_at(c->base, now_ns()); }

int capture_rate(const capture *c) { return (int)((const cap_head *)c->base)->rate; }

uint32_t capture_waited(const capture *c)
{
	return __atomic_load_n(&((const cap_head *)c->base)->waited, __ATOMIC_ACQUIRE);
}

void capture_want(capture *c, int fps, bool half)
{
	const cap_want w = { (uint32_t)fps, half ? CAP_HALF : CAP_WHOLE };

	(void)!send(c->fd, &w, sizeof w, 0);   /* one that went is heard of at the next wait */
}
