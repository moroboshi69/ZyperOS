/* SPDX-License-Identifier: GPL-3.0-only */
/* See mp4lib.h. */
#include "mp4lib.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "atomic.h"
#include "i18n.h"
#include "macfiles.h"
#include "mp4ext.h"
#include "textadd.h"
#include "vidname.h"

/* The sound MP4 plays, by extension: src/mp4ext.h's list, the daemon's
 * index's too */
static const char *AUDIO[] = { MP4_AUDIO_EXTS, NULL };

/* And the videos, from the same list */
static const char *VIDEO[] = { MP4_VIDEO_EXTS, NULL };

static bool ext_in(const char *name, const char *const *list)
{
	const char *dot = strrchr(name, '.');
	int i;

	if (!dot || card_hidden_name(name)) return false;
	for (i = 0; list[i]; i++)
		if (!strcasecmp(dot + 1, list[i])) return true;
	return false;
}

bool ml_is_audio(const char *name) { return ext_in(name, AUDIO); }
bool ml_is_video(const char *name) { return ext_in(name, VIDEO); }

/* Whether `s` joins its words with dots or underscores instead of spaces:
 * no space at all, two words or more, and one of them three letters or more,
 * so "Used.To.Be" is words and "R.E.M." is initials */
static bool scene_style(const char *s)
{
	int words = 0, long_words = 0, run = 0;

	if (strchr(s, ' ')) return false;
	for (; ; s++) {
		if (*s && *s != '.' && *s != '_') { run++; continue; }
		if (run) words++;
		if (run >= 3) long_words++;
		run = 0;
		if (!*s) break;
	}
	return words >= 2 && long_words >= 1;
}

/* Spaces for dots and underscores, then one space at a time and none at the
 * ends. True when it changed anything. */
static bool unscene(char *s)
{
	char *r, *w;

	if (!scene_style(s)) return false;
	for (r = s; *r; r++)
		if (*r == '.' || *r == '_') *r = ' ';
	for (r = w = s; *r; r++)
		if (*r != ' ' || (w > s && w[-1] != ' ')) *w++ = *r;
	while (w > s && w[-1] == ' ') w--;
	*w = '\0';
	return true;
}

void ml_clean_words(char *s)
{
	unscene(s);
}

/* A word that only says what format or bitrate a download was */
static bool format_word(const char *w, size_t n)
{
	static const char *const WORDS[] = {
		"mp3", "flac", "aac", "m4a", "ogg", "opus", "wav", "web", "webrip",
		"cd", "cdrip", "vinyl", "kbps", "320kbps", "256kbps", "192kbps",
		"128kbps", "v0", "v2", "16bit", "24bit", "44khz", "48khz", NULL
	};
	int i;

	for (i = 0; WORDS[i]; i++)
		if (strlen(WORDS[i]) == n && !strncasecmp(w, WORDS[i], n)) return true;
	return false;
}

void ml_clean_album(char *s, const char *artist)
{
	char out[128], clean_artist[128];
	const char *p, *word;
	size_t o = 0, al;
	bool first = true;

	if (!unscene(s)) return;
	/* Its artist in front, when that leaves a name behind */
	snprintf(clean_artist, sizeof clean_artist, "%s", artist ? artist : "");
	unscene(clean_artist);
	al = strlen(clean_artist);
	p = s;
	if (al && !strncasecmp(p, clean_artist, al) && !strncmp(p + al, " - ", 3) && p[al + 3])
		p += al + 3;
	/* Word by word, up to a release year, without the format words */
	while (*p) {
		size_t n;

		while (*p == ' ') p++;
		if (!*p) break;
		word = p;
		while (*p && *p != ' ') p++;
		n = (size_t)(p - word);
		if (!first && n == 4 && (word[0] == '1' || word[0] == '2') &&
		    isdigit((unsigned char)word[1]) && isdigit((unsigned char)word[2]) &&
		    isdigit((unsigned char)word[3]) &&
		    (!strncmp(word, "19", 2) || !strncmp(word, "20", 2)))
			break;
		first = false;
		if (format_word(word, n)) continue;
		if (o && o + 1 < sizeof out) out[o++] = ' ';
		if (o + n >= sizeof out) n = sizeof out - o - 1;
		memcpy(out + o, word, n);
		o += n;
	}
	out[o] = '\0';
	/* A trailing lone dash, left where "Artist - " was the whole of it */
	while (o > 0 && (out[o - 1] == '-' || out[o - 1] == ' ')) out[--o] = '\0';
	if (o) snprintf(s, 128, "%s", out);
}

/* A name rather than a number: "1.5.mp3" is not track 1 of something */
static bool has_letter(const char *s)
{
	for (; *s; s++)
		if (isalpha((unsigned char)*s)) return true;
	return false;
}

bool ml_tidy_file(const char *name, char *out, size_t n)
{
	const char *dot = strrchr(name, '.'), *p = name, *q;
	char stem[256], num[8] = "";
	size_t len;
	bool dotted = false;    /* the number joined on by dots or underscores alone */

	if (!dot || dot == name) return false;
	/* The track number, up to three digits, and whatever joined it on */
	while (isdigit((unsigned char)*p)) p++;
	q = p;
	while (*q == ' ' || *q == '-' || *q == '.' || *q == '_') q++;
	if (p > name && p - name <= 3 && q > p && q < dot) {
		snprintf(num, sizeof num, "%.*s ", (int)(p - name), name);
		dotted = strspn(p, "._") == (size_t)(q - p);
		p = q;
	} else {
		p = name;
	}
	len = (size_t)(dot - p);
	if (len >= sizeof stem) return false;
	memcpy(stem, p, len);
	stem[len] = '\0';
	/* A title of one word has nothing to unscene, but "03..Toes" is the same
	 * download as "01..American.Music" and loses its dots the same way */
	if (!unscene(stem) && !(dotted && has_letter(stem))) return false;
	if (!stem[0]) return false;
	if ((size_t)snprintf(out, n, "%s%s%s", num, stem, dot) >= n) return false;
	return strcmp(out, name) != 0;
}

bool ml_tidy_folder(const char *name, const char *artist, char *out, size_t n)
{
	char s[128];

	if (strlen(name) >= sizeof s) return false;
	snprintf(s, sizeof s, "%s", name);
	ml_clean_album(s, artist);
	if (!s[0] || !strcmp(s, name)) return false;
	return (size_t)snprintf(out, n, "%s", s) < n;
}

void ml_track_name(const char *file, char *out, int n)
{
	const char *p = file, *dot = strrchr(file, '.');
	int len;

	/* "03 ", "03 - ", "03. ", "3-" - a number and its punctuation, but only
	 * when a name follows: a track CALLED "1979" keeps its name. */
	while (isdigit((unsigned char)*p)) p++;
	if (p > file && p - file <= 3) {
		const char *q = p;

		while (*q == ' ' || *q == '-' || *q == '.' || *q == '_') q++;
		if (q > p && *q && q != dot) p = q; else p = file;
	} else {
		p = file;
	}
	len = dot && dot > p ? (int)(dot - p) : (int)strlen(p);
	if (len >= n) len = n - 1;
	memcpy(out, p, (size_t)len);
	out[len] = '\0';
	ml_clean_words(out);
}

/* How much of a path is its folder: "A/B/c.mp3" is 3, "c.mp3" is 0. */
static size_t dir_len(const char *path)
{
	const char *s = strrchr(path, '/');

	return s ? (size_t)(s - path) : 0;
}

/* ...and how much of its first track's path is album `al`'s own folder */
static size_t album_dir(const ml_lib *l, int al)
{
	const ml_album *b = &l->albums[al];

	return b->kind == ML_VIDEOS ? (size_t)b->dir : dir_len(l->tracks[b->first].path);
}

