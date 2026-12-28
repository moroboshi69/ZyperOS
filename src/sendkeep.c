/* SPDX-License-Identifier: GPL-3.0-only */
/* An app's send at its keeper. See sendkeep.h. */
#include "sendkeep.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

void sendkeep_init(struct sendkeep *k, const char *dir, const char *app)
{
	memset(k, 0, sizeof *k);
	k->dir = dir && dir[0] == '/' ? dir : NULL;
	k->app = app && *app ? app : NULL;
	k->to_fd = k->from_fd = -1;
	sendask_got_init(&k->got);
	sendgate_init(&k->gate);
	sendlink_init(&k->link);
}

/* The request at work is over: its file goes, the gate counts from now */
static void over(struct sendkeep *k, long now_ms)
{
	if (k->file[0]) unlink(k->file);
	k->file[0] = '\0';
	k->id = 0;
	sendgate_end(&k->gate, now_ms);
}

void sendkeep_end(struct sendkeep *k)
{
	if (k->file[0]) unlink(k->file);
	k->file[0] = '\0';
	k->held = false;
	if (k->to_fd >= 0) close(k->to_fd);
	if (k->from_fd >= 0) close(k->from_fd);
	k->to_fd = k->from_fd = -1;
}

/* portkeys's pipe back, opened for reading: its writer need not be there */
static void from_open(struct sendkeep *k)
{
	char path[200];

	if (k->from_fd >= 0 || !k->dir) return;
	if (snprintf(path, sizeof path, "%s/" SENDKEEP_SAID, k->dir) >= (int)sizeof path) return;
	k->from_fd = open(path, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
}

int sendkeep_fd(struct sendkeep *k)
{
	from_open(k);
	return k->from_fd;
}

/* All of `bytes` into a new file at `path`, the keeper's alone to read:
 * never an existing one, never through a link */
static bool file_put(const char *path, const char *bytes, size_t len)
{
	const int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	size_t at = 0;

	if (fd < 0) return false;
	while (at < len) {
		const ssize_t w = write(fd, bytes + at, len - at);

		if (w < 0 && errno == EINTR) continue;
		if (w <= 0) break;
		at += (size_t)w;
	}
	if (close(fd) != 0 || at != len) {
		unlink(path);
		return false;
	}
	return true;
}

/* portkeys asked for the request that is written down: -1 where it has
 * the line, or the result for the app where nobody took it */
static int ask_now(struct sendkeep *k, long now_ms)
{
	char path[200], line[SENDLINK_LINE];
	size_t n;

	sendgate_take(&k->gate, now_ms);
	from_open(k);
	/* portkeys reads this pipe for as long as it runs: with nobody there
	 * (no portkeys, or one that is starting again) it does not open */
	if (k->to_fd < 0 && snprintf(path, sizeof path, "%s/" SENDKEEP_ASK, k->dir) < (int)sizeof path)
		k->to_fd = open(path, O_WRONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
	n = k->to_fd >= 0 && k->from_fd >= 0 ? sendlink_ask(line, sizeof line, k->n, k->app, k->file) : 0;
	if (!n || write(k->to_fd, line, n) != (ssize_t)n) {
		/* Nobody took it, or a pipe that is full: no page, and the app
		 * was never stopped */
		if (k->to_fd >= 0 && (errno == EPIPE || errno == ENXIO)) {
			close(k->to_fd);
			k->to_fd = -1;
		}
		over(k, now_ms);
		return CARDASK_SEND_REFUSED;
	}
	sendlink_begin(&k->link, k->n, now_ms);
	return -1;
}

/* The list kept for the request, judged NOW and turned into real paths,
 * written down, and portkeys asked: -1 where it has the line, or the
 * result for the app. Judged at the moment the pages are asked for, and
 * not before: an app runs on while its request waits its turn, and what
 * it named may be another thing by then (a link, where a folder was). */
static int judge_and_ask(struct sendkeep *k, long now_ms)
{
	static char real[SENDASK_MOST * (SENDASK_PATH_MOST + 1) * 3];
	enum sendask why;
	size_t len = 0;

	if (sendask_list(k->kept.bytes, k->kept.len, k->root[0], k->root[1], real, sizeof real, &len, &why) < 1) {
		k->id = 0;
		return CARDASK_SEND_REFUSED;
	}
	if (!++k->n) k->n = 1;
	if (snprintf(k->file, sizeof k->file, "%s/" SENDLINK_LIST "%u", k->dir, k->n) >= (int)sizeof k->file ||
	    !file_put(k->file, real, len)) {
		k->file[0] = '\0';
		k->id = 0;
		return CARDASK_SEND_REFUSED;
	}
	return ask_now(k, now_ms);
}

/* The request itself: judged, and portkeys asked, now or when the gap
 * after the last one's end is over. The result for the app now, or -1
 * where its answer comes later (sendkeep_tick). */
static int request(struct sendkeep *k, const struct cardask *ask, long now_ms)
{
	static char real[SENDASK_MOST * (SENDASK_PATH_MOST + 1) * 3];
	enum sendask why = sendask_got_whole(&k->got, ask->id, cardask_send_count(ask));
	size_t len = 0;
	long left;

	if (why != SENDASK_OK) return CARDASK_SEND_REFUSED;
	if (!k->dir || !k->app || !k->root[0]) return CARDASK_SEND_REFUSED;
	/* One at a time: one that waits its turn is one too */
	if (k->id) return CARDASK_SEND_REFUSED;
	left = sendgate_left(&k->gate, now_ms);
	k->kept = k->got;
	k->id = ask->id;
	if (left <= 0) return judge_and_ask(k, now_ms);
	/* Inside the gap: no page yet, for an app that asks without end; and
	 * no refusal, for a player who asks again at once. Its turn comes. A
	 * list that is no list now is refused now; one that is, is judged
	 * again at its turn, and only then written down. */
	if (sendask_list(k->kept.bytes, k->kept.len, k->root[0], k->root[1], real, sizeof real, &len, &why) < 1) {
		k->id = 0;
		return CARDASK_SEND_REFUSED;
	}
	k->held = true;
	k->held_at = now_ms + left;
	return -1;
}

bool sendkeep_asked(struct sendkeep *k, const struct cardask *ask, long now_ms, int *answer)
{
	*answer = -1;
	if (ask->what == CARDASK_SEND_PATH) {
		sendask_got_add(&k->got, ask->id, ask->b);
		return true;
	}
	if (ask->what != CARDASK_SEND) return false;
	*answer = request(k, ask, now_ms);
	/* The list is this request's alone, whatever became of it */
	sendask_got_init(&k->got);
	return true;
}

static int result_of(enum sendlink_end end)
{
	switch (end) {
	case SENDLINK_SENT: return CARDASK_DONE;
	case SENDLINK_PART: return CARDASK_SEND_PART;
	case SENDLINK_NONE: return CARDASK_SEND_NONE;
	case SENDLINK_REFUSED: break;
	}
	return CARDASK_SEND_REFUSED;
}

int sendkeep_tick(struct sendkeep *k, long now_ms, bool readable, bool gone, uint32_t *id, int *result)
{
	enum sendlink_end end = SENDLINK_REFUSED;
	enum sendlink_do todo = SENDLINK_WAIT;
	char byte;

	/* A request that waited its turn: portkeys is asked now. Where nobody
	 * takes it, that is its end. */
	if (k->held && now_ms >= k->held_at) {
		const uint32_t waited = k->id;

		k->held = false;
		if (judge_and_ask(k, now_ms) != -1) {
			*id = waited;
			*result = CARDASK_SEND_REFUSED;
			return SENDKEEP_ANSWER;
		}
	}

	/* Whole lines as they come, one at a time: a line too long for any of
	 * portkeys's is dropped to its end */
	while (readable && todo == SENDLINK_WAIT && k->from_fd >= 0 && read(k->from_fd, &byte, 1) == 1) {
		if (byte != '\n') {
			if (k->nline < sizeof k->line) k->line[k->nline++] = byte;
			continue;
		}
		if (k->nline < sizeof k->line) {
			k->line[k->nline] = '\0';
			todo = sendlink_step(&k->link, k->line, false, now_ms, &end);
		}
		k->nline = 0;
	}
	if (gone) {
		/* Its writer left: asked anew, so that the next one is heard, and
		 * half a line of the one that left is nobody's */
		if (k->from_fd >= 0) close(k->from_fd);
		k->from_fd = -1;
		k->nline = 0;
		from_open(k);
		if (k->to_fd >= 0) close(k->to_fd);
		k->to_fd = -1;
	}
	if (todo == SENDLINK_WAIT) todo = sendlink_step(&k->link, NULL, gone, now_ms, &end);
	if (todo == SENDLINK_WAIT || !k->id) return SENDKEEP_NOTHING;
	*id = k->id;
	*result = result_of(end);
	over(k, now_ms);
	return todo == SENDLINK_OVER_CONTINUE ? SENDKEEP_CONTINUE : SENDKEEP_ANSWER;
}

int sendkeep_wait(const struct sendkeep *k, long now_ms)
{
	long left;

	if (k->held) return k->held_at > now_ms ? k->held_at - now_ms > SENDGATE_GAP_MS ? SENDGATE_GAP_MS : (int)(k->held_at - now_ms) : 0;
	if (k->link.at != SENDLINK_ASKED) return -1;
	left = SENDLINK_TAKE_MS - (now_ms - k->link.asked_ms);
	return left < 0 ? 0 : left > SENDLINK_TAKE_MS ? SENDLINK_TAKE_MS : (int)left;
}
