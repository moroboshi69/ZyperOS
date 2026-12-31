/* SPDX-License-Identifier: GPL-3.0-only */
/* See vidsubs.h. */
#include "vidsubs.h"

#include "app.h"
#include "db.h"
#include "ds/caption.h"
#include "i18n.h"
#include "mp4c.h"
#include "mp4idx.h"
#include "platform.h"
#include "subs.h"
#include "pathrows.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define WANT  "videosubs"
#define SOUND "videosound"
#define SIZE  "videosubsize"
#define DELAY VIDKEY_DELAY

#define TRACKS 40
/* A quarter of a second a press, five seconds each way */
#define DELAY_STEPS 20
/* More than this is no subtitle file: the longest film's is under 300 KB */
#define SRT_MOST (4 * 1024 * 1024)

typedef struct {
	int  stream;            /* in the video, -1 for a file beside it */
	char file[256];         /* that file's name */
	char lang[32], title[80];
} trk;

static struct {
	char     track[LIB_PATH];
	unsigned idx;           /* the index its tracks are from (mp4idx_gen) */
	bool     read;          /* ...which had read this video by then */
	trk      sub[TRACKS], snd[TRACKS];
	int      n, nsnd;
	int      on;            /* -1 off */
	int      delay, size;
	bool     sized;
	sub_list cues;          /* of the one that is on */
	char     said[SUB_TEXT * 2];
} S = { .on = -1 };

/* ---- which it has -------------------------------------------------------------- */

static int by_file(const void *a, const void *b) { return strcasecmp(((const trk *)a)->file, ((const trk *)b)->file); }

static int beside(const char *track, trk *out, int max)
{
	const char *slash = strrchr(track, '/'), *name = slash ? slash + 1 : track;
	char dir[LIB_PATH * 2];
	struct dirent *e;
	int n = 0;
	DIR *d;

	snprintf(dir, sizeof dir, "%s/%.*s", g_mp4_root, slash ? (int)(slash - track) : 0, track);
	if (!(d = opendir(dir))) return 0;
	while (n < max && (e = readdir(d))) {
		trk *t = &out[n];

		if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof t->file ||
		    !subs_beside(name, e->d_name, t->lang, sizeof t->lang, t->title, sizeof t->title))
			continue;
		snprintf(t->file, sizeof t->file, "%s", e->d_name);
		t->stream = -1;
		n++;
	}
	closedir(d);
	qsort(out, (size_t)n, sizeof *out, by_file);
	return n;
}

static int inside(const char *packed, bool text, trk *out, int max)
{
	mi_track t;
	int i, n = 0;

	for (i = 0; packed && n < max && mi_track_at(packed, i, &t); i++) {
		if (text && !t.text) continue;
		out[n] = (trk){ .stream = t.stream };
		/* "und": a file's way to say none */
		if (strcmp(t.lang, "und")) snprintf(out[n].lang, sizeof out[n].lang, "%s", t.lang);
		snprintf(out[n].title, sizeof out[n].title, "%s", t.title);
		n++;
	}
	return n;
}

static int find_subs(const char *track, trk *out)
{
	const mi_video *v = mp4idx_video(track);
	const int n = beside(track, out, TRACKS);

	return n + inside(v ? v->subs : NULL, true, out + n, TRACKS - n);
}

static int choose(const trk *t, int n, const char *key, bool loose)
{
	sub_name v[TRACKS];
	char want[128];
	int i;

	db_get_str(db_dev(), key, want, sizeof want, "");
	for (i = 0; i < n; i++) v[i] = (sub_name){ t[i].lang, t[i].title };
	return subs_choose(v, n, want, loose);
}

static void keep(const char *key, const trk *t)
{
	char want[128] = "";

	if (t) snprintf(want, sizeof want, "%s/%s", t->lang, t->title);
	db_set_str(db_dev(), key, want);
}