int ml_album_of(const ml_lib *l, const char *track)
{
	size_t n;
	int i;

	if (!track || !track[0]) return -1;
	n = dir_len(track);
	for (i = 0; i < l->nalbums; i++) {
		const char *p;

		if (l->albums[i].n <= 0) continue;
		if (l->albums[i].kind == ML_VIDEOS) {
			const ml_album *al = &l->albums[i];
			int k;

			for (k = 0; k < al->n; k++)
				if (!strcmp(l->tracks[al->first + k].path, track)) return i;
			continue;
		}
		p = l->tracks[l->albums[i].first].path;
		/* The same length first: "Pixies/Doolittle" is a prefix of
		 * "Pixies/Doolittle (Deluxe)", and they are two albums. */
		if (dir_len(p) == n && !strncmp(p, track, n)) return i;
	}
	return -1;
}

void ml_file_cover_base(const char *root, const char *path, char *out, size_t n)
{
	size_t d = dir_len(path);
	const char *f = path + (d ? d + 1 : 0), *dot = strrchr(f, '.');

	snprintf(out, n, "%s/%.*s%s.media/%.*s", root, (int)d, path, d ? "/" : "",
	         (int)(dot ? dot - f : (long)strlen(f)), f);
}

void ml_cover_base(const char *root, const ml_lib *l, int al, char *out, size_t n)
{
	const char *p;
	size_t d, cut;

	out[0] = '\0';
	if (al < 0 || al >= l->nalbums || l->albums[al].n <= 0) return;
	p = l->tracks[l->albums[al].first].path;
	d = album_dir(l, al);                   /* "Radiohead/The Bends" */
	if (l->albums[al].kind == ML_VIDEOS && !l->albums[al].own) {
		/* Videos/Film.mp4 keeps its in Videos/.media/Film: the .media
		 * beside the file, named after it without its extension. A show
		 * among others by its name, which its files' had in them. */
		if (l->albums[al].show)
			snprintf(out, n, "%s/%.*s%s.media/%s", root, (int)d, p, d ? "/" : "",
			         l->albums[al].name);
		else
			ml_file_cover_base(root, p, out, n);
		return;
	}
	for (cut = d; cut > 0 && p[cut - 1] != '/'; cut--) { }
	/* p[0..cut) is the parent with its slash, p[cut..d) the album's name. */
	snprintf(out, n, "%s/%.*s.media/%.*s", root, (int)cut, p,
	         (int)(d - cut), p + cut);
}

/* ---- a small growable list of names, sorted ------------------------------- */

typedef struct { char **v; int n, cap; } names;

static void names_add(names *l, const char *s)
{
	if (l->n == l->cap) {
		int cap = l->cap ? l->cap * 2 : 32;
		char **v = realloc(l->v, sizeof *v * (size_t)cap);

		if (!v) return;
		l->v = v;
		l->cap = cap;
	}
	l->v[l->n] = strdup(s);
	if (l->v[l->n]) l->n++;
}

static int cmp_name(const void *a, const void *b)
{
	return strcasecmp(*(char *const *)a, *(char *const *)b);
}

/* Videos': a number in a name as a number */
static int cmp_number(const void *a, const void *b)
{
	return vn_cmp(*(char *const *)a, *(char *const *)b);
}

static void names_free(names *l)
{
	int i;

	for (i = 0; i < l->n; i++) free(l->v[i]);
	free(l->v);
	memset(l, 0, sizeof *l);
}

/* The subfolders and the audio files in `dir` - the video files with
 * `videos` - each sorted. Dot entries are skipped: macOS leaves AppleDouble
 * files beside every copied track, and they carry the track's own extension. */
static void list_dir(const char *dir, names *dirs, names *files, bool videos)
{
	DIR *d = opendir(dir);
	struct dirent *e;

	if (!d) return;
	while ((e = readdir(d))) {
		char full[LIB_PATH * 2];
		struct stat st;
		bool is_dir;

		if (card_hidden_name(e->d_name)) continue;
		if (snprintf(full, sizeof full, "%s/%s", dir, e->d_name) >= (int)sizeof full) continue;
		/* What the folder's own listing says an entry is, where it says: a
		 * card's file system does. Every entry was asked after one by one
		 * before (stat), which is one more read of the card for each song,
		 * at every start, on the thread that draws: ten thousand songs were
		 * most of a second before the first frame. A link, and an entry
		 * the listing does not name the kind of, is still asked after. */
		if (e->d_type == DT_DIR) {
			is_dir = true;
		} else if (e->d_type == DT_REG) {
			is_dir = false;
		} else if (e->d_type == DT_LNK || e->d_type == DT_UNKNOWN) {
			if (stat(full, &st) != 0) continue;
			is_dir = S_ISDIR(st.st_mode);
		} else {
			continue;                   /* a pipe, a device: no folder and no song */
		}
		if (is_dir) { if (dirs) names_add(dirs, e->d_name); }
		else if (files && (videos ? ml_is_video(e->d_name) : ml_is_audio(e->d_name)))
			names_add(files, e->d_name);
	}
	closedir(d);
	if (dirs)  qsort(dirs->v, (size_t)dirs->n, sizeof *dirs->v, videos ? cmp_number : cmp_name);
	if (files) qsort(files->v, (size_t)files->n, sizeof *files->v, videos ? cmp_number : cmp_name);
}

/* ---- the library ---------------------------------------------------------- */

static bool grow(void **v, int n, int *cap, size_t sz)
{
	void *p;
	int c;

	if (n < *cap) return true;
	c = *cap ? *cap * 2 : 64;
	p = realloc(*v, sz * (size_t)c);
	if (!p) return false;
	*v = p;
	*cap = c;
	return true;
}

/* One album: `rel` is its folder relative to the root. */
static void add_album(ml_lib *l, int *acap, int *tcap, ml_kind kind,
                      const char *rel, const char *name, const names *files)
{
	ml_album *al;
	int i;

	if (files->n == 0) return;
	if (!grow((void **)&l->albums, l->nalbums, acap, sizeof *l->albums)) return;
	al = &l->albums[l->nalbums++];
	memset(al, 0, sizeof *al);
	snprintf(al->name, sizeof al->name, "%s", name);
	al->kind = kind;
	al->book = kind == ML_BOOKS;
	al->first = l->ntracks;
	for (i = 0; i < files->n; i++) {
		ml_track *t;

		if (!grow((void **)&l->tracks, l->ntracks, tcap, sizeof *l->tracks)) break;
		t = &l->tracks[l->ntracks];
		if (snprintf(t->path, sizeof t->path, "%s/%s", rel, files->v[i])
		    >= (int)sizeof t->path)
			continue;
		ml_track_name(files->v[i], t->name, sizeof t->name);
		t->season = t->episode = -1;
		t->titled = true;
		l->ntracks++;
		al->n++;
	}
}

/* How far each array has grown, across the folders one library is read from. */
typedef struct { int a, t, r; } caps;

/* `root` into `out`, after whatever is there already. Paths are `prefix/` and
 * then relative to `root`, or relative to it when `prefix` is empty. */
