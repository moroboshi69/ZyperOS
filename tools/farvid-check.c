/* SPDX-License-Identifier: GPL-3.0-only */
/* check-farvid's own half: the launcher's fetcher (src/farvid.c) with its real
 * curl, and the daemon's reader (src/mp4d/far.c) with FFmpeg, on a file that
 * tools/farvid-check.py serves.
 *
 *     farvid-check MODE URL FILE
 *
 * prints one line, which that script reads. */
#include "../src/farvid.h"
#include "../src/farwin.h"
#include "../src/mp4d/far.h"

#include <libavformat/avformat.h>
#include <libavutil/adler32.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

static const char *url;
static atomic_bool cut, off;
static atomic_int asks;                  /* tenths of a second that the first question takes */
static atomic_int moves;                 /* the network changes this often, each 5 MB */

static bool where(void *ctx, net_req *q)
{
	(void)ctx;
	if (atomic_load(&off)) return false;
	/* An answer that takes longer than a launcher that is gone */
	for (int i = atomic_exchange(&asks, 0); i > 0 && farvid_wanted(); i--) usleep(100000);
	q->url = url;
	q->header[0] = "x-api-key: a-key";
	return true;
}
static bool moved(void *ctx)
{
	static long long last;

	(void)ctx;
	if (atomic_load(&moves) <= 0 || farvid_came() - last < 5 << 20) return false;
	last = farvid_came();
	atomic_fetch_sub(&moves, 1);
	return true;
}
static bool stop(void *ctx) { (void)ctx; return atomic_load(&cut); }

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

typedef struct { const char *path; int kind; double from, until; unsigned sum; long n; int err; double opened; } job;

/* Every packet of one kind, summed */
static void *reads(void *arg)
{
	job *j = arg;
	AVFormatContext *f = NULL;
	AVPacket *p = av_packet_alloc();
	const double t = now();
	int si, r;

	j->sum = 1;
	if ((j->err = far_open(&f, j->path, stop, NULL)) < 0) return NULL;
	if ((j->err = avformat_find_stream_info(f, NULL)) < 0) { far_close(&f); return NULL; }
	far_ready(f);
	j->opened = now() - t;
	si = av_find_best_stream(f, (enum AVMediaType)j->kind, -1, -1, NULL, 0);
	if (j->from > 0) av_seek_frame(f, -1, (int64_t)(j->from * AV_TIME_BASE), AVSEEK_FLAG_BACKWARD);
	while ((r = av_read_frame(f, p)) >= 0) {
		const double at = (double)p->pts * av_q2d(f->streams[p->stream_index]->time_base);
		const bool mine = p->stream_index == si;

		if (mine) { j->sum = (unsigned)av_adler32_update(j->sum, p->data, (unsigned)p->size); j->n++; }
		av_packet_unref(p);
		if (mine && j->until > 0 && at > j->until) { r = AVERROR_EOF; break; }
	}
	j->err = r == AVERROR_EOF ? 0 : r;
	av_packet_free(&p);
	far_close(&f);
	return NULL;
}

/* The sound and the picture, each by a reader of its own, as the daemon does */
static bool both(const char *path, const char *file, double from, double until, double *opened)
{
	job j[4] = { { path, AVMEDIA_TYPE_VIDEO, from, until, 0, 0, 0, 0 }, { path, AVMEDIA_TYPE_AUDIO, from, until, 0, 0, 0, 0 },
	             { file, AVMEDIA_TYPE_VIDEO, from, until, 0, 0, 0, 0 }, { file, AVMEDIA_TYPE_AUDIO, from, until, 0, 0, 0, 0 } };
	pthread_t t[4];

	for (int i = 0; i < 4; i++) pthread_create(&t[i], NULL, reads, &j[i]);
	for (int i = 0; i < 4; i++) pthread_join(t[i], NULL);
	if (opened) *opened = j[0].opened;
	for (int i = 0; i < 2; i++)
		if (j[i].err || !j[i].n || j[i].n != j[i + 2].n || j[i].sum != j[i + 2].sum) {
			printf("differs: %s error %d, %ld of %ld packets\n", i ? "sound" : "picture", j[i].err, j[i].n, j[i + 2].n);
			return false;
		}
	return true;
}

