/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_APPSOUND_H
#define ZYPEROS_APPSOUND_H

/* An app's sound, beside MP4's (docs/apps.md, "Its sound").
 *
 * The system's output has one owner, the worker of src/mixbus.c. A game, a
 * port and MP4 each have a ring that the worker reads, and a socket to it.
 * They are the system's own programs or the player's, and the worker takes
 * them at their word: the source they say they are, the boost they ask, the
 * cursors in their ring, the length of their memory. An app is a stranger.
 * On that socket it could say it is the launcher, and move, mute or end
 * everybody's sound.
 *
 * So an app never has it. `zyapp start` leaves a small process outside the
 * box, the sound's keeper, and the app gets one open file to it, the door
 * (ZYRUN_SOUND_FD): a socket of a pair, with no name and no other end. Each
 * PCM the app opens asks there for a line (src/mixbus.h, mix_join_door; the
 * plugin is zymix.c, as a port's). The keeper makes the line: a ring and a
 * socket of their own, which only this app and this keeper have. It reads
 * the ring, and plays what it read into the worker as a port's line
 * (MIX_PCM). Nothing of the worker's, of MP4's or of another program's is
 * in the app's reach, and nothing the app writes is read by the worker.
 *
 * What the keeper holds an app to, a line at a time:
 *   - The ring is the keeper's, and sealed: it cannot be cut short or grown,
 *     so a read of it never meets memory that is gone (SIGBUS).
 *   - The cursor the keeper reads at is its own copy. An app's cursor that
 *     says more than the ring holds ends that line.
 *   - Samples are copied out before anything is made of them.
 *   - Nothing waits for the app: every send to it returns at once, and a
 *     line whose app reads no answers ends.
 *   - The boost is the player's, read here from the system's file. In the
 *     mix a line's boost is the song's too (mixbus.c, render_lines), so an
 *     app's own word for it is never read.
 *   - APPSOUND_LINES lines at once, whatever it asks.
 * A line that ends is that line's silence. The app's next open asks anew.
 *
 * The keeper keeps every right the app gave up, as the cards' keeper does:
 * the two are the same user, and a process with fewer rights than that is
 * one an app could open in /proc, with the system's whole root in it.
 *
 * It ends when the app has: the kernel closes the app's end of the door and
 * of every line. An app whose keeper is gone has no sound and waits for
 * nothing: its line says so (POLLHUP), and an open fails. */
#include "mixbus.h"
#include "eqdsp.h"

#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>

/* An app's own sounds, its music, and libzyper's zy_sound beside them
 * (sdk/src/sound.c) are three. */
#define APPSOUND_LINES 16
/* What one pass reads of a line's wake-ups, which only wake */
#define APPSOUND_WAKES 32
/* Lines of the keeper's in one run of an app: it says why, not each time */
#define APPSOUND_SAID 20

typedef struct {
	int fd;              /* the keeper's end of the line; -1 for no line */
	mix_ring *q;         /* what the app writes */
	unsigned taken;      /* read from it, in frames: never read back from the ring */
	unsigned told;       /* the cursor the app was last told */
	bool failed;         /* and whether the output fails */
	mix_client to;       /* the same sound's line to the worker */
	eq_state eq;
	bool begun;
} appsound_line;

static void appsound_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void appsound_say(const char *fmt, ...)
{
	static int said;
	char line[200];
	va_list ap;

	if (said >= APPSOUND_SAID) return;
	va_start(ap, fmt);
	vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	fprintf(stderr, "zyapp: the sound: %s%s\n", line, ++said == APPSOUND_SAID ? " (and no more of this)" : "");
}

static void appsound_end(appsound_line *l)
{
	mix_leave(&l->to, false);
	if (l->q) munmap(l->q, sizeof *l->q);
	if (l->fd >= 0) close(l->fd);
	memset(l, 0, sizeof *l);
	l->fd = -1;
}