static bool scan_into(ml_lib *out, caps *c, const char *root, const char *prefix,
                      ml_kind kind)
{
	names top = { 0 };
	bool book = kind == ML_BOOKS;
	int i;
	struct stat st;

	if (stat(root, &st) != 0 || !S_ISDIR(st.st_mode)) return false;

	list_dir(root, &top, NULL, false);
	for (i = 0; i < top.n; i++) {
		char dir[LIB_PATH * 2];
		names sub = { 0 }, files = { 0 };
		ml_artist *ar;
		int j, before = out->nalbums;

		char top_rel[LIB_PATH];

		snprintf(dir, sizeof dir, "%s/%s", root, top.v[i]);
		list_dir(dir, &sub, &files, false);
		if (prefix[0]) snprintf(top_rel, sizeof top_rel, "%s/%s", prefix, top.v[i]);
		else           snprintf(top_rel, sizeof top_rel, "%s", top.v[i]);

		/* Music/<name>/<tracks>: its own artist, one album of the same name. */
		add_album(out, &c->a, &c->t, kind, top_rel, top.v[i], &files);
		if (!book && out->nalbums > before && !strcmp(top.v[i], ML_SINGLES))
			out->albums[before].singles = true;
		for (j = 0; j < sub.n; j++) {
			char adir[LIB_PATH * 2], rel[LIB_PATH];
			names tracks = { 0 };

			snprintf(adir, sizeof adir, "%s/%s", dir, sub.v[j]);
			snprintf(rel, sizeof rel, "%s/%s", top_rel, sub.v[j]);
			list_dir(adir, NULL, &tracks, false);
			add_album(out, &c->a, &c->t, kind, rel, sub.v[j], &tracks);
			names_free(&tracks);
		}
		names_free(&sub);
		names_free(&files);

		if (out->nalbums == before) continue;          /* nothing to play */
		if (!grow((void **)&out->artists, out->nartists, &c->r, sizeof *out->artists))
			break;
		ar = &out->artists[out->nartists++];
		snprintf(ar->name, sizeof ar->name, "%s", top.v[i]);
		/* The shelf's names, the folders' untouched: an album's loses its
		 * artist in front, which only the folder's own name still has */
		for (j = before; j < out->nalbums; j++)
			if (strcmp(out->albums[j].name, top.v[i]))
				ml_clean_album(out->albums[j].name, top.v[i]);
			else
				ml_clean_album(out->albums[j].name, NULL);
		ml_clean_words(ar->name);
		ar->first = before;
		ar->n = out->nalbums - before;
		ar->book = book;
		ar->kind = kind;
	}
	names_free(&top);
	return true;
}

/* ---- Videos ----------------------------------------------------------------- */

/* A folder of Videos with what is in it, read once. Folders with no video at
 * any depth are not here. `rel` is its path from the card. */
typedef struct vnode vnode;
struct vnode {
	ml_folder_type type;
	bool inherited_show; /* part of the parent show when named as a season */
	char *name, *rel;
	names files;
	names samples;           /* a release's samples of them, their paths from here */
	vnode **dirs;
	int ndirs;
};

static bool clip_folder(const char *name)
{
	return !strcasecmp(name, "Music Videos") || !strcasecmp(name, "Music Clips") ||
	       !strcasecmp(name, "MusicVideos") || !strcasecmp(name, "Videoclipes");
}

/* Apply overrides to the same folder tree on a cached or fresh scan.
 * A film or clip collection stays flat even in numbered subfolders. */
static void folder_types(vnode *n, const ml_folder_rule *rules, ml_folder_type inherited)
{
	n->type = inherited;
	n->inherited_show = inherited == ML_FOLDER_SHOW;
	if (n->type == ML_FOLDER_AUTO && clip_folder(n->name)) n->type = ML_FOLDER_CLIPS;
	for (const ml_folder_rule *r = rules; r; r = r->next)
		if (!strcmp(n->rel, r->rel)) {
			n->type = r->type;
			n->inherited_show = false;
			break;
		}
	for (int i = 0; i < n->ndirs; i++)
		folder_types(n->dirs[i], rules, n->type);
}

/* A season of a forced show still belongs to that show. A closer choice
 * starts a separate collection, even if that choice is also Shows. */
static bool joins_show(const vnode *n)
{
	return n->type == ML_FOLDER_AUTO || n->inherited_show;
}

static void vnode_free(vnode *n)
{
	int i;

	if (!n) return;
	for (i = 0; i < n->ndirs; i++) vnode_free(n->dirs[i]);
	free(n->dirs);
	names_free(&n->files);
	names_free(&n->samples);
	free(n->name);
	free(n->rel);
	free(n);
}

/* Whether file `at` of `n` is a release's sample of a video beside it: named
 * "sample" and nothing else, or as another file and "sample" after. A title
 * can end in the word too ("Free Sample"), and no other file has its name. */
static bool is_sample(const vnode *n, int at)
{
	const char *is = n->files.v[at];
	size_t k;
	int i;

	if (n->files.n < 2 || !vn_sample(is)) return false;
	k = strlen(is);
	if (strrchr(is, '.')) k = (size_t)(strrchr(is, '.') - is);
	if (k < sizeof "sample") return true;
	k -= sizeof "sample";                /* the word and what is before it */
	for (i = 0; i < n->files.n; i++)
		if (i != at && !strncasecmp(n->files.v[i], is, k) && !isalnum((unsigned char)n->files.v[i][k])) return true;
	return false;
}

static bool sample_folder(const char *name) { return !strcasecmp(name, "sample") || !strcasecmp(name, "samples"); }

/* The samples away from the videos, in `n` and under it. They are no episodes,
 * and count for nothing in what a folder is; but nothing that plays is left
 * out of the library for its name, so each is a film (samples_done). */
static void samples_apart(vnode *n)
{
	if (n->type == ML_FOLDER_CLIPS || n->type == ML_FOLDER_FILMS) {
		for (int i = 0; i < n->ndirs; i++) samples_apart(n->dirs[i]);
		return;
	}
	bool *is = calloc((size_t)n->files.n + 1, sizeof *is);
	int i, k, d;

	for (i = 0; is && i < n->files.n; i++) is[i] = is_sample(n, i);
	for (i = k = 0; is && i < n->files.n; i++) {
		if (is[i]) { names_add(&n->samples, n->files.v[i]); free(n->files.v[i]); }
		else n->files.v[k++] = n->files.v[i];
	}
	if (is) n->files.n = k;
	free(is);
	for (i = d = 0; i < n->ndirs; i++) {
		vnode *c = n->dirs[i];

		samples_apart(c);
		/* "Sample" beside a video: all in it are samples */
		if (joins_show(c) && n->files.n > 0 && sample_folder(c->name) && c->ndirs == 0) {
			for (k = 0; k < c->files.n + c->samples.n; k++) {
				char in[LIB_PATH];

				if (snprintf(in, sizeof in, "%s/%s", c->name, k < c->files.n ? c->files.v[k]
				             : c->samples.v[k - c->files.n]) < (int)sizeof in)
					names_add(&n->samples, in);
			}
			vnode_free(c);
			continue;
		}
		n->dirs[d++] = c;
	}
	n->ndirs = d;
}

static vnode *vnode_read(const char *card, const char *rel, const char *name)
{
	vnode *n = calloc(1, sizeof *n);
	char dir[LIB_PATH * 2], sub[LIB_PATH];
	names dirs = { 0 };
	int i;

	if (!n) return NULL;
	n->name = strdup(name);
	n->rel = strdup(rel);
	if (!n->name || !n->rel) { vnode_free(n); return NULL; }
	snprintf(dir, sizeof dir, "%s/%s", card, rel);
	list_dir(dir, &dirs, &n->files, true);
	n->dirs = calloc((size_t)dirs.n + 1, sizeof *n->dirs);
	for (i = 0; n->dirs && i < dirs.n; i++) {
		vnode *c;

		/* A path longer than a track's can be holds nothing that plays */
		if (snprintf(sub, sizeof sub, "%s/%s", rel, dirs.v[i]) >= (int)sizeof sub) continue;
		c = vnode_read(card, sub, dirs.v[i]);
		if (c && (c->files.n > 0 || c->ndirs > 0)) n->dirs[n->ndirs++] = c;
		else vnode_free(c);
	}
	names_free(&dirs);
	return n;
}

/* One video on its way to a show */
typedef struct { char path[LIB_PATH]; vn_episode v; } vfile;
typedef struct {
	char name[128];
	char said[VN_NAME];      /* ...as a folder or a file has it, with its year */
	int year;
	const vnode *home;       /* the folder it is all in, NULL among others */
	const vnode *in;         /* the folder that has it */
	vfile *f;
	int n, cap;
} vshow;

