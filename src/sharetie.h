/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SHARETIE_H
#define ZYPEROS_SHARETIE_H

/* Whose life a share hangs on (DESIGN.md 11.96), as its sender keeps it
 * (src/zystream/main.c) and as whoever holds it says it.
 *
 * NO HOLDER, NO SHARE. The sender ends with the program that shows on the
 * handheld that the screen is shared: it has the read end of a pipe whose
 * other end that program alone has open. The launcher holds it. Over a port
 * the launcher is gone, and portkeys is there for as long as the port is. So
 * the launcher can hand the share over before it leaves:
 *
 *   TIE_HAND   in the pipe: the holder goes, and another comes. The sender
 *              makes a named pipe, SHARETIE_PATH, and waits TIE_MS for it.
 *   TIE_PORT   portkeys opened the named pipe and holds the share. As it
 *              goes, with the port or by a crash, the sender waits TIE_MS for
 *              the launcher that comes back.
 *   TIE_HOME   that launcher holds it as the first one did: no wait after it.
 *
 * With nobody there in time the share ends. Nothing of the screen goes out
 * between two holders: there is no sign on the panel then, and the capture
 * vouches for no picture without one (src/zycap/sign.h). A word that is none
 * of these is the end, and so is the end of a holder that handed nothing over.
 *
 *   TIE_BLIND  from portkeys: this port keeps the display's pointer window for
 *              itself, or lets no pill on it. No sign, so no picture: whoever
 *              watches is told so (src/zystream/source.c).
 *   TIE_SEES   and that this is over.
 *
 * Plain C, no allocation, all of it here: tools/sharetie-check.c. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#define SHARETIE_PATH "/tmp/zyperos-share.tie"
/* A port's start: the launcher's last frames, launch.sh, and portkeys, which
 * is up before the port is; and the launcher's own start after it. A slow card
 * takes a few seconds for each. */
#define TIE_MS 20000

enum { TIE_HAND = 'H', TIE_PORT = 'P', TIE_HOME = 'L', TIE_BLIND = 'N', TIE_SEES = 'Y' };

/* ---- the sender's end ------------------------------------------------------- */

typedef enum { TIE_HELD, TIE_LENT, TIE_BETWEEN } tie_by;   /* the launcher's, portkeys's, nobody's */

typedef struct {
	int         fd;              /* to poll for POLLIN; -1 for a share tied to nobody (a test's) */
	const char *path;            /* the named pipe */
	bool        named;           /* fd is that one */
	bool        blind;
	tie_by      by;
	int64_t     until;           /* TIE_BETWEEN's end */
} sharetie;

/* The named pipe, new and read by nobody else, and at its name in one step: a
 * share that was handed over once has one there for as long as it lives. Who
 * opened the one before in the same moment holds nothing, sees that
 * (sharetie_held) and comes again. */
static inline bool sharetie_name(sharetie *t)
{
	char made[128];
	int fd;

	if (!t->path || snprintf(made, sizeof made, "%s.new", t->path) >= (int)sizeof made) return false;
	unlink(made);
	if (mkfifo(made, 0600) != 0) return false;
	fd = open(made, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
	if (fd < 0 || rename(made, t->path) != 0) {
		if (fd >= 0) close(fd);
		unlink(made);
		return false;
	}
	if (t->fd >= 0) close(t->fd);
	t->fd = fd;
	t->named = true;
	return true;
}

static inline bool sharetie_between(sharetie *t, int64_t now_ms)
{
	t->by = TIE_BETWEEN;
	t->blind = false;
	t->until = now_ms + TIE_MS;
	return sharetie_name(t);
}

/* Each turn of the sender's loop, with fd's revents: false as the share ends */
static inline bool sharetie_turn(sharetie *t, short revents, int64_t now_ms)
{
	bool gone = false;

	if (t->fd < 0) return true;
	while (revents) {
		char c;
		const ssize_t got = read(t->fd, &c, 1);

		if (got < 0 && errno == EINTR) continue;
		if (got < 0 && errno == EAGAIN) break;
		if (got <= 0) { gone = true; break; }
		if (c == TIE_HAND && t->by == TIE_HELD) {
			if (!sharetie_between(t, now_ms)) return false;
			return true;            /* what the old one still says is nobody's */
		}
		if (!t->named || t->by == TIE_HELD) return false;
		if (c == TIE_PORT && t->by == TIE_BETWEEN) t->by = TIE_LENT;
		else if (c == TIE_HOME) { t->by = TIE_HELD; t->blind = false; }
		else if ((c == TIE_BLIND || c == TIE_SEES) && t->by == TIE_LENT) t->blind = c == TIE_BLIND;
		else return false;
	}
	if (gone && t->by == TIE_HELD) return false;
	if (gone && t->by == TIE_LENT) return sharetie_between(t, now_ms);
	/* A holder that went before it said who it is: the time runs on */
	if (gone && !sharetie_name(t)) return false;
	return t->by != TIE_BETWEEN || now_ms < t->until;
}

static inline void sharetie_end(sharetie *t)
{
	if (t->named) unlink(t->path);
	if (t->fd >= 0) close(t->fd);
	t->fd = -1;
	t->named = false;
}

/* ---- the holder's end ------------------------------------------------------- */

static inline bool sharetie_say(int fd, char what)
{
	/* A sender that is gone is an answer, and not this program's end */
	void (*const was)(int) = signal(SIGPIPE, SIG_IGN);
	ssize_t n;

	do n = write(fd, &what, 1); while (n < 0 && errno == EINTR);
	signal(SIGPIPE, was == SIG_ERR ? SIG_DFL : was);
	return n == 1;
}

/* Holds the share that waits at `path`, as TIE_PORT or TIE_HOME: a descriptor
 * to keep open. SHARETIE_NONE where no share was ever handed over, and
 * SHARETIE_WAITS where one was and its sender does not listen: it is about to,
 * or it is gone. */
enum { SHARETIE_NONE = -1, SHARETIE_WAITS = -2 };
static inline int sharetie_hold(const char *path, char as)
{
	const int fd = open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
	struct stat st;

	if (fd < 0) return errno == ENXIO ? SHARETIE_WAITS : SHARETIE_NONE;
	if (fstat(fd, &st) == 0 && S_ISFIFO(st.st_mode) && st.st_uid == geteuid() && sharetie_say(fd, as)) return fd;
	close(fd);
	return SHARETIE_NONE;
}

/* The sender still has its end */
static inline bool sharetie_held(int fd)
{
	struct pollfd p = { fd, 0, 0 };

	return fd >= 0 && poll(&p, 1, 0) >= 0 && !(p.revents & (POLLERR | POLLHUP | POLLNVAL));
}

#endif