/* A ring the app can write and neither cut nor grow. Its file, or -1. */
static int appsound_ring(mix_ring **q)
{
	/* By their values, which an older C library has no names for (Linux 3.17) */
	const unsigned cloexec = 1, sealing = 2;                  /* MFD_CLOEXEC, MFD_ALLOW_SEALING */
	const int add_seals = 1033, seals = 1 | 2 | 4;            /* F_ADD_SEALS; SEAL, SHRINK, GROW */
	int mem = (int)syscall(SYS_memfd_create, "zyperos-app-pcm", cloexec | sealing);
	void *m;

	if (mem < 0) return -1;
	if (!ftruncate(mem, sizeof(mix_ring)) && !fcntl(mem, add_seals, seals) &&
	    (m = mmap(NULL, sizeof(mix_ring), PROT_READ | PROT_WRITE, MAP_SHARED, mem, 0)) != MAP_FAILED) {
		*q = m;
		/* Nobody reads it yet: the app's first samples wake the keeper */
		MIX_STORE(&(*q)->sleeping, 1);
		return mem;
	}
	close(mem);
	return -1;
}

/* A line for the app, made and handed over, or the answer that there is
 * none. An app that asks and reads no answers fills the door: its line is
 * taken back, and nothing waits. */
static void appsound_open(int door, appsound_line *lines)
{
	appsound_line *l = NULL;
	int pair[2], mem;
	/* Room for some ten answers, and not for what the system gives a socket
	 * by itself, which differs by system. A program that reads its answers
	 * has one there, two at the most. */
	const int room = 4096;

	for (int i = 0; i < APPSOUND_LINES && !l; i++)
		if (lines[i].fd < 0) l = &lines[i];
	if (!l) {
		appsound_say("the app has %d lines open, and no more are given", APPSOUND_LINES);
		goto none;
	}
	if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, pair)) {
		appsound_say("no socket for a line: %s", strerror(errno));
		goto none;
	}
	l->fd = pair[0];
	if (setsockopt(l->fd, SOL_SOCKET, SO_SNDBUF, &room, sizeof room)) {
		appsound_say("a line's socket takes no size: %s", strerror(errno));
	} else if ((mem = appsound_ring(&l->q)) < 0) {
		appsound_say("no memory for a line: %s", strerror(errno));
	} else if (!mix_join(&l->to, MIX_PCM)) {
		appsound_say("the system's output takes no line; the app's sound does not open");
		close(mem);
	} else {
		const int give[2] = { pair[1], mem };
		const bool given = !mix_give(door, give);

		if (!given) appsound_say("a line was not taken: %s", strerror(errno));
		close(mem);
		close(pair[1]);
		if (!given) appsound_end(l);
		else eq_init(&l->eq, 48000);
		return;
	}
	close(pair[1]);
	appsound_end(l);
none:
	if (send(door, "n", 1, MSG_NOSIGNAL | MSG_DONTWAIT) != 1)
		appsound_say("the app was not told that it has no line: %s", strerror(errno));
}

/* What the app wrote since the last pass, into the worker's ring, through
 * the player's equalizer. False for a cursor that cannot be. */
static bool appsound_take(appsound_line *l, const volatile eq_share *set)
{
	int16_t buf[2 * MIX_PERIOD];
	int8_t bands[EQ_BANDS], gain;
	unsigned n = MIX_LOAD(&l->q->written) - l->taken;

	/* An app's ring is as long as the worker's, and it was told of a frame's
	 * end only once the worker had taken it. So one that keeps to its ring
	 * always fits. */
	if (n > MIX_CAP - mix_queued(&l->to)) {
		appsound_say("a line's cursor says more than its ring holds; the line ends");
		return false;
	}
	while (n) {
		const unsigned at = l->taken % MIX_CAP;
		unsigned k = n < MIX_PERIOD ? n : MIX_PERIOD;

		if (k > MIX_CAP - at) k = MIX_CAP - at;
		memcpy(buf, l->q->data + 2 * at, 2 * k * sizeof *buf);
		if (eq_share_read(set, bands, &gain)) {
			if (!l->begun) eq_jump(&l->eq, bands);
			else eq_set(&l->eq, bands);
			mix_boost(&l->to, gain);
		}
		eq_run(&l->eq, buf, (int)k);
		/* None taken: the output fails, which the app is told below. The
		 * frames stay where they are. */
		if (!mix_write(&l->to, buf, k)) break;
		l->begun = true;
		l->taken += k;
		n -= k;
	}
	return true;
}