typedef struct { ml_lib *l; caps *c; } vscan;

/* `season`: what the folder says, for a file that says none */
static void show_file(vshow *s, const vnode *n, const char *file, int season, const vn_episode *folder)
{
	vfile *f;

	if (!grow((void **)&s->f, s->n, &s->cap, sizeof *s->f)) return;
	f = &s->f[s->n];
	if (snprintf(f->path, sizeof f->path, "%s/%s", n->rel, file) >= (int)sizeof f->path) return;
	vn_read(file, &f->v);
	/* A download with a folder for each episode says it there at least */
	if (folder && folder->how == VN_SURE && f->v.how != VN_SURE) f->v = *folder;
	if (f->v.season < 0) f->v.season = season;
	s->n++;
}

/* A nested folder with its own type is collected with the other non-episodes. */
static void show_tree(vshow *s, const vnode *n, int season)
{
	vn_episode here;
	int i, k;

	vn_read(n->name, &here);
	for (i = 0; i < n->files.n; i++)
		show_file(s, n, n->files.v[i], season, n->files.n == 1 ? &here : NULL);
	for (i = 0; i < n->ndirs; i++) {
		char who[VN_NAME];
		vn_folder is = vn_season(n->dirs[i]->name, &k, who);

		if (joins_show(n->dirs[i]))
			show_tree(s, n->dirs[i], is == VN_SEASON || is == VN_EXTRAS ? k : season);
	}
}

/* In the order they are watched: the seasons by number with Specials last, a
 * season's episodes by theirs, and after them the files with none, by name */
static int cmp_episode(const void *a, const void *b)
{
	const vfile *x = a, *y = b;
	int sx = x->v.season ? x->v.season : 100000, sy = y->v.season ? y->v.season : 100000;
	int ex = x->v.episode < 0 ? 100000 : x->v.episode, ey = y->v.episode < 0 ? 100000 : y->v.episode;

	if (sx != sy) return sx - sy;
	if (ex != ey) return ex - ey;
	return vn_cmp(x->path, y->path);
}

static ml_album *video_album(vscan *v, const char *name, int year)
{
	ml_album *al;

	if (!grow((void **)&v->l->albums, v->l->nalbums, &v->c->a, sizeof *v->l->albums)) return NULL;
	al = &v->l->albums[v->l->nalbums++];
	memset(al, 0, sizeof *al);
	snprintf(al->name, sizeof al->name, "%s", name);
	al->year = (short)year;
	al->kind = ML_VIDEOS;
	al->first = v->l->ntracks;
	return al;
}

static ml_track *video_track(vscan *v, ml_album *al, const char *path)
{
	ml_track *t;

	if (!grow((void **)&v->l->tracks, v->l->ntracks, &v->c->t, sizeof *v->l->tracks)) return NULL;
	t = &v->l->tracks[v->l->ntracks++];
	memset(t, 0, sizeof *t);
	snprintf(t->path, sizeof t->path, "%s", path);
	t->season = t->episode = -1;
	al->n++;
	return t;
}

/* A show to the library */
static void show_done(vscan *v, vshow *s)
{
	ml_album *al;
	int i, said = -1;
	bool one = true;

	if (s->n == 0) { free(s->f); return; }
	/* A file that says no season, in no season's folder: the only season
	 * the others say, the first when none does, and with several Specials */
	for (i = 0; i < s->n; i++) {
		int k = s->f[i].v.season;

		if (k < 0) continue;
		if (said >= 0 && k != said) one = false;
		said = k;
	}
	for (i = 0; i < s->n; i++)
		if (s->f[i].v.season < 0) s->f[i].v.season = said < 0 ? 1 : one ? said : 0;
	qsort(s->f, (size_t)s->n, sizeof *s->f, cmp_episode);
	if ((al = video_album(v, s->name, s->year))) {
		al->show = true;
		al->own = s->home != NULL;
		al->dir = (int)strlen(s->home ? s->home->rel : s->in->rel);
		for (i = 0; i < s->n; i++) {
			const vn_episode *e = &s->f[i].v;
			ml_track *t = video_track(v, al, s->f[i].path);

			if (!t) break;
			t->season = (short)e->season;
			t->episode = (short)e->episode;
			t->titled = e->title[0] != '\0';
			if (t->titled) snprintf(t->name, sizeof t->name, "%s", e->title);
			else if (e->episode >= 0) snprintf(t->name, sizeof t->name, "S%02dE%02d", e->season, e->episode);
			else ml_track_name(strrchr(s->f[i].path, '/') + 1, t->name, sizeof t->name);
		}
	}
	free(s->f);
}

/* A film: `file` in `n`, in a folder of its own with `own` */
static void film_done(vscan *v, const vnode *n, const char *file, bool own)
{
	char path[LIB_PATH], name[VN_NAME], folder[VN_NAME];
	int year, fyear;
	ml_album *al;
	ml_track *t;

	if (snprintf(path, sizeof path, "%s/%s", n->rel, file) >= (int)sizeof path) return;
	vn_film(file, name, &year);
	/* "Sintel (2010)/snt-1080.mkv": the folder that says a year was named
	 * by somebody, or by the release it came in, for the film */
	if (own) {
		vn_film(n->name, folder, &fyear);
		if (fyear) { snprintf(name, sizeof name, "%s", folder); year = fyear; }
	}
	if (!(al = video_album(v, name, year))) return;
	al->solo = true;
	al->own = own;
	al->dir = (int)strlen(n->rel);
	if (!(t = video_track(v, al, path))) { v->l->nalbums--; return; }
	snprintf(t->name, sizeof t->name, "%s", name);
	t->titled = true;
}

/* The common "01 Artist - Title" form. The original path remains the
 * key for playback, pictures and history. */
static void clip_names(const char *path, char *title, size_t tn, char *artist, size_t an)
{
	char name[LIB_PATH], *sep;
	const char *file = strrchr(path, '/');

	ml_track_name(file ? file + 1 : path, name, sizeof name);
	sep = strstr(name, " - ");
	if (sep && sep != name && sep[3]) {
		*sep = 0;
		if (artist) snprintf(artist, an, "%s", name);
		if (title) snprintf(title, tn, "%s", sep + 3);
	} else {
		if (title) snprintf(title, tn, "%s", name);
		if (artist) {
			const char *start = file;
			artist[0] = 0;
			while (start && start > path && start[-1] != '/') start--;
			if (start && start > path) {
				snprintf(name, sizeof name, "%.*s", (int)(file - start), start);
				if (!clip_folder(name)) snprintf(artist, an, "%s", name);
			}
		}
	}
}

void ml_clip_artist(const ml_track *t, char *out, size_t n)
{
	if (n) clip_names(t->path, NULL, 0, out, n);
}

static void clip_done(vscan *v, const vnode *n, const char *file)
{
	char path[LIB_PATH], title[VN_NAME];
	ml_album *al;
	ml_track *t;

	if (snprintf(path, sizeof path, "%s/%s", n->rel, file) >= (int)sizeof path) return;
	clip_names(path, title, sizeof title, NULL, 0);
	if (!(al = video_album(v, title, 0))) return;
	al->clip = true;
	al->dir = (int)strlen(n->rel);
	if (!(t = video_track(v, al, path))) { v->l->nalbums--; return; }
	snprintf(t->name, sizeof t->name, "%s", title);
	t->titled = true;
}

static void visit(vscan *v, const vnode *n);

/* The samples of `n`'s videos, and of what is under it with `deep`, each a
 * film by its own name; one that is only called "sample" by its folder's */