/* A file beside the video, read whole */
static void read_file(const trk *t)
{
	const char *slash = strrchr(S.track, '/');
	char path[LIB_PATH * 3];
	char *buf = NULL;
	long size = -1;
	FILE *f;

	snprintf(path, sizeof path, "%s/%.*s/%s", g_mp4_root, slash ? (int)(slash - S.track) : 0, S.track, t->file);
	if ((f = fopen(path, "rb")) && !fseek(f, 0, SEEK_END) && (size = ftell(f)) >= 0 && size <= SRT_MOST &&
	    !fseek(f, 0, SEEK_SET) && (buf = malloc((size_t)size + 1)) && fread(buf, 1, (size_t)size, f) == (size_t)size) {
		const int n = subs_srt(buf, (size_t)size, &S.cues);

		fprintf(stderr, "mp4: subtitles: %d lines in %s\n", n, t->file);
	} else {
		fprintf(stderr, "mp4: subtitles: cannot read %s (%ld bytes)\n", path, size);
	}
	free(buf);
	if (f) fclose(f);
}

static int stream_on(void) { return S.on >= 0 ? S.sub[S.on].stream : -1; }

static void turn_to(int i)
{
	S.on = i;
	S.said[0] = '\0';
	subs_free(&S.cues);
	if (i >= 0 && S.sub[i].stream < 0) read_file(&S.sub[i]);
}

/* What `track` has, and what of it is on */
static void take(const char *track)
{
	const mi_video *v = mp4idx_video(track);
	char key[LIB_PATH + 16];
	int on;

	snprintf(S.track, sizeof S.track, "%s", track);
	S.idx = mp4idx_gen();
	S.read = v && v->mtime > 0;
	S.n = find_subs(track, S.sub);
	S.nsnd = inside(v ? v->sound : NULL, false, S.snd, TRACKS);
	on = choose(S.sub, S.n, WANT, true);
	if (on >= 0 && !subs_lang_drawn(S.sub[on].lang, S.sub[on].title)) on = -1;
	turn_to(on);
	snprintf(key, sizeof key, DELAY "%s", track);
	S.delay = db_get_int(db_dev(), key, 0);
}

/* ---- the player's hooks ---------------------------------------------------------- */

void vidsubs_play(const char *track, int *sound, int *subs)
{
	int s;

	/* The same one again too: a file may have come beside it since */
	take(track);
	s = choose(S.snd, S.nsnd, SOUND, false);
	*sound = s >= 0 ? S.snd[s].stream : -1;
	*subs = stream_on();
}

void vidsubs_said(const char *track, int stream, double at, double dur, const char *text)
{
	/* The track before the one that is on now, its last words on their way */
	if (stream != stream_on() || strcmp(track, S.track)) return;
	subs_put(&S.cues, at, dur > 0 ? at + dur : 0, text);
}

bool vidsubs_step(void)
{
	const char *track = mp4c_track(mp4c_now()->index);
	char now[sizeof S.said];

	if (!track) return false;
	if (strcmp(track, S.track)) {
		/* A video the launcher found playing as it started */
		take(track);
		mp4c_subs(stream_on());
	} else if (S.idx != mp4idx_gen()) {
		/* The index read again, as it is several times while a card's
		 * videos are read: this one's tracks are new in it once, and
		 * taken again they would lose the lines that are here */
		const mi_video *v = mp4idx_video(track);
		const int was = stream_on(), s = mp4c_sound_now();
		int sound;

		if (S.read || !v || v->mtime <= 0) {
			S.idx = mp4idx_gen();
		} else {
			take(track);
			if (stream_on() != was) mp4c_subs(stream_on());
			sound = choose(S.snd, S.nsnd, SOUND, false);
			if (sound >= 0 && S.snd[sound].stream != s) mp4c_sound(S.snd[sound].stream);
		}
	}
	subs_at(&S.cues, mp4c_at_live() - S.delay / 4.0, now, sizeof now);
	if (!strcmp(now, S.said)) return false;
	snprintf(S.said, sizeof S.said, "%s", now);
	return true;
}

const char *vidsubs_text(void) { return S.said; }

/* ---- what is chosen --------------------------------------------------------------- */

