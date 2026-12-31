/* SPDX-License-Identifier: GPL-3.0-only */
/* See mp4index.h.
 *
 * The file:
 *
 *   ZyperOS music index 1
 *   song <TAB> path <TAB> size <TAB> mtime <TAB> ms <TAB> track <TAB> disc
 *        <TAB> year <TAB> lyrics <TAB> title <TAB> artist <TAB> album artist
 *        <TAB> album <TAB> genre
 *
 * and the videos':
 *
 *   ZyperOS video index 1
 *   video <TAB> path <TAB> size <TAB> mtime <TAB> ms <TAB> width <TAB> height
 *         <TAB> fps x 1000 <TAB> codec <TAB> sound tracks <TAB> subtitle tracks
 *
 * Every text field escaped as the saved library's are (src/savedlib.c):
 * backslash, tab, newline and return as \\ \t \n \r. An escape is never
 * longer than what it stands for, so a line is unescaped where it lies and
 * the index's strings are the file's own bytes: one read, one block, and no
 * copy for each of ten thousand songs. */
#include "mp4index.h"

#include "atomic.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MI_MAGIC "ZyperOS music index 1"
#define MI_VIDEOS_MAGIC "ZyperOS video index 1"
/* No index comes near these; a file past them is not one */
#define MI_MAX   (64L << 20)
#define MI_SONGS 500000

int mi_number(const char *tag)
{
	long v = 0;
	int digits = 0;

	if (!tag) return 0;
	while (*tag == ' ') tag++;
	for (; *tag >= '0' && *tag <= '9' && digits < 6; tag++, digits++) v = v * 10 + (*tag - '0');
	return digits ? (int)v : 0;
}

int mi_year(const char *tag)
{
	const char *p;

	if (!tag) return 0;
	for (p = tag; *p; p++) {
		int k, v = 0;

		if (*p < '0' || *p > '9' || (p > tag && p[-1] >= '0' && p[-1] <= '9')) continue;
		for (k = 0; k < 4 && p[k] >= '0' && p[k] <= '9'; k++) v = v * 10 + (p[k] - '0');
		if (k == 4 && !(p[4] >= '0' && p[4] <= '9') && v >= 1000 && v <= 2999) return v;
	}
	return 0;
}

/* ---------- writing ---------- */

static void put_text(FILE *f, const char *s)
{
	for (s = s ? s : ""; *s; s++) {
		switch (*s) {
		case '\\': fputs("\\\\", f); break;
		case '\t': fputs("\\t", f); break;
		case '\n': fputs("\\n", f); break;
		case '\r': fputs("\\r", f); break;
		default:   fputc(*s, f); break;
		}
	}
}

/* A number as the readers take it (mi_load, mi_videos_load): one out of its range is not
 * known, never a line that makes the whole file no index */
static int known(int v, int most)
{
	return v > 0 && v <= most ? v : 0;
}

bool mi_write(const char *file, const mi_song *songs, int n)
{
	FILE *f = atomic_open(file, 0644);
	int i;

	if (!f) return false;
	fputs(MI_MAGIC "\n", f);
	for (i = 0; i < n; i++) {
		const mi_song *s = &songs[i];

		fputs("song\t", f);
		put_text(f, s->path);
		fprintf(f, "\t%lld\t%lld\t%d\t%d\t%d\t%d\t%d\t", s->size > 0 ? s->size : 0, s->mtime > 0 ? s->mtime : 0,
		        known(s->ms, MI_MS_MAX), known(s->track, MI_NO_MAX), known(s->disc, MI_NO_MAX),
		        known(s->year, MI_YEAR_MAX), known(s->lyrics, MI_LYRICS_TAG));
		put_text(f, s->title);
		fputc('\t', f);
		put_text(f, s->artist);
		fputc('\t', f);
		put_text(f, s->album_artist);
		fputc('\t', f);
		put_text(f, s->album);
		fputc('\t', f);
		put_text(f, s->genre);
		fputc('\n', f);
	}
	if (ferror(f)) {
		atomic_abort(f, file);
		return false;
	}
	return atomic_commit(f, file);
}

/* ---------- reading ---------- */

static char *read_all(const char *path, long *size)
{
	FILE *f = fopen(path, "rb");
	char *buf = NULL;

	if (!f) return NULL;
	if (fseek(f, 0, SEEK_END) == 0 && (*size = ftell(f)) > 0 && *size <= MI_MAX &&
	    fseek(f, 0, SEEK_SET) == 0 && (buf = malloc((size_t)*size + 1)) &&
	    fread(buf, 1, (size_t)*size, f) == (size_t)*size) {
		buf[*size] = '\0';
	} else {
		free(buf);
		buf = NULL;
	}
	fclose(f);
	return buf;
}

/* The next line, ended in place, or NULL at the end. A last line with no
 * newline is a file cut short, and is not a line. */
static char *next_line(char **at, char *end)
{
	char *s = *at, *nl;

	if (s >= end || !(nl = memchr(s, '\n', (size_t)(end - s)))) return NULL;
	*nl = '\0';
	*at = nl + 1;
	return s;
}