static void samples_done(vscan *v, const vnode *n, bool deep)
{
	int i;

	for (i = 0; i < n->samples.n; i++) {
		const char *file = strrchr(n->samples.v[i], '/') ? strrchr(n->samples.v[i], '/') + 1 : n->samples.v[i];
		const int had = v->l->nalbums;
		char name[VN_NAME], folder[VN_NAME], bare[VN_NAME];
		int year;

		film_done(v, n, n->samples.v[i], false);
		if (v->l->nalbums == had) continue;
		vn_film(file, name, &year);
		if (sample_folder(name)) {
			ml_album *al = &v->l->albums[had];

			vn_film(n->name, folder, &year);
			snprintf(bare, sizeof bare, "%.*s Sample", (int)sizeof bare - 8, folder);
			snprintf(al->name, sizeof al->name, "%s", bare);
			snprintf(v->l->tracks[al->first].name, sizeof v->l->tracks[0].name, "%s", bare);
		}
	}
	for (i = 0; deep && i < n->ndirs; i++) {
		if (!joins_show(n->dirs[i])) visit(v, n->dirs[i]);
		else samples_done(v, n->dirs[i], true);
	}
}

/* The show called `name` among `s`, made when there is none yet. Of two shows
 * of one name, a name that says no year is neither's (vn_same). */
static vshow *show_named(vshow **s, int *n, int *cap, const char *name, const vnode *in)
{
	char title[VN_NAME];
	int i, year, like = -1, likes = 0;

	vn_film(name, title, &year);
	for (i = 0; i < *n; i++) {
		if (!vn_same((*s)[i].said, name)) continue;
		if ((*s)[i].year == year) return &(*s)[i];
		like = i;
		likes++;
	}
	if (likes == 1) {
		if (!(*s)[like].year) {
			(*s)[like].year = year;
			snprintf((*s)[like].said, sizeof (*s)[like].said, "%s", name);
		}
		return &(*s)[like];
	}
	if (!grow((void **)s, *n, cap, sizeof **s)) return NULL;
	memset(&(*s)[*n], 0, sizeof **s);
	vn_film(name, (*s)[*n].name, &(*s)[*n].year);
	snprintf((*s)[*n].said, sizeof (*s)[*n].said, "%s", name);
	(*s)[*n].in = in;
	return &(*s)[(*n)++];
}

/* One name begins with the other: "Night Ferry" and "Night Ferry US"; not one
 * name with two years */
static bool akin(const char *a, const char *b)
{
	char x[VN_NAME], y[VN_NAME];
	int xy, yy;
	size_t n;

	vn_film(a, x, &xy);
	vn_film(b, y, &yy);
	if (xy && yy && xy != yy) return false;
	n = strlen(x) < strlen(y) ? strlen(x) : strlen(y);
	return n > 0 && (vn_same(x, y) || !strncasecmp(x, y, n));
}

static int cmp_album_name(const void *a, const void *b)
{
	const ml_album *x = a, *y = b;
	int c = vn_cmp(x->name, y->name);

	return c ? c : x->first - y->first;
}

/* An artist over the albums added since `before`: the folder they are in, or
 * the one of them where it is alone. Films loose in Videos are by nobody in
 * particular: NULL. */
static void video_artist(vscan *v, int before, const char *name)
{
	ml_artist *ar;
	int n = v->l->nalbums - before;

	if (n <= 0 || !grow((void **)&v->l->artists, v->l->nartists, &v->c->r, sizeof *v->l->artists)) return;
	qsort(&v->l->albums[before], (size_t)n, sizeof *v->l->albums, cmp_album_name);
	ar = &v->l->artists[v->l->nartists++];
	memset(ar, 0, sizeof *ar);
	if (name) snprintf(ar->name, sizeof ar->name, "%s", n == 1 ? v->l->albums[before].name : name);
	ar->first = before;
	ar->n = n;
	ar->kind = ML_VIDEOS;
}

/* The folder is one show's: with its season folders, or all by itself */
static void visit_show(vscan *v, const vnode *n)
{
	vshow s = { 0 };
	char who[VN_NAME], own[VN_NAME];
	int i, k;

	snprintf(own, sizeof own, "%.*s", (int)sizeof own - 1, n->name);
	s.home = s.in = n;
	if (vn_season(n->name, &k, who) != VN_SEASON) k = -1;
	else if (who[0]) snprintf(own, sizeof own, "%s", who);
	vn_film(who[0] && k >= 0 ? own : n->name, s.name, &s.year);
	for (i = 0; i < n->files.n; i++) show_file(&s, n, n->files.v[i], k, NULL);
	for (i = 0; i < n->ndirs; i++) {
		vn_folder is = vn_season(n->dirs[i]->name, &k, who);

		if (!joins_show(n->dirs[i]) || is == VN_NO_SEASON || (is == VN_SEASON && who[0] && !akin(who, own)))
			visit(v, n->dirs[i]);
		else { show_tree(&s, n->dirs[i], k); samples_done(v, n->dirs[i], true); }
	}
	show_done(v, &s);
	samples_done(v, n, false);
}

/* What a folder that is no show holds: the shows of season folders and of
 * episodes that say whose they are, each other folder by itself, and films.
 * At the top (`artists`) each is an artist of its own, in the order of their
 * names, and the films left over are by nobody. */
static void visit_mixed(vscan *v, const vnode *n, bool artists)
{
	vshow *s = NULL;
	int ns = 0, cap = 0, i, k, before;
	names films = { 0 };
	bool *gone = calloc((size_t)n->ndirs + 1, sizeof *gone), *kept = calloc((size_t)n->ndirs + 1, sizeof *kept);

	for (i = 0; gone && kept && i < n->ndirs; i++) {
		const vnode *d = n->dirs[i];
		char who[VN_NAME];
		vn_episode e;
		vshow *to;
		int had = ns;

		if (d->type != ML_FOLDER_AUTO) continue;

		if (vn_season(d->name, &k, who) != VN_SEASON || !who[0]) {
			vn_read(d->name, &e);
			if (e.how != VN_SURE || !e.show[0]) continue;
			snprintf(who, sizeof who, "%s", e.show);
			k = e.season;
		}
		if (!(to = show_named(&s, &ns, &cap, who, n))) continue;
		/* All in this one folder, until another comes */
		to->home = ns > had ? d : NULL;
		show_tree(to, d, k);
		gone[i] = kept[i] = true;
	}
	for (i = 0; i < n->files.n; i++) {
		vn_episode e;
		vshow *to;

		vn_read(n->files.v[i], &e);
		if (e.how != VN_SURE || !e.show[0] || !(to = show_named(&s, &ns, &cap, e.show, n))) {
			names_add(&films, n->files.v[i]);
			continue;
		}
		to->home = NULL;
		show_file(to, n, n->files.v[i], -1, NULL);
	}
	/* Shows and folders in one order, by name */
	for (;;) {
		int bs = -1, bd = -1;

		for (i = 0; i < ns; i++) if (s[i].in && (bs < 0 || vn_cmp(s[i].name, s[bs].name) < 0)) bs = i;
		for (i = 0; gone && i < n->ndirs; i++) if (!gone[i]) { bd = i; break; }
		if (bs < 0 && bd < 0) break;
		before = v->l->nalbums;
		if (bd < 0 || (bs >= 0 && vn_cmp(s[bs].name, n->dirs[bd]->name) < 0)) {
			show_done(v, &s[bs]);
			s[bs].in = NULL;
			if (artists) video_artist(v, before, s[bs].name);
		} else {
			visit(v, n->dirs[bd]);
			gone[bd] = true;
			if (artists) {
				char name[128];

				snprintf(name, sizeof name, "%s", n->dirs[bd]->name);
				ml_clean_words(name);
				video_artist(v, before, name);
			}
		}
	}
	before = v->l->nalbums;
	for (i = 0; i < films.n; i++)
		film_done(v, n, films.v[i], !artists && n->files.n == 1);
	for (i = 0; kept && i < n->ndirs; i++) if (kept[i]) samples_done(v, n->dirs[i], true);
	samples_done(v, n, false);
	if (artists) video_artist(v, before, NULL);
	names_free(&films);
	free(s);
	free(gone);
	free(kept);
}