static void name_of(const trk *t, int i, char *out, size_t n)
{
	const char *lang = subs_lang_name(t->lang);

	if (!lang && t->lang[0]) lang = t->lang;
	if (lang && t->title[0] && strcasecmp(lang, t->title)) snprintf(out, n, "%s \xc2\xb7 %s", lang, t->title);
	else if (lang || t->title[0]) snprintf(out, n, "%s", lang ? lang : t->title);
	else snprintf(out, n, T(S_MP4_TRACK_N), i + 1);
}

int vidsubs_n(void) { return S.n; }

bool vidsubs_name(int i, char *out, size_t n, bool *from_file)
{
	name_of(&S.sub[i], i, out, n);
	*from_file = S.sub[i].stream < 0;
	return subs_lang_drawn(S.sub[i].lang, S.sub[i].title);
}

int vidsubs_on(void) { return S.on; }

void vidsubs_set(int i)
{
	if (i == S.on || i >= S.n) return;
	turn_to(i);
	keep(WANT, i >= 0 ? &S.sub[i] : NULL);
	mp4c_subs(stream_on());
}

int vidsubs_size(void)
{
	if (!S.sized) {
		S.size = db_get_int(db_dev(), SIZE, DS_CAPTION_MEDIUM);
		if (S.size < 0 || S.size >= DS_CAPTION_SIZES) S.size = DS_CAPTION_MEDIUM;
		S.sized = true;
	}
	return S.size;
}

void vidsubs_size_turn(int dir)
{
	S.size = (vidsubs_size() + dir + DS_CAPTION_SIZES) % DS_CAPTION_SIZES;
	db_set_int(db_dev(), SIZE, S.size);
}

int vidsubs_delay(void) { return S.delay; }

void vidsubs_delay_turn(int dir)
{
	char key[LIB_PATH + 16];
	const int to = S.delay + dir;

	if (to < -DELAY_STEPS || to > DELAY_STEPS) return;
	S.delay = to;
	snprintf(key, sizeof key, DELAY "%s", S.track);
	db_set_int(db_dev(), key, to);
}

int vidsubs_sounds(void) { return S.nsnd; }

int vidsubs_sound_on(void)
{
	int i;

	for (i = 0; i < S.nsnd; i++)
		if (S.snd[i].stream == mp4c_sound_now()) return i;
	return -1;
}

void vidsubs_sound_name(int i, char *out, size_t n) { name_of(&S.snd[i], i, out, n); }

void vidsubs_sound_turn(int dir)
{
	int i = vidsubs_sound_on();

	if (S.nsnd < 2) return;
	i = i < 0 ? 0 : (i + dir + S.nsnd) % S.nsnd;
	keep(SOUND, &S.snd[i]);
	mp4c_sound(S.snd[i].stream);
}

/* ---- a page's words ------------------------------------------------------------------ */

void vidsubs_of(const char *track, char *out, size_t n)
{
	/* The last one asked for: its page asks each frame */
	static struct { char track[LIB_PATH], said[160]; unsigned idx; lang in; } last;
	trk t[TRACKS];
	const char *names[TRACKS];
	int i, k, langs = 0, total;

	if (strcmp(last.track, track) || last.idx != mp4idx_gen() || last.in != i18n_lang() || !last.track[0]) {
		snprintf(last.track, sizeof last.track, "%s", track);
		last.idx = mp4idx_gen();
		last.in = i18n_lang();
		last.said[0] = '\0';
		total = find_subs(track, t);
		for (i = 0; i < total; i++) {
			const char *name = subs_lang_name(t[i].lang);

			for (k = 0; name && k < langs && strcmp(names[k], name); k++) ;
			if (name && k == langs) names[langs++] = name;
		}
		if (total && !langs) snprintf(last.said, sizeof last.said, "%s", T(S_MP4_SUBS));
		else if (langs > 2) snprintf(last.said, sizeof last.said, T(S_MP4_LANGS_N), langs);
		else if (langs) snprintf(last.said, sizeof last.said, "%s%s%s", names[0], langs > 1 ? ", " : "", langs > 1 ? names[1] : "");
	}
	snprintf(out, n, "%s", last.said);
}
