/* SPDX-License-Identifier: GPL-3.0-only */
/* See mp4idx.h. */
#include "mp4idx.h"

#include "app.h"
#include "mp4c.h"
#include "panel.h"      /* shot_path */

#include <stdio.h>

static mi_index g_ix;
static mi_videos g_videos;       /* the videos', loaded with it */
static bool     g_loaded;        /* tried: g_ix is what the card had */
static unsigned g_gen = 1;
static unsigned g_ran_for;       /* the library (g_mp4_gen) the last run was asked for, +1 */
static const char *g_shot;

static void load_videos(void)
{
	char file[LIB_PATH * 2];

	mi_videos_free(&g_videos);
	snprintf(file, sizeof file, "%s/Videos/" MI_FILE, g_mp4_root);
	mi_videos_load(file, &g_videos);
}

static void load(void)
{
	char file[LIB_PATH * 2];

	load_videos();
	mi_free(&g_ix);
	if (g_shot) snprintf(file, sizeof file, "%s", g_shot);
	else        snprintf(file, sizeof file, "%s/Music/" MI_FILE, g_mp4_root);
	mi_load(file, &g_ix);
	g_loaded = true;
	g_gen++;
}

void mp4idx_shot(const char *file)
{
	g_shot = file;
	g_loaded = false;
}

void mp4idx_open(void)
{
	/* A shot has no MP4 to ask */
	if (g_shot || shot_path || g_ran_for == (unsigned)g_mp4_gen + 1) return;
	g_ran_for = (unsigned)g_mp4_gen + 1;
	mp4c_index_ask();
}

void mp4idx_step(void)
{
	bool changed;

	/* The videos' index is there before the run ends */
	if (mp4c_index_videos_take() && g_loaded) {
		load_videos();
		g_gen++;
	}
	if (!mp4c_index_take(&changed)) return;
	if (changed || !g_loaded) load();
}

const mi_song *mp4idx_song(const char *path)
{
	if (!g_loaded) load();
	return mi_find(&g_ix, path);
}

const mi_video *mp4idx_video(const char *path)
{
	if (!g_loaded) load();
	return mi_video_find(&g_videos, path);
}

const mi_index *mp4idx_get(void)
{
	if (!g_loaded) load();
	return &g_ix;
}

unsigned mp4idx_gen(void)
{
	if (!g_loaded) load();
	return g_gen;
}

bool mp4idx_running(int *done, int *n)
{
	mp4c_index_run r;

	mp4c_index_now(&r);
	if (done) *done = r.done;
	if (n) *n = r.n;
	return r.wanted;
}