static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

/* Whether numbers are a season's: they begin at its beginning with few left
 * out, or follow each other as nothing but episodes do, four or more of them
 * or in the thousands. Two or three that follow each other further on are a
 * film's as often ("Ocean's 11", 12 and 13). `zero`: written "03". */
static bool run_of(int *v, int n, bool zero)
{
	int i, k = 0;

	qsort(v, (size_t)n, sizeof *v, cmp_int);
	for (i = 0; i < n; i++) if (!k || v[i] != v[k - 1]) v[k++] = v[i];
	if (k < 2) return false;
	if (zero) return true;
	if (v[0] <= 1) return v[k - 1] <= 2 * k + 1;
	return (k >= 4 || v[0] >= 1000) && v[k - 1] - v[0] < 2 * k;
}

/* Whether the files of `n` that have no more than a number are episodes: more
 * than half of them, by the word ("Episode 3") or a season's numbers in one
 * place, first in the name or after the same words. When it is not sure, they
 * are films, each in the list by its name. */
static bool are_numbered(const vnode *n)
{
	const int all = n->files.n;
	vn_episode *e = calloc((size_t)all + 1, sizeof *e);
	int *v = calloc((size_t)all + 1, sizeof *v);
	int i, k, words = 0;
	bool is = false;

	for (i = 0; e && v && i < all; i++) {
		vn_read(n->files.v[i], &e[i]);
		words += e[i].how == VN_WORD || e[i].how == VN_SURE;
	}
	is = all >= 2 && words * 2 > all;
	for (i = 0; e && v && !is && i < all; i++) {
		int had = 0;
		bool zero = false;

		if (e[i].how != VN_NUMBER) continue;
		for (k = 0; k < all; k++) {
			if (e[k].how != VN_NUMBER || (e[k].show[0] != '\0') != (e[i].show[0] != '\0') ||
			    (e[i].show[0] && !vn_same(e[k].show, e[i].show)))
				continue;
			zero = zero || e[k].zero;
			v[had++] = e[k].episode;
		}
		is = had * 2 > all && run_of(v, had, zero);
	}
	free(e);
	free(v);
	return is;
}

static bool any_sure(const vnode *n)
{
	vn_episode e;
	int i;

	for (i = 0; i < n->files.n; i++) {
		vn_read(n->files.v[i], &e);
		if (e.how == VN_SURE) return true;
	}
	return false;
}

/* Whether a folder is one show's: it has season folders, or its files have
 * episodes' numbers. One file that says S01E03 is enough; a number alone is
 * a film's as often ("12 Angry Men"), so are_numbered looks at them together.
 * A folder where the episodes are of several shows, or are a few among films,
 * is not one. A folder named by a number alone is a season ("2") when it has
 * episodes itself; else it can be a film's ("9"), and is a season's only where
 * the numbers are a season's and nothing else is beside them. */
static bool is_show(const vnode *n)
{
	int i, k, sure = 0, bare = 0, others = 0, year = 0, seasons = 0;
	char who[VN_NAME], first[VN_NAME] = "", self[VN_NAME];
	bool many = false, numbered;
	int *nums;

	if (vn_season(n->name, &k, self) == VN_SEASON) return true;
	if (!(nums = calloc((size_t)n->ndirs + 1, sizeof *nums))) return false;
	for (i = 0; i < n->ndirs; i++) {
		vn_folder is = vn_season(n->dirs[i]->name, &k, who);

		if (n->dirs[i]->type != ML_FOLDER_AUTO) continue;
		if (is == VN_SEASON && (!who[0] || akin(who, n->name))) {
			char title[VN_NAME];
			int y;

			/* Two shows of one name, each with its year */
			vn_film(who, title, &y);
			if (y && year && y != year) many = true;
			if (y) year = y;
			seasons++;
		} else if (is == VN_SEASON_BARE && (are_numbered(n->dirs[i]) || any_sure(n->dirs[i]))) {
			seasons++;
		} else if (is == VN_SEASON_BARE) {
			nums[bare++] = k;
		} else if (is != VN_EXTRAS) {
			others++;
		}
	}
	/* The one season there is so far, or the first few */
	if (bare && !others && !seasons) {
		if (bare > 1 ? run_of(nums, bare, false) : nums[0] == 1) seasons++;
	}
	free(nums);
	if (many) return false;
	if (seasons) return true;
	for (i = 0; i < n->files.n; i++) {
		vn_episode e;

		vn_read(n->files.v[i], &e);
		if (e.how != VN_SURE) continue;
		sure++;
		if (!e.show[0] || akin(e.show, n->name)) continue;
		if (!first[0]) snprintf(first, sizeof first, "%s", e.show);
		else if (!akin(first, e.show)) many = true;
	}
	if (many) return false;
	numbered = are_numbered(n);
	if (bare && !others && (sure || numbered)) return true;
	return sure ? sure * 2 >= n->files.n : numbered;
}

/* Album `al`'s name with its year, and the shelf's row that is it alone */
static void with_year(ml_lib *l, int al)
{
	ml_album *a = &l->albums[al];
	const size_t n = strlen(a->name);
	int i;

	if (n + 8 > sizeof a->name) return;
	snprintf(a->name + n, sizeof a->name - n, " (%d)", a->year);
	for (i = 0; i < l->nartists; i++)
		if (l->artists[i].kind == ML_VIDEOS && l->artists[i].first == al && l->artists[i].n == 1)
			snprintf(l->artists[i].name, sizeof l->artists[i].name, "%s", a->name);
}

/* Shows of one name have their years after it, so each is told from the other */
static void shows_apart(ml_lib *l)
{
	int i, k;

	for (i = 0; i < l->nalbums; i++) {
		ml_album *a = &l->albums[i];
		char was[sizeof a->name];
		bool two = false;

		if (a->kind != ML_VIDEOS || !a->show) continue;
		snprintf(was, sizeof was, "%s", a->name);
		for (k = i + 1; k < l->nalbums; k++) {
			ml_album *b = &l->albums[k];

			if (b->kind != ML_VIDEOS || !b->show || strcmp(b->name, was) || b->year == a->year) continue;
			two = true;
			if (b->year) with_year(l, k);
		}
		if (two && a->year) with_year(l, i);
	}
}

static void visit(vscan *v, const vnode *n)
{
	if (n->type == ML_FOLDER_CLIPS || n->type == ML_FOLDER_FILMS) {
		for (int i = 0; i < n->files.n; i++) {
			if (n->type == ML_FOLDER_CLIPS) clip_done(v, n, n->files.v[i]);
			else film_done(v, n, n->files.v[i], n->files.n == 1);
		}
		for (int i = 0; i < n->ndirs; i++) visit(v, n->dirs[i]);
	} else if (n->type == ML_FOLDER_SHOW || is_show(n)) visit_show(v, n);
	else visit_mixed(v, n, false);
}

/* ---- the videos as a list -------------------------------------------------- */

#define VIDEOS "Videos"
#define VIDEOS_MAGIC "ZyperOS videos 1"
/* More than any card's: a file that says so is damaged */
#define VIDEOS_MOST (64u << 20)

void ml_videos_free(ml_videos *v)
{
	free(v->text);
	memset(v, 0, sizeof *v);
}

static void videos_add(ml_videos *v, const char *rel, const char *file)
{
	size_t need = strlen(rel) + strlen(file) + 2;

	if (need > LIB_PATH) return;
	if (v->len + need > v->cap) {
		size_t cap = (v->cap ? v->cap * 2 : 4096) + need;
		char *t = realloc(v->text, cap);

		if (!t) return;
		v->text = t;
		v->cap = cap;
	}
	text_addf(v->text, v->cap, &v->len, "%s/%s", rel, file);
	v->len++;	/* its 0 */
	v->n++;
}