static void *cuts(void *arg)
{
	usleep(700000);
	if (arg) farvid_close();
	else atomic_store(&cut, true);
	return NULL;
}

int main(int argc, char **argv)
{
	const char *mode = argc > 3 ? argv[1] : "", *file = argc > 3 ? argv[3] : "";
	char rel[64], path[96];
	double opened = 0, t;

	if (argc < 4) return 2;
	url = argv[2];
	av_log_set_level(AV_LOG_QUIET);
	if (!strcmp(mode, "moved")) { atomic_store(&moves, 3); mode = "whole"; }
	if (!strcmp(mode, "asks")) { atomic_store(&asks, FAR_GONE_MS / 100 + 20); mode = "whole"; }
	if (!farvid_open(&(farvid_from){ .where = where, .cut = moved }, rel, sizeof rel)) { printf("no window\n"); return 1; }
	snprintf(path, sizeof path, "/mnt/SDCARD/%s", rel);

	if (!strcmp(mode, "whole")) {
		if (!both(path, file, 0, 0, &opened)) return 1;
		printf("same, opened in %.2f s, %lld KB came\n", opened, farvid_came() / 1024);
	} else if (!strcmp(mode, "seek")) {
		/* As the daemon does it: the window stays, the file opens again */
		if (!both(path, file, 0, 2, NULL) || !both(path, file, 20, 22, &opened) || !both(path, file, 5, 7, NULL) || !both(path, file, 24, 0, NULL)) return 1;
		printf("same, opened in %.2f s, %lld KB came\n", opened, farvid_came() / 1024);
	} else if (!strcmp(mode, "stop") || !strcmp(mode, "close")) {
		pthread_t th;
		job j = { path, AVMEDIA_TYPE_VIDEO, 0, 0, 0, 0, 0, 0 };

		pthread_create(&th, NULL, cuts, !strcmp(mode, "close") ? &th : NULL);
		t = now();
		reads(&j);
		pthread_join(th, NULL);
		printf("%s after %.2f s\n", j.err ? "ended" : "read", now() - t);
	} else if (!strcmp(mode, "refused")) {
		job j = { path, AVMEDIA_TYPE_VIDEO, 0, 0, 0, 0, 0, 0 };

		t = now();
		reads(&j);
		printf("%s, state %d, after %.2f s\n", j.err ? "ended" : "read", farvid_now(), now() - t);
	} else if (!strcmp(mode, "late")) {
		/* A PLAY of a video that is gone opens nothing of the next */
		job j = { path, AVMEDIA_TYPE_VIDEO, 0, 0, 0, 0, 0, 0 };

		if (!farvid_open(&(farvid_from){ .where = where }, rel, sizeof rel)) return 1;
		reads(&j);
		printf("%s\n", j.err ? "ended" : "read");
	} else if (!strncmp(mode, "apart", 5)) {
		/* apartKEPT,DISTANCE: two readers that stand still, and a file
		 * whose index is kept: what is asked for ends */
		const int fd = open(FAR_PATH, O_RDWR);
		far_head *h = mmap(NULL, FAR_HEAD, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		int kept = 0, dist = 0, least = 1 << 20;
		long long was;

		if (h == MAP_FAILED || sscanf(mode, "apart%d,%d", &kept, &dist) != 2) return 1;
		FAR_SET(h->reader[0].live, (uint32_t)FAR_READING);
		for (t = now(); far_slot(h, (uint64_t)kept) < 0 && now() - t < 20;) usleep(1000);
		for (int i = 0; i < kept; i++) FAR_SET(h->keep[far_slot(h, (uint64_t)i)], 1u);
		FAR_SET(h->reader[1].at, (uint64_t)(kept + dist) * FAR_BLOCK);
		FAR_SET(h->reader[1].live, (uint32_t)FAR_READING);
		FAR_SET(h->reader[0].at, (uint64_t)kept * FAR_BLOCK);
		for (t = now(), was = -1; was != farvid_came() && now() - t < 20;) { was = farvid_came(); usleep(1500000); }
		for (int k = 0; k < 2; k++) {
			int n = 0;

			while (far_slot(h, (uint64_t)(kept + k * dist + n)) >= 0) n++;
			if (n < least) least = n;
		}
		printf("%s, %d blocks before each, short %d\n", was == farvid_came() ? "settled" : "goes on", least, farvid_short(30, true));
	} else if (!strcmp(mode, "jumps")) {
		/* A paused video that jumps: one reader stands at a block that is
		 * not here and asks for nothing, and the other waits for one near
		 * it. What it waits for comes, the window full or not: forward,
		 * near the end, back, a little on, and twice at once */
		const int fd = open(FAR_PATH, O_RDWR);
		far_head *h = mmap(NULL, FAR_HEAD, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		int64_t all, to[7];
		double most = 0;

		if (h == MAP_FAILED) return 1;
		FAR_SET(h->reader[0].live, (uint32_t)FAR_READING);
		FAR_SET(h->reader[1].live, (uint32_t)FAR_READING);
		for (t = now(); far_slot(h, 90) < 0 && now() - t < 20;) usleep(1000);
		all = (int64_t)(FAR_GET(h->size) / FAR_BLOCK);
		to[0] = 150, to[1] = all - 3, to[2] = 0, to[3] = 100, to[4] = 20, to[5] = 170, to[6] = 60;
		for (int i = 0; i < 14; i++) {
			const int64_t b = to[i / 2];
			const int waits = i % 2;     /* the first place or the second: neither is before the other */

			for (int k = 0; k < FAR_SLOTS; k++) {
				/* As after minutes elsewhere: nothing is here of where it goes */
				const uint64_t at = FAR_GET(h->tag[k]);

				if (at && at >= (uint64_t)b && at <= (uint64_t)b + 4) FAR_SET(h->tag[k], (uint64_t)0);
			}
			if (i > 9) {
				FAR_SET(h->reader[waits].at, (uint64_t)120 * FAR_BLOCK);      /* the first of two jumps, given up */
				FAR_SET(h->reader[waits].waits, 1u);
				usleep(30000);
			}
			FAR_SET(h->reader[!waits].at, (uint64_t)b * FAR_BLOCK);
			FAR_SET(h->reader[waits].at, (uint64_t)(b + 1) * FAR_BLOCK);
			FAR_SET(h->reader[waits].waits, 1u);
			for (t = now(); far_slot(h, (uint64_t)b + 1) < 0 && now() - t < 5;) usleep(1000);
			FAR_SET(h->reader[waits].waits, 0u);
			if (far_slot(h, (uint64_t)b + 1) < 0) { printf("nothing came for %s that waits at block %lld of %lld\n", waits ? "the second reader" : "the first", (long long)b + 1, (long long)all); return 1; }
			if (now() - t > most) most = now() - t;
			usleep(i % 4 ? 0 : 300000);   /* some with the window full, some at once */
		}
		printf("each came, the longest after %.2f s\n", most);
	} else if (!strcmp(mode, "short")) {
		/* A reader that plays: held while little is here, and let go */
		job j = { path, AVMEDIA_TYPE_VIDEO, 0, 0, 0, 0, 0, 0 };
		AVFormatContext *f = NULL;
		bool first, later;

		if (far_open(&f, path, NULL, NULL) < 0 || avformat_find_stream_info(f, NULL) < 0) { printf("no file\n"); return 1; }
		far_ready(f);
		first = farvid_short(30, true);
		for (t = now(); farvid_short(30, true) && now() - t < 20;) usleep(20000);
		later = farvid_short(30, true);
		printf("short %d, then %d after %.1f s\n", first, later, now() - t);
		far_close(&f);
		(void)j;
	}
	farvid_close();
	/* The window's name is gone at once, and the thread soon after */
	if (access(FAR_PATH, F_OK) == 0) { printf("the window is still there\n"); return 1; }
	usleep(200000);
	return 0;
}