/* The next field of the line at *s, unescaped where it lies and ended. *s
 * goes to the field after, or NULL when this was the line's last. NULL for
 * no field left or a bad escape. */
static char *field(char **s)
{
	char *p = *s, *out = p, *start = p;

	if (!p) return NULL;
	for (; *p && *p != '\t'; p++) {
		char c = *p;

		if (c == '\\') {
			p++;
			c = *p == '\\' ? '\\' : *p == 't' ? '\t' : *p == 'n' ? '\n' : *p == 'r' ? '\r' : 0;
			if (!c) return NULL;
		}
		*out++ = c;
	}
	*s = *p == '\t' ? p + 1 : NULL;
	*out = '\0';
	return start;
}

static bool number(char **s, long long most, long long *out)
{
	char *got = field(s), *end;
	long long v;

	if (!got || !got[0]) return false;
	v = strtoll(got, &end, 10);
	if (*end || v < 0 || v > most) return false;
	*out = v;
	return true;
}

static bool small(char **s, int most, int *out)
{
	long long v;

	if (!number(s, most, &v)) return false;
	*out = (int)v;
	return true;
}

static unsigned hash_of(const char *s)
{
	unsigned h = 2166136261u;

	for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
	return h;
}

/* Entry i's path in either index: the first field of both */
static const char *path_at(const void *all, size_t each, int i)
{
	return *(const char *const *)(const void *)((const char *)all + (size_t)i * each);
}

/* The table a path is looked up in: open addressing, at most half full */
static bool table(const void *all, size_t each, int n, int **slot, int *count)
{
	int i, slots = 16;

	while (slots < n * 2) slots *= 2;
	*slot = malloc((size_t)slots * sizeof **slot);
	if (!*slot) return false;
	*count = slots;
	for (i = 0; i < slots; i++) (*slot)[i] = -1;
	for (i = 0; i < n; i++) {
		unsigned at = hash_of(path_at(all, each, i)) & (unsigned)(slots - 1);

		while ((*slot)[at] >= 0) at = (at + 1) & (unsigned)(slots - 1);
		(*slot)[at] = i;
	}
	return true;
}

static int look_up(const void *all, size_t each, const int *slot, int slots, const char *path)
{
	unsigned at;

	if (!slots || !path) return -1;
	at = hash_of(path) & (unsigned)(slots - 1);
	while (slot[at] >= 0) {
		if (!strcmp(path_at(all, each, slot[at]), path)) return slot[at];
		at = (at + 1) & (unsigned)(slots - 1);
	}
	return -1;
}

bool mi_load(const char *file, mi_index *out)
{
	char *at, *end, *line, *s, *w;
	long size = 0;
	int cap = 0;

	memset(out, 0, sizeof *out);
	if (!file || !(out->buf = read_all(file, &size))) return false;
	at = out->buf;
	end = out->buf + size;

	line = next_line(&at, end);
	if (!line || strcmp(line, MI_MAGIC)) goto bad;
	while ((s = line = next_line(&at, end))) {
		mi_song *g;

		if (!(w = field(&s)) || strcmp(w, "song")) goto bad;
		if (out->n == cap) {
			int more = cap ? cap * 2 : 256;
			mi_song *bigger;

			if (more > MI_SONGS || !(bigger = realloc(out->songs, (size_t)more * sizeof *bigger))) goto bad;
			out->songs = bigger;
			cap = more;
		}
		g = &out->songs[out->n];
		memset(g, 0, sizeof *g);
		if (!(g->path = field(&s)) || !g->path[0] ||
		    !number(&s, (long long)1 << 62, &g->size) || !number(&s, (long long)1 << 62, &g->mtime) ||
		    !small(&s, MI_MS_MAX, &g->ms) || !small(&s, MI_NO_MAX, &g->track) || !small(&s, MI_NO_MAX, &g->disc) ||
		    !small(&s, MI_YEAR_MAX, &g->year) || !small(&s, MI_LYRICS_TAG, &g->lyrics) ||
		    !(g->title = field(&s)) || !(g->artist = field(&s)) || !(g->album_artist = field(&s)) ||
		    !(g->album = field(&s)) || !(g->genre = field(&s)) || s)
			goto bad;
		out->n++;
	}
	/* What is left after the last whole line is a file cut short */
	if (at != end) goto bad;
	if (!table(out->songs, sizeof *out->songs, out->n, &out->slot, &out->slots)) goto bad;
	return true;
bad:
	mi_free(out);
	return false;
}

void mi_free(mi_index *ix)
{
	free(ix->songs);
	free(ix->slot);
	free(ix->buf);
	memset(ix, 0, sizeof *ix);
}

const mi_song *mi_find(const mi_index *ix, const char *path)
{
	int i = ix ? look_up(ix->songs, sizeof *ix->songs, ix->slot, ix->slots, path) : -1;

	return i >= 0 ? &ix->songs[i] : NULL;
}

/* ---------- the videos' ---------- */