/* A folder's files, then its folders': videos_tree reads it back so */
static void videos_flat(ml_videos *v, const vnode *n)
{
	int i;

	for (i = 0; i < n->files.n; i++) videos_add(v, n->rel, n->files.v[i]);
	for (i = 0; i < n->ndirs; i++) videos_flat(v, n->dirs[i]);
}

void ml_videos_read(const char *card, ml_videos *out)
{
	char dir[LIB_PATH * 2];
	struct stat st;
	vnode *top;

	memset(out, 0, sizeof *out);
	snprintf(dir, sizeof dir, "%s/" VIDEOS, card);
	if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) return;
	out->folder = true;
	if ((top = vnode_read(card, VIDEOS, VIDEOS))) videos_flat(out, top);
	vnode_free(top);
}

bool ml_videos_same(const ml_videos *a, const ml_videos *b)
{
	return a->folder == b->folder && a->len == b->len && (!a->len || !memcmp(a->text, b->text, a->len));
}

bool ml_videos_copy(const ml_videos *from, ml_videos *to)
{
	*to = *from;
	to->text = NULL;
	to->cap = from->len;
	if (!from->len) return true;
	if (!(to->text = malloc(from->len))) { memset(to, 0, sizeof *to); return false; }
	memcpy(to->text, from->text, from->len);
	return true;
}

bool ml_videos_save(const char *path, const ml_videos *v)
{
	FILE *f = atomic_open(path, 0644);

	if (!f) return false;
	fprintf(f, VIDEOS_MAGIC "\t%d\t%d\t%zu\n", v->folder, v->n, v->len);
	if (v->len) fwrite(v->text, 1, v->len, f);
	if (ferror(f)) { atomic_abort(f, path); return false; }
	return atomic_commit(f, path);
}

/* Every path of it one in Videos/, and as many as it says */
static bool videos_whole(const ml_videos *v)
{
	size_t at = 0;
	int n = 0;

	if (v->len && v->text[v->len - 1]) return false;
	for (; at < v->len; at += strlen(v->text + at) + 1, n++)
		if (strncmp(v->text + at, VIDEOS "/", sizeof VIDEOS) || strlen(v->text + at) >= LIB_PATH) return false;
	return n == v->n;
}

bool ml_videos_load(const char *path, ml_videos *out)
{
	FILE *f = fopen(path, "r");
	char line[96];
	int folder, end = 0;
	bool ok;

	memset(out, 0, sizeof *out);
	if (!f) return false;
	ok = fgets(line, sizeof line, f) &&
	     sscanf(line, VIDEOS_MAGIC "\t%d\t%d\t%zu%n", &folder, &out->n, &out->len, &end) == 3 && line[end] == '\n' &&
	     out->n >= 0 && out->len <= VIDEOS_MOST;
	if (ok && out->len) {
		out->cap = out->len;
		ok = (out->text = malloc(out->len)) && fread(out->text, 1, out->len, f) == out->len;
	}
	ok = ok && fgetc(f) == EOF && !ferror(f) && videos_whole(out);
	fclose(f);
	if (!ok) ml_videos_free(out);
	else out->folder = folder;
	return ok;
}

static vnode *vnode_new(const char *rel, size_t rlen, const char *name, size_t nlen)
{
	vnode *n = calloc(1, sizeof *n);

	if (!n) return NULL;
	n->rel = strndup(rel, rlen);
	n->name = strndup(name, nlen);
	if (n->rel && n->name) return n;
	vnode_free(n);
	return NULL;
}

/* The folders a list came from. In its order what a folder has is together,
 * so the one a path goes on in is always the last. */
static vnode *videos_tree(const ml_videos *v)
{
	vnode *top = vnode_new(VIDEOS, sizeof VIDEOS - 1, VIDEOS, sizeof VIDEOS - 1);
	size_t at;

	for (at = 0; top && at < v->len; at += strlen(v->text + at) + 1) {
		const char *p = v->text + at, *s = p + sizeof VIDEOS, *e;
		vnode *n = top;

		for (; n && (e = strchr(s, '/')); s = e + 1) {
			vnode *last = n->ndirs ? n->dirs[n->ndirs - 1] : NULL;

			if (!last || strncmp(last->name, s, (size_t)(e - s)) || last->name[e - s]) {
				vnode **d = realloc(n->dirs, (size_t)(n->ndirs + 1) * sizeof *d);

				if (d) n->dirs = d;
				last = d ? vnode_new(p, (size_t)(e - p), s, (size_t)(e - s)) : NULL;
				if (last) n->dirs[n->ndirs++] = last;
			}
			n = last;
		}
		if (n) names_add(&n->files, s);
	}
	return top;
}

static void scan_videos(ml_lib *out, caps *c, const ml_videos *list, const ml_folder_rule *rules)
{
	vscan v = { out, c };
	vnode *top = videos_tree(list);

	if (top) { folder_types(top, rules, ML_FOLDER_AUTO); samples_apart(top); }
	if (top) visit_mixed(&v, top, true);
	shows_apart(out);
	vnode_free(top);
}

int ml_seasons(const ml_lib *l, int al)
{
	int n = 0;

	while (ml_season(l, al, n, NULL, NULL, NULL)) n++;
	return n;
}

bool ml_season(const ml_lib *l, int al, int k, int *season, int *first, int *n)
{
	const ml_album *b;
	int i, from = 0;

	if (al < 0 || al >= l->nalbums || !l->albums[al].show || k < 0) return false;
	b = &l->albums[al];
	for (i = 1; i <= b->n; i++) {
		if (i < b->n && l->tracks[b->first + i].season == l->tracks[b->first + from].season) continue;
		if (k-- == 0) {
			if (season) *season = l->tracks[b->first + from].season;
			if (first) *first = from;
			if (n) *n = i - from;
			return true;
		}
		from = i;
	}
	return false;
}

bool ml_scan(const char *root, ml_lib *out)
{
	caps c = { 0 };

	memset(out, 0, sizeof *out);
	return scan_into(out, &c, root, "", ML_MUSIC);
}

bool ml_scan_card(const char *card, ml_lib *out)
{
	ml_videos v;
	bool ok;

	ml_videos_read(card, &v);
	ok = ml_scan_card_with(card, &v, out);
	ml_videos_free(&v);
	return ok;
}

bool ml_scan_card_with(const char *card, const ml_videos *v, ml_lib *out)
{
	return ml_scan_card_typed(card, v, out, NULL);
}

bool ml_scan_card_typed(const char *card, const ml_videos *v, ml_lib *out, const ml_folder_rule *rules)
{
	char dir[LIB_PATH * 2];
	caps c = { 0 };
	bool music, books;

	memset(out, 0, sizeof *out);
	snprintf(dir, sizeof dir, "%s/Music", card);
	music = scan_into(out, &c, dir, "Music", ML_MUSIC);
	snprintf(dir, sizeof dir, "%s/Audiobooks", card);
	books = scan_into(out, &c, dir, "Audiobooks", ML_BOOKS);
	scan_videos(out, &c, v, rules);
	return music || books || v->folder;
}

int ml_count_kind(const ml_lib *l, ml_kind k)
{
	int i, n = 0;

	if (k == ML_ALL) return l->nalbums;
	for (i = 0; i < l->nalbums; i++)
		if (l->albums[i].kind == k) n++;
	return n;
}

int ml_count(const ml_lib *l, bool books)
{
	return ml_count_kind(l, books ? ML_BOOKS : ML_MUSIC);
}