/* One look at a line: what the app wrote goes on, and what the worker played
 * is told to the app. False when the line ends. */
static bool appsound_pass(appsound_line *l, const volatile eq_share *set)
{
	mix_ring *q = l->q, *to = l->to.q;

	if (mix_lost(&l->to)) {
		appsound_say("the system's output is gone; the line ends");
		return false;
	}
	/* Armed before the look, as the worker arms its own (mix_write) */
	__atomic_exchange_n(&q->sleeping, 1, __ATOMIC_SEQ_CST);
	/* The plugin discards only what it is about to close (zymix.c, stop) */
	if (MIX_LOAD(&q->generation)) return false;
	const bool on = MIX_LOAD(&q->playing) != 0;
	if (!MIX_LOAD(&to->failed) && !appsound_take(l, set)) return false;
	if (on != (l->to.playing != 0)) {
		mix_playing(&l->to, on);
		/* The frames written before the start are heard from here. A full
		 * socket has wake-ups in it that the worker has not read yet. */
		if (on && send(l->to.fd, "w", 1, MSG_NOSIGNAL | MSG_DONTWAIT) != 1 && errno != EAGAIN) return false;
	}
	/* The worker's answer asked for before its cursor is read, so that none
	 * is missed, and not while it has nothing of this line: it would wake
	 * this process at each of MP4's blocks. */
	__atomic_exchange_n(&to->waiting, 1, __ATOMIC_SEQ_CST);
	const unsigned queued = mix_queued(&l->to);
	if (!queued) __atomic_exchange_n(&to->waiting, 0, __ATOMIC_SEQ_CST);

	const unsigned read = l->taken - queued;
	const bool failed = MIX_LOAD(&to->failed) != 0;
	const bool news = read != l->told || failed != l->failed;

	MIX_STORE(&q->presented, MIX_LOAD(&to->presented));
	MIX_STORE(&q->failed, failed);
	MIX_STORE(&q->read, read);
	l->told = read;
	l->failed = failed;
	/* Told after the cursor is there: an app that asks later sees it */
	if (news && __atomic_exchange_n(&q->waiting, 0, __ATOMIC_SEQ_CST) &&
	    send(l->fd, failed ? "e" : "r", 1, MSG_NOSIGNAL | MSG_DONTWAIT) != 1) {
		if (errno == EAGAIN) appsound_say("a line's app reads no answers; the line ends");
		return false;
	}
	return true;
}

/* Every wake-up that is there, APPSOUND_WAKES at the most. False at the end
 * of the connection. */
static bool appsound_woken(int fd)
{
	char byte;
	ssize_t n = 1;

	for (int i = 0; i < APPSOUND_WAKES && n > 0; i++) n = recv(fd, &byte, 1, MSG_DONTWAIT);
	return n > 0 || (n < 0 && (errno == EAGAIN || errno == EINTR));
}

