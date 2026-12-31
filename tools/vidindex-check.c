/* SPDX-License-Identifier: GPL-3.0-only */
/* check-vidindex: the run over a card's videos (src/mp4d/index.c), with a
 * stand-in for the reader of their headers that looks at the index's file as
 * each video is read: what is read is in it on the way, a run stopped halfway
 * keeps what it read, and the next one reads only what is left. The time
 * between two saves is this check's to set, so nothing here waits. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static unsigned save_ms;
#define INDEX_VIDEOS_SAVE_MS save_ms
#include "../src/mp4d/index.c"

static int fails;

#define CHECK(cond, ...) do { \
	if (!(cond)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
	               fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } \
} while (0)

static char card[128], file[300];
static int reads, stop_at, not_now;
static char seen[8][8];         /* at each read, what of a, b and c the file had */

/* "ab-": a and b with their length, c not; "" for no file */
static void look(char out[8])
{
	static const char *const P[] = { "Videos/a.mp4", "Videos/b.mp4", "Videos/Show/c.mp4" };
	mi_videos ix;
	int i, n = 0;

	out[0] = '\0';
	if (access(file, F_OK)) return;
	if (!mi_videos_load(file, &ix)) { snprintf(out, 8, "bad"); return; }
	for (i = 0; i < 3; i++) {
		const mi_video *v = mi_video_find(&ix, P[i]);

		out[n++] = !v ? '.' : v->ms == 60000 && v->mtime > 0 ? (char)('a' + i) : v->ms == 0 && v->mtime == 0 ? '-' : '?';
	}
	out[n] = '\0';
	mi_videos_free(&ix);
}

int tags_of_video(const char *path, tags_video *out)
{
	(void)path;
	if (reads < 8) look(seen[reads]);
	reads++;
	memset(out, 0, sizeof *out);
	if (reads == not_now) return -2;
	out->ms = 60000;
	out->w = 640;
	out->h = 360;
	out->fps_milli = 24000;
	snprintf(out->codec, sizeof out->codec, "h264");
	/* The run is told to stop while it is in this one, as index_stop does */
	if (reads == stop_at) {
		pthread_mutex_lock(&X.mu);
		X.stop = true;
		pthread_mutex_unlock(&X.mu);
	}
	return 1;
}

int tags_of_song(const char *path, tags_song *out) { (void)path; (void)out; return 0; }

static int woke;
static void wake(void) { woke++; }

/* One run over the videos: how many times it said the index is written */
static int go(unsigned ms, int stop)
{
	save_ms = ms;
	stop_at = stop;
	reads = woke = 0;
	memset(seen, 0, sizeof seen);
	X.stop = false;
	X.wake = wake;
	X.st = (index_status){ 0 };
	run_videos(card);
	CHECK(woke == X.st.videos, "%d saves, the launcher told %d times", X.st.videos, woke);
	return X.st.videos;
}

static void sh(const char *what)
{
	char cmd[600];

	snprintf(cmd, sizeof cmd, "cd '%s' && %s", card, what);
	if (system(cmd)) { fprintf(stderr, "vidindex-check: %s\n", cmd); exit(2); }
}

#define NEVER 3600000u

int main(void)
{
	char now[8];
	int n;

	snprintf(card, sizeof card, "/tmp/zyperos-vidindex-check-%ld", (long)getpid());
	snprintf(file, sizeof file, "%s/Videos/" MI_FILE, card);
	if (mkdir(card, 0755)) return 2;
	sh("mkdir -p Videos/Show && echo 1 > Videos/a.mp4 && echo 2 > Videos/b.mp4 && echo 3 > Videos/Show/c.mp4");

	n = go(0, 0);
	look(now);
	CHECK(reads == 3 && !seen[0][0], "a new card: %d read, the file there before the first (%s)", reads, seen[0]);
	CHECK(n == 3, "saved %d times on the way, one for each when each is due", n);
	/* The order is the folder's own: how many are in it, not which */
	CHECK(strlen(seen[1]) == 3 && strspn(seen[1], "abc-") == 3, "after one: %s", seen[1]);
	{
		int one = 0, two = 0, i;

		for (i = 0; seen[1][i]; i++) one += seen[1][i] != '-';
		for (i = 0; seen[2][i]; i++) two += seen[2][i] != '-';
		CHECK(one == 1 && two == 2, "on the way the file has %d, then %d (%s, %s)", one, two, seen[1], seen[2]);
	}
	CHECK(!strcmp(now, "abc"), "at the end: %s", now);

	n = go(0, 0);
	CHECK(n == 0 && reads == 0, "a card that did not change: %d read, %d saves", reads, n);

	sh("rm Videos/" MI_FILE);
	n = go(NEVER, 0);
	CHECK(n == 1 && reads == 3 && !seen[2][0], "none due on the way: one save, at the end (%d, %s)", n, seen[2]);

	sh("rm Videos/" MI_FILE);
	n = go(NEVER, 2);
	look(now);
	{
		int i, kept = 0, left = 0;

		for (i = 0; now[i]; i++) { kept += now[i] >= 'a'; left += now[i] == '-'; }
		CHECK(n == 1 && reads == 2 && kept == 2 && left == 1, "stopped in the second: %d read, kept %s", reads, now);
	}
	n = go(NEVER, 0);
	look(now);
	CHECK(n == 1 && reads == 1 && !strcmp(now, "abc"), "the next run: %d read, then %s", reads, now);

	sh("rm Videos/a.mp4");
	n = go(NEVER, 0);
	look(now);
	CHECK(n == 1 && reads == 0 && !strcmp(now, ".bc"), "one gone from the card: %d read, %s", reads, now);

	/* One the card would not give is read again, the others are not */
	sh("rm Videos/" MI_FILE);
	not_now = 1;
	go(NEVER, 0);
	not_now = 0;
	look(now);
	CHECK(reads == 2 && strlen(now) == 3 && strcspn(now, "-") < 3, "a card that would not give one: %d read, %s", reads, now);
	n = go(NEVER, 0);
	look(now);
	CHECK(n == 1 && reads == 1 && !strcmp(now, ".bc"), "read by the next run: %d read, %s", reads, now);

	/* The songs' part, which this does not run, is not to be called unused */
	index_stop();
	{
		char cmd[200];

		snprintf(cmd, sizeof cmd, "rm -rf '%s'", card);
		if (system(cmd)) return 2;
	}
	if (fails) { fprintf(stderr, "vidindex-check: %d failed\n", fails); return 1; }
	printf("vidindex-check: a card's videos are in its index as they are read, a run stopped halfway keeps what it "
	       "read, and the next reads the rest\n");
	return 0;
}