/* The picture <dir>/<name><tail>.jpg or .png, `len` of `name` */
static bool beside(const char *dir, const char *name, int len, const char *tail, char *out, size_t n)
{
	static const char *const EXT[] = { "jpg", "jpeg", "png", "JPG", "JPEG", "PNG", NULL };
	struct stat st;
	int k;

	for (k = 0; EXT[k]; k++)
		if (snprintf(out, n, "%s/%.*s%s.%s", dir, len, name, tail, EXT[k]) < (int)n &&
		    stat(out, &st) == 0 && S_ISREG(st.st_mode))
			return true;
	return false;
}

void ml_video_base(const char *root, const ml_lib *l, int track, char *out, size_t n)
{
	const char *p, *f, *dot;

	out[0] = '\0';
	if (track < 0 || track >= l->ntracks) return;
	p = l->tracks[track].path;
	f = strrchr(p, '/');
	f = f ? f + 1 : p;
	dot = strrchr(f, '.');
	snprintf(out, n, "%s/%.*s.media/%.*s", root, (int)(f - p), p, dot ? (int)(dot - f) : (int)strlen(f), f);
}

bool ml_video_image(const char *root, const ml_lib *l, int track, char *out, size_t n)
{
	const char *p, *f, *dot;
	char dir[LIB_PATH * 2];
	int len;

	if (track < 0 || track >= l->ntracks) return false;
	p = l->tracks[track].path;
	f = strrchr(p, '/');
	f = f ? f + 1 : p;
	dot = strrchr(f, '.');
	len = dot ? (int)(dot - f) : (int)strlen(f);
	snprintf(dir, sizeof dir, "%s/%.*s", root, (int)dir_len(p), p);
	return beside(dir, f, len, "", out, n) || beside(dir, f, len, "-thumb", out, n);
}

bool ml_folder_image(const char *root, const ml_lib *l, int al, char *out, size_t n)
{
	static const char *const NAMED[] = { "cover", "folder", "poster", NULL };
	char dir[LIB_PATH * 2], only[256] = "";
	const char *p;
	DIR *d;
	struct dirent *e;
	int pictures = 0, found = -1, k;

	if (al < 0 || al >= l->nalbums || l->albums[al].n <= 0) return false;
	p = l->tracks[l->albums[al].first].path;
	snprintf(dir, sizeof dir, "%s/%.*s", root, (int)album_dir(l, al), p);
	if (l->albums[al].kind == ML_VIDEOS && (l->albums[al].solo || !l->albums[al].own)) {
		/* A film's own picture beside it, named as it is: Film.jpg for
		 * Film.mp4, and a show's among others by its name. Not the
		 * folder's cover, unless the folder is this film's alone. */
		const char *f = strrchr(p, '/'), *dot;

		f = l->albums[al].show ? l->albums[al].name : f ? f + 1 : p;
		dot = l->albums[al].show ? NULL : strrchr(f, '.');
		if (beside(dir, f, dot ? (int)(dot - f) : (int)strlen(f), "", out, n)) return true;
		if (!l->albums[al].own) return false;
	}
	if (!(d = opendir(dir))) return false;
	/* The first of NAMED there is, whatever order the folder gives them in:
	 * an album's cover before the poster beside it */
	while ((e = readdir(d)) && found) {
		const char *dot = strrchr(e->d_name, '.');

		if (card_hidden_name(e->d_name) || !dot) continue;
		if (strcasecmp(dot, ".jpg") && strcasecmp(dot, ".jpeg") &&
		    strcasecmp(dot, ".png"))
			continue;
		pictures++;
		for (k = 0; NAMED[k]; k++)
			if ((size_t)(dot - e->d_name) == strlen(NAMED[k]) &&
			    !strncasecmp(e->d_name, NAMED[k], strlen(NAMED[k])))
				break;
		if (NAMED[k] ? found < 0 || k < found : pictures == 1) {
			snprintf(only, sizeof only, "%s", e->d_name);
			if (NAMED[k]) found = k;
		}
	}
	closedir(d);
	if (found < 0 && pictures != 1) return false;
	return snprintf(out, n, "%s/%s", dir, only) < (int)n;
}

void ml_free(ml_lib *lib)
{
	free(lib->artists);
	free(lib->albums);
	free(lib->tracks);
	memset(lib, 0, sizeof *lib);
}

/* ---- the shelf's orders ----------------------------------------------------- */

/* The name the setting keeps, and what MENU's Sort By row says for music,
 * books and videos (string IDs, src/i18n.h) */
static const struct { const char *name; str_id label, book, video; } ORDERS[ML_ORDERS] = {
	[ML_BY_ARTIST] = { "artist", S_MUSICLIB_SORT_ARTIST, S_MUSICLIB_SORT_AUTHOR, S_MUSICLIB_SORT_FOLDER },
	[ML_BY_ALBUM]  = { "album",  S_MUSICLIB_SORT_ALBUM,  S_MUSICLIB_SORT_TITLE,  S_MUSICLIB_SORT_TITLE  },
};

const char *ml_order_name(ml_order o)
{
	return ORDERS[(unsigned)o < ML_ORDERS ? o : ML_BY_ARTIST].name;
}

const char *ml_order_label(ml_order o, bool books)
{
	return ml_order_label_kind(o, books ? ML_BOOKS : ML_MUSIC);
}

const char *ml_order_label_kind(ml_order o, ml_kind k)
{
	o = (unsigned)o < ML_ORDERS ? o : ML_BY_ARTIST;
	return T(k == ML_BOOKS ? ORDERS[o].book : k == ML_VIDEOS || k == ML_ALL ? ORDERS[o].video
	       : ORDERS[o].label);
}

ml_order ml_order_index(const char *name)
{
	int i;

	for (i = 0; name && i < ML_ORDERS; i++)
		if (!strcmp(ORDERS[i].name, name)) return (ml_order)i;
	return ML_BY_ARTIST;
}

/* An album as the album order compares it: its title, pointed at rather than
 * copied, and its number in the scan. The number is the tie-break, and it is
 * the artist one - the scan reads artists in order, so of two albums with the
 * same title the one whose artist comes first has the lower number. It is also
 * what keeps the order a function of the folder rather than of qsort. */
typedef struct { const char *album; int al; } shelf_key;

static int by_album(const void *a, const void *b)
{
	const shelf_key *x = a, *y = b;
	int c = strcasecmp(x->album, y->album);

	return c ? c : x->al - y->al;
}

/* The artist - the folder - album `al` is under */
static int artist_of(const ml_lib *l, int al)
{
	int ar;

	for (ar = 0; ar < l->nartists - 1; ar++)
		if (al < l->artists[ar].first + l->artists[ar].n) break;
	return ar;
}

int ml_shelf_order(const ml_lib *l, ml_order by, bool books, int *out)
{
	return ml_shelf_order_kind(l, by, books ? ML_BOOKS : ML_MUSIC, out);
}

int ml_shelf_order_kind(const ml_lib *l, ml_order by, ml_kind kind, int *out)
{
	shelf_key *k;
	int i, n = 0;

	for (i = 0; i < l->nalbums; i++)                  /* the scan's, by artist */
		if (kind == ML_ALL || l->albums[i].kind == kind) out[n++] = i;
	if ((by != ML_BY_ALBUM && kind != ML_ALL) || n < 2) return n;
	k = malloc(sizeof *k * (size_t)n);
	if (!k) return n;
	for (i = 0; i < n; i++) {
		const char *folder = l->artists[artist_of(l, out[i])].name;

		/* All by folder: the folder's name, or a loose film's own */
		k[i].album = by == ML_BY_ALBUM || !folder[0] ? l->albums[out[i]].name : folder;
		k[i].al    = out[i];
	}
	qsort(k, (size_t)n, sizeof *k, by_album);
	for (i = 0; i < n; i++) out[i] = k[i].al;
	free(k);
	return n;
}