/* The keeper, until the app's last process has ended */
static void appsound_run(int door, const char *share)
{
	static appsound_line lines[APPSOUND_LINES];
	struct pollfd fds[1 + 2 * APPSOUND_LINES];
	const volatile eq_share *set = NULL;
	const size_t whole = offsetof(eq_share, pop_seq);
	struct stat st;
	char byte;
	int fd, open_lines = 0;

	for (int i = 0; i < APPSOUND_LINES; i++) lines[i].fd = -1;
	if ((fd = open(share, O_RDONLY | O_CLOEXEC)) >= 0) {
		if (!fstat(fd, &st) && st.st_size >= (off_t)whole) {
			void *m = mmap(NULL, whole, PROT_READ, MAP_SHARED, fd, 0);

			if (m != MAP_FAILED) set = m;
		}
		close(fd);
	}
	if (!set) appsound_say("no equalizer's file at %s; the app's sound goes on as it came", share);
	while (door >= 0 || open_lines) {
		fds[0] = (struct pollfd){ .fd = door, .events = POLLIN };
		for (int i = 0; i < APPSOUND_LINES; i++) {
			fds[1 + 2 * i] = (struct pollfd){ .fd = lines[i].fd, .events = POLLIN };
			fds[2 + 2 * i] = (struct pollfd){ .fd = lines[i].fd < 0 ? -1 : lines[i].to.fd, .events = POLLIN };
		}
		if (poll(fds, 1 + 2 * APPSOUND_LINES, -1) < 0) {
			if (errno == EINTR) continue;
			appsound_say("poll: %s", strerror(errno));
			break;
		}
		open_lines = 0;
		for (int i = 0; i < APPSOUND_LINES; i++) {
			appsound_line *l = &lines[i];

			if (l->fd < 0) continue;
			/* The worker's end of it is looked at in the pass (mix_lost) */
			if (((fds[1 + 2 * i].revents | fds[2 + 2 * i].revents) &&
			     (!appsound_woken(l->fd) || (appsound_woken(l->to.fd), !appsound_pass(l, set)))))
				appsound_end(l);
			else open_lines++;
		}
		if (fds[0].revents) {
			const ssize_t n = recv(door, &byte, 1, MSG_DONTWAIT);

			if (n == 1 && byte == 'o') {
				appsound_open(door, lines);
				open_lines = 1;    /* or none: the next look counts them */
			} else if (!n || (n < 0 && errno != EAGAIN && errno != EINTR)) {
				close(door);
				door = -1;
			}
		}
	}
	for (int i = 0; i < APPSOUND_LINES; i++) appsound_end(&lines[i]);
}

/* The keeper started. The app's end of the door, which goes on through an
 * exec. The process that asks becomes the app, and the keeper is not its
 * child: an app that waits for its children would wait for one it never
 * made, for as long as it runs. `others` are the caller's open files that the keeper must not hold
 * open behind it, -1 for none. With no process to keep it the door is there
 * and shut: each open of the app's sound fails at once, and says so. -1,
 * with errno, where there is not even a door. */
static int appsound_start(const char *share, const int *others, int n)
{
	int pair[2], st = 1;
	pid_t pid;

	if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair)) return -1;
	if (fcntl(pair[1], F_SETFD, 0)) {
		const int e = errno;

		close(pair[0]);
		close(pair[1]);
		errno = e;
		return -1;
	}
	if ((pid = fork()) == 0) {
		close(pair[1]);
		for (int i = 0; i < n; i++)
			if (others[i] >= 0) close(others[i]);
		setsid();
		if (chdir("/") != 0 || (pid = fork()) < 0) _exit(1);
		if (pid) _exit(0);
		signal(SIGHUP, SIG_IGN);
		signal(SIGPIPE, SIG_IGN);
		/* Before every ordinary process, an app that keeps the processor
		 * busy among them. Never at the worker's real-time priority: how
		 * often this process runs is an app's to say. */
		if (setpriority(PRIO_PROCESS, 0, -20)) appsound_say("at the ordinary priority: %s", strerror(errno));
		appsound_run(pair[0], share);
		_exit(0);
	}
	while (pid > 0 && waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
	if (!WIFEXITED(st) || WEXITSTATUS(st)) appsound_say("no process to keep it; the app has no sound");
	close(pair[0]);
	return pair[1];
}

#endif