bool mi_videos_write(const char *file, const mi_video *videos, int n)
{
	FILE *f = atomic_open(file, 0644);
	int i;

	if (!f) return false;
	fputs(MI_VIDEOS_MAGIC "\n", f);
	for (i = 0; i < n; i++) {
		const mi_video *v = &videos[i];

		fputs("video\t", f);
		put_text(f, v->path);
		fprintf(f, "\t%lld\t%lld\t%d\t%d\t%d\t%d\t", v->size > 0 ? v->size : 0, v->mtime > 0 ? v->mtime : 0,
		        known(v->ms, MI_MS_MAX), known(v->w, MI_SIDE_MAX), known(v->h, MI_SIDE_MAX),
		        known(v->fps_milli, MI_FPS_MAX));
		put_text(f, v->codec);
		fputc('\t', f);
		put_text(f, v->sound);
		fputc('\t', f);
		put_text(f, v->subs);
		fputc('\n', f);
	}
	if (ferror(f)) {
		atomic_abort(f, file);
		return false;
	}
	return atomic_commit(f, file);
}

bool mi_videos_load(const char *file, mi_videos *out)
{
	char *at, *end, *line, *s, *w;
	long size = 0;
	int cap = 0;

	memset(out, 0, sizeof *out);
	if (!file || !(out->buf = read_all(file, &size))) return false;
	at = out->buf;
	end = out->buf + size;
	line = next_line(&at, end);
	if (!line || strcmp(line, MI_VIDEOS_MAGIC)) goto bad;
	while ((s = line = next_line(&at, end))) {
		mi_video *v;

		if (!(w = field(&s)) || strcmp(w, "video")) goto bad;
		if (out->n == cap) {
			int more = cap ? cap * 2 : 64;
			mi_video *bigger;

			if (more > MI_SONGS || !(bigger = realloc(out->videos, (size_t)more * sizeof *bigger))) goto bad;
			out->videos = bigger;
			cap = more;
		}
		v = &out->videos[out->n];
		memset(v, 0, sizeof *v);
		if (!(v->path = field(&s)) || !v->path[0] ||
		    !number(&s, (long long)1 << 62, &v->size) || !number(&s, (long long)1 << 62, &v->mtime) ||
		    !small(&s, MI_MS_MAX, &v->ms) || !small(&s, MI_SIDE_MAX, &v->w) || !small(&s, MI_SIDE_MAX, &v->h) ||
		    !small(&s, MI_FPS_MAX, &v->fps_milli) || !(v->codec = field(&s)) || !(v->sound = field(&s)) ||
		    !(v->subs = field(&s)) || s)
			goto bad;
		out->n++;
	}
	if (at != end) goto bad;
	if (!table(out->videos, sizeof *out->videos, out->n, &out->slot, &out->slots)) goto bad;
	return true;
bad:
	mi_videos_free(out);
	return false;
}

void mi_videos_free(mi_videos *ix)
{
	free(ix->videos);
	free(ix->slot);
	free(ix->buf);
	memset(ix, 0, sizeof *ix);
}

const mi_video *mi_video_find(const mi_videos *ix, const char *path)
{
	int i = ix ? look_up(ix->videos, sizeof *ix->videos, ix->slot, ix->slots, path) : -1;

	return i >= 0 ? &ix->videos[i] : NULL;
}

/* A track is "<stream><US>t or p<US>language<US>title<RS>", ASCII's own unit
 * and record separators, which are in no name */
static void put_plain(char *out, size_t n, const char *s)
{
	size_t k = 0;

	for (; *s && k + 1 < n; s++)
		if ((unsigned char)*s >= 0x20) out[k++] = *s;
	/* No half of a letter at the end */
	while (k && *s && ((unsigned char)*s & 0xc0) == 0x80 && ((unsigned char)out[k - 1] & 0x80)) {
		const bool lead = ((unsigned char)out[--k] & 0xc0) == 0xc0;

		if (lead) break;
	}
	out[k] = '\0';
}

bool mi_track_put(char *list, size_t n, const mi_track *t)
{
	const size_t have = strlen(list);
	char lang[sizeof t->lang], title[sizeof t->title];

	put_plain(lang, sizeof lang, t->lang);
	put_plain(title, sizeof title, t->title);
	if (snprintf(list + have, n - have, "%d\x1f%c\x1f%s\x1f%s\x1e", t->stream, t->text ? 't' : 'p', lang, title) <
	    (int)(n - have))
		return true;
	list[have] = '\0';
	return false;
}

bool mi_track_at(const char *list, int i, mi_track *out)
{
	const char *end, *a, *b, *c;

	memset(out, 0, sizeof *out);
	while (list && (end = strchr(list, '\x1e'))) {
		if (i-- == 0) {
			if (!(a = memchr(list, '\x1f', (size_t)(end - list))) ||
			    !(b = memchr(a + 1, '\x1f', (size_t)(end - a - 1))) ||
			    !(c = memchr(b + 1, '\x1f', (size_t)(end - b - 1))))
				return false;
			out->stream = atoi(list);
			out->text = a[1] == 't';
			snprintf(out->lang, sizeof out->lang, "%.*s", (int)(c - b - 1), b + 1);
			snprintf(out->title, sizeof out->title, "%.*s", (int)(end - c - 1), c + 1);
			return true;
		}
		list = end + 1;
	}
	return false;
}
