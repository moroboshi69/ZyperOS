/* SPDX-License-Identifier: GPL-3.0-only */
/* zycap over the source made here (tools/zycap-fake.c), started and spoken to:
 * readers and screens at its door, and what a reader sees and hears. For
 * tools/zycap-check.c and tools/zycap-sign-check.c, which each say the program
 * (g_zycap) and where its door is (g_sock). */
#ifndef ZYCAP_DOOR_H
#define ZYCAP_DOOR_H

#include "../src/capshare.h"
#include "zycap-fake.h"

#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define MS 1000000ll

extern char **environ;

static int fails;

static inline void ck(bool ok, const char *name, const char *fmt, ...)
{
	va_list ap;

	printf("  %s %s", ok ? "ok  " : "FAIL", name);
	if (!ok) {
		printf(": ");
		va_start(ap, fmt);
		vprintf(fmt, ap);
		va_end(ap);
		fails++;
	}
	printf("\n");
}

static inline int64_t now_ns(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000000000ll + t.tv_nsec;
}

static inline void nap(int ms) { nanosleep(&(struct timespec){ ms / 1000, ms % 1000 * MS }, NULL); }

/* ---- the program ----------------------------------------------------------- */

static const char *g_zycap;
static char g_sock[100];

static inline pid_t start(const char *fmt, const char *busy, bool mute)
{
	char *argv[] = { (char *)(uintptr_t)g_zycap, "--sock", g_sock, NULL };
	pid_t pid = -1;

	setenv("ZYCAP_FAKE_FMT", fmt, 1);
	setenv("ZYCAP_FAKE_BUSY", busy, 1);
	if (mute) setenv("ZYCAP_FAKE_MUTE", "1", 1);
	else unsetenv("ZYCAP_FAKE_MUTE");
	posix_spawn(&pid, g_zycap, NULL, NULL, argv, environ);
	return pid;
}

static inline int knock(void)
{
	struct sockaddr_un a = { .sun_family = AF_UNIX };

	snprintf(a.sun_path, sizeof a.sun_path, "%s", g_sock);
	for (int i = 0; i < 150; i++) {
		const int fd = socket(AF_UNIX, CAP_SOCK_KIND, 0);

		if (connect(fd, (struct sockaddr *)&a, sizeof a) == 0) return fd;
		close(fd);
		nap(20);
	}
	return -1;
}

/* A reader's welcome is welcomed()'s to take, a screen's is taken here */
static inline int come_as(uint32_t role, uint32_t fps, uint32_t size, uint32_t share)
{
	const cap_hello h = { CAP_MAGIC, CAP_VERSION, role, fps, size, share, "the check" };
	const int fd = knock();
	struct pollfd p = { fd, POLLIN, 0 };
	cap_welcome w;

	if (fd < 0 || send(fd, &h, sizeof h, 0) != (ssize_t)sizeof h) return -1;
	if (role == CAP_SCREEN && (poll(&p, 1, 1000) != 1 || recv(fd, &w, sizeof w, 0) != (ssize_t)sizeof w || !w.ok)) return -1;
	return fd;
}

static inline int come(uint32_t role, uint32_t fps, uint32_t size) { return come_as(role, fps, size, 0); }

static inline const void *welcomed(int fd, cap_welcome *w)
{
	union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr h; } c;
	struct iovec v = { w, sizeof *w };
	struct msghdr m = { .msg_iov = &v, .msg_iovlen = 1, .msg_control = c.b, .msg_controllen = sizeof c.b };
	struct pollfd p = { fd, POLLIN, 0 };
	void *map;
	int mem;

	memset(w, 0, sizeof *w);
	if (poll(&p, 1, 2000) != 1 || recvmsg(fd, &m, 0) != (ssize_t)sizeof *w || !CMSG_FIRSTHDR(&m)) return NULL;
	memcpy(&mem, CMSG_DATA(CMSG_FIRSTHDR(&m)), sizeof mem);
	map = mmap(NULL, CAP_SIZE, PROT_READ, MAP_SHARED, mem, 0);
	close(mem);
	return map == MAP_FAILED ? NULL : map;
}

/* What a screen says, and its answer */
static inline bool says(int fd, uint32_t what)
{
	cap_say s = { what };
	struct pollfd p = { fd, POLLIN, 0 };

	return send(fd, &s, sizeof s, 0) == (ssize_t)sizeof s && poll(&p, 1, 1000) == 1 &&
	       recv(fd, &s, sizeof s, 0) == (ssize_t)sizeof s && s.say == what;
}

/* `other`: pictures with a pixel under the mark that the source did not make, of its xrgb ones */
typedef struct { int pictures, hidden, marked, loud, sign, other; uint32_t w, flags; int64_t first, last; } seen;

/* What comes in `ms`, from now on */
static inline seen look(const void *b, int ms)
{
	static uint8_t px[CAP_SLOT_BYTES];
	static int16_t pcm[2 * 4096];
	const cap_head *h = b;
	const int64_t until = now_ns() + ms * MS;
	uint64_t have = h->frames;
	int64_t at = h->sound_end + 256, lost;
	seen s = { .first = -1 };
	cap_slot is;

	while (now_ns() < until) {
		uint32_t n;

		if (cap_frame(b, have, px, sizeof px, &is)) {
			bool mark = true;

			have = is.frame;
			for (int i = 0; i < 64; i++) mark &= px[i] == FAKE_MARK(i);
			s.pictures++;
			s.hidden += (is.flags & CAP_HIDDEN) != 0;
			s.marked += mark;
			s.sign += (is.flags & CAP_SIGNED) != 0;
			s.flags |= is.flags;
			if (is.fmt == CAP_XRGB8888) {
				bool as_made = true;

				for (size_t i = 16; i < (size_t)is.w * is.h; i++) {
					uint32_t v;

					memcpy(&v, px + 4 * i, 4);
					as_made &= v == 0x204060 || v == 0xffffff;
				}
				s.other += !as_made;
			}
			s.w = is.w;
			if (s.first < 0) s.first = is.at;
			s.last = is.at;
		}
		if ((n = cap_sound(b, &at, pcm, 4096, &lost)))
			for (uint32_t i = 0; i < n; i++) s.loud += pcm[2 * i] != 0;
		nap(2);
	}
	return s;
}

#endif
