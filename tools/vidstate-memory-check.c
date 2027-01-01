/* SPDX-License-Identifier: GPL-3.0-only */
/* Fail one allocation at a time in the real video state cache. The two
 * library entries and their saved positions do not need a card or player. */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static int calls, fail_at;
static void *test_calloc(size_t n, size_t size)
{
	return ++calls == fail_at ? NULL : calloc(n, size);
}

#define calloc test_calloc
#include "../src/vidstate.c"
#undef calloc

static ml_track tracks[] = { { .path = "Videos/Artist/Clip.mp4" }, { .path = "Videos/Film.mp4" } };
static ml_album albums[] = {
	{ .kind = ML_VIDEOS, .first = 0, .n = 1, .clip = true },
	{ .kind = ML_VIDEOS, .first = 1, .n = 1, .solo = true },
};
ml_lib g_mp4 = { .tracks = tracks, .ntracks = 2, .albums = albums, .nalbums = 2 };
unsigned g_mp4_gen;
static int writes, films;

db *db_dev(void) { return NULL; }
bool db_begin(db *d) { (void)d; return true; }
bool db_commit(db *d) { (void)d; return true; }
void db_each_prefix(db *d, const char *prefix, db_each_fn fn, void *ctx)
{
	(void)d; (void)prefix; (void)fn; (void)ctx;
}
bool db_get_str(db *d, const char *key, char *out, size_t n, const char *fallback)
{
	(void)d; (void)key; (void)fallback;
	snprintf(out, n, "300.0");
	return true;
}
bool db_set_str(db *d, const char *key, const char *value)
{
	(void)d;
	if (!strcmp(key, "video.Videos/Film.mp4") && !strcmp(value, "120.0")) { films++; return true; }
	fprintf(stderr, "unexpected write: %s = '%s'\n", key, value);
	writes++;
	return true;
}
void mp4_place_marked(const char *track, bool watched) { (void)track; (void)watched; }
const char *plat_video_big(void) { return NULL; }
const mi_video *mp4idx_video(const char *path) { (void)path; return NULL; }

int main(void)
{
	int failed = 0;
	if (!vidstate_all() || !calls) return 1;
	const int count = calls;
	for (fail_at = 1; fail_at <= count; fail_at++) {
		calls = writes = films = 0;
		g_mp4_gen++;
		const char *clip = tracks[0].path;
		bool detected = vidstate_clip(clip);
		double at = vidstate_place_of(clip);
		vidstate_place(clip, "90.0");
		vidstate_place(clip, "");
		vidstate_watched(clip);
		vidstate_place("Videos/Missing.mp4", "90.0");
		vidstate_place(tracks[1].path, "120.0");
		if (vidstate_all() || !detected || at != 0 || writes || films != 1 || vidstate_place_of(tracks[1].path) != 300) {
			fprintf(stderr, "FAIL allocation %d: clip=%d, at=%.1f, writes=%d\n", fail_at, detected, at, writes);
			failed++;
		}
	}
	printf("vidstate: %d allocation failures tested, %d failed\n", count, failed);
	return failed != 0;
}
