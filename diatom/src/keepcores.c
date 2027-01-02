/* SPDX-License-Identifier: GPL-3.0-only */
/* See keepcores.h. */
#include "keepcores.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "clipfile.h"
#include "diatom.h"

#define KEPT  "userdata/clipcores"
#define SHORT 16                       /* of the sum, in a folder's name */
#define DEEP  4                        /* Screenshots/<system>/, and a little more */

typedef struct {
	char file[64], core[128], version[128];
	int clips;
	char sum[65];                  /* the kept one's, "" for none */
	unsigned long long size;
	bool copy;                     /* to be copied from the version before */
} need;

static need *g_need;                   /* each core and version the card's clips have */
static int   g_needs, g_need_room;

/* A name this program makes a path of: a core's file, which is what cores/ has */
static bool plain(const char *s)
{
	if (!*s || *s == '.') return false;
	for (; *s; s++)
		if (!isalnum((unsigned char)*s) && !strchr("_-+.", *s)) return false;
	return true;
}

/* A clip's line in the index is one line of five */
static bool one_field(const char *s) { return *s && !strpbrk(s, "\t\n\r"); }

/* False where the card did not give the clip, or there is no memory for it: it
 * may need a core that nobody here knows of then */
static bool clip_needs(const char *path)
{
	char meta[CLIP_META_MOST];
	need n = { .clips = 1 };
	const clip_is is = clip_meta_read(path, meta, sizeof meta);

	if (is != CLIP_IS) return is == CLIP_NOT;
	if (!clip_said(meta, "file", n.file, sizeof n.file) ||
	    !clip_said(meta, "core", n.core, sizeof n.core) || !clip_said(meta, "version", n.version, sizeof n.version) ||
	    !plain(n.file) || !one_field(n.core) || !one_field(n.version))
		return true;
	for (int i = 0; i < g_needs; i++)
		if (!strcmp(g_need[i].file, n.file) && !strcmp(g_need[i].core, n.core) && !strcmp(g_need[i].version, n.version)) {
			g_need[i].clips++;
			return true;
		}
	if (g_needs == g_need_room) {
		const int room = g_need_room ? g_need_room * 2 : 32;
		need *more = realloc(g_need, (size_t)room * sizeof *more);

		if (!more) return false;
		g_need = more;
		g_need_room = room;
	}
	g_need[g_needs++] = n;
	return true;
}

/* Each .clip under `dir`. False where a folder or a clip that is there cannot be read:
 * then nothing is known of what the clips need, and nothing may be taken away. */
static bool walk(const char *dir, int deep)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	bool ok = true;

	if (!d) return errno == ENOENT;
	while (ok && (errno = 0, e = readdir(d))) {
		char p[PATH_MAX];
		struct stat st;
		const size_t n = strlen(e->d_name);

		if (e->d_name[0] == '.' || snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p) continue;
		if (lstat(p, &st) != 0) ok = errno == ENOENT;
		else if (S_ISDIR(st.st_mode)) ok = deep <= 0 || walk(p, deep - 1);
		else if (S_ISREG(st.st_mode) && n > 5 && !strcmp(e->d_name + n - 5, ".clip")) ok = clip_needs(p);
	}
	if (ok && errno) ok = false;
	closedir(d);
	return ok;
}

/* `cores/<file>_libretro.so` in the index of the ZyperOS folder `root`, at the
 * size it has there: one that version shipped */
static bool listed(const char *root, const char *file, char sum[65], unsigned long long *size)
{
	char p[PATH_MAX], line[1300], rel[128];
	struct stat st;
	bool is = false;
	FILE *f;

	snprintf(rel, sizeof rel, "cores/%s_libretro.so", file);
	snprintf(p, sizeof p, "%s/.files", root);
	if (!(f = fopen(p, "r"))) return false;
	while (!is && fgets(line, sizeof line, f)) {
		char *sp;

		line[strcspn(line, "\n")] = '\0';
		if (strlen(line) < 67 || line[64] != ' ' || strspn(line, "0123456789abcdef") != 64) continue;
		if (!(sp = strchr(line + 65, ' ')) || strcmp(sp + 1, rel)) continue;
		*size = strtoull(line + 65, NULL, 10);
		snprintf(sum, 65, "%.64s", line);
		is = true;
	}
	fclose(f);
	snprintf(p, sizeof p, "%s/%s", root, rel);
	return is && stat(p, &st) == 0 && S_ISREG(st.st_mode) && (unsigned long long)st.st_size == *size;
}

typedef enum { PLAYS_NOT, PLAYS, PLAYS_UNASKED } playing;

/* Whether the core of `root` plays what `n` says. Asked of the core itself, as
 * a clip's start asks it (diatom_state_fits). PLAYS_UNASKED for one that is
 * there and did not open: it may be another time. */
static playing plays(const char *root, const need *n)
{
	/* A core is opened for good (core.c), and has its path for as long */
	static struct opened { char path[PATH_MAX]; diatom_core c; bool ok; } **at;
	static int had;
	struct opened **more;
	char p[PATH_MAX];
	int i;

	if (snprintf(p, sizeof p, "%s/cores/%s_libretro.so", root, n->file) >= (int)sizeof p || access(p, R_OK) != 0) return PLAYS_NOT;
	for (i = 0; i < had && strcmp(at[i]->path, p); i++)
		;
	if (i == had) {
		if (!(more = realloc(at, (size_t)(had + 1) * sizeof *at))) return PLAYS_UNASKED;
		at = more;
		if (!(at[i] = calloc(1, sizeof *at[i]))) return PLAYS_UNASKED;
		memcpy(at[i]->path, p, sizeof p);
		at[i]->ok = diatom_core_open(&at[i]->c, at[i]->path);
		had++;
	}
	if (!at[i]->ok) return PLAYS_UNASKED;
	return diatom_state_fits(&at[i]->c, n->core, n->version, diatom_core_kind_from_shelf()) ? PLAYS : PLAYS_NOT;
}

static bool sync_dir(const char *p)
{
	const int fd = open(p, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	bool ok = fd >= 0 && (fsync(fd) == 0 || errno == EINVAL);

	if (fd >= 0) close(fd);
	return ok;
}

static bool copy_whole(const char *from, const char *to, unsigned long long size)
{
	static char buf[256 * 1024];
	const int in = open(from, O_RDONLY | O_CLOEXEC);
	const int out = in < 0 ? -1 : open(to, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0755);
	unsigned long long done = 0;
	bool ok = out >= 0;

	while (ok) {
		const ssize_t n = read(in, buf, sizeof buf);

		if (n < 0 && errno == EINTR) continue;
		if (n < 0) ok = false;
		if (n <= 0) break;
		for (ssize_t at = 0; ok && at < n;) {
			const ssize_t w = write(out, buf + at, (size_t)(n - at));

			if (w > 0) at += w;
			else if (!(w < 0 && errno == EINTR)) ok = false;
		}
		done += (unsigned long long)n;
	}
	ok = ok && done == size && fsync(out) == 0;
	if (out >= 0 && close(out) != 0) ok = false;
	if (in >= 0) close(in);
	return ok;
}

static bool write_whole(const char *p, const char *s)
{
	FILE *f = fopen(p, "w");
	bool ok = f && fputs(s, f) >= 0 && fflush(f) == 0 && fsync(fileno(f)) == 0;

	if (f && fclose(f) != 0) ok = false;
	return ok;
}

/* A folder of clipcores/, whole or half made: what keep() puts in one, and
 * nothing that is not that */
static void drop(const char *dir)
{
	char p[PATH_MAX], c[PATH_MAX];
	struct dirent *e;
	DIR *d;

	snprintf(c, sizeof c, "%s/cores", dir);
	if ((d = opendir(c))) {
		while ((e = readdir(d))) {
			const size_t n = strlen(e->d_name);

			if (n > 12 && !strcmp(e->d_name + n - 12, "_libretro.so") && snprintf(p, sizeof p, "%s/%s", c, e->d_name) < (int)sizeof p) unlink(p);
		}
		closedir(d);
	}
	rmdir(c);
	snprintf(p, sizeof p, "%s/.files", dir);
	unlink(p);
	if (rmdir(dir) != 0 && errno != ENOENT) fprintf(stderr, "keep: %s stays: %s\n", dir, strerror(errno));
}

/* The core that `n` needs, from the version before. 0, 1 or 2 as keepcores_run. */
static int keep(const char *kept, const char *prev, need *n)
{
	char part[PATH_MAX], dir[PATH_MAX], from[PATH_MAX], p[PATH_MAX], line[256];
	struct statvfs v;

	snprintf(dir, sizeof dir, "%s/%.*s", kept, SHORT, n->sum);
	snprintf(part, sizeof part, "%s/part", kept);
	snprintf(from, sizeof from, "%s/cores/%s_libretro.so", prev, n->file);
	drop(part);
	/* Its bytes, and some for the player's own saves beside them */
	if (statvfs(kept, &v) == 0 && (unsigned long long)v.f_bavail * v.f_frsize < n->size + (16ull << 20)) return 2;
	snprintf(p, sizeof p, "%s/cores", part);
	if (mkdir(part, 0755) != 0 || mkdir(p, 0755) != 0) goto failed;
	snprintf(p, sizeof p, "%s/cores/%s_libretro.so", part, n->file);
	if (!copy_whole(from, p, n->size)) goto failed;
	snprintf(line, sizeof line, "%s %llu cores/%s_libretro.so\n", n->sum, n->size, n->file);
	snprintf(p, sizeof p, "%s/.files", part);
	if (!write_whole(p, line)) goto failed;
	snprintf(p, sizeof p, "%s/cores", part);
	if (!sync_dir(p) || !sync_dir(part) || rename(part, dir) != 0 || !sync_dir(kept)) goto failed;
	printf("keep: %s %s, for %d clip(s)\n", n->core, n->version, n->clips);
	return 0;
failed:
	fprintf(stderr, "keep: %s %s was not kept: %s\n", n->core, n->version, strerror(errno));
	drop(part);
	return 1;
}

static bool needed(const char *name)
{
	for (int i = 0; i < g_needs; i++)
		if (g_need[i].sum[0] && !strncmp(g_need[i].sum, name, SHORT) && !name[SHORT]) return true;
	return false;
}

/* Whether the index of the run before has the folder `name` as what `n` needs */
static bool was_for(const char *kept, const char *name, const need *n)
{
	char p[PATH_MAX], line[512], want[512];
	bool is = false;
	FILE *f;

	snprintf(p, sizeof p, "%s/index", kept);
	snprintf(want, sizeof want, "%s\t%s\t%s\t%s\t", name, n->file, n->core, n->version);
	if (!(f = fopen(p, "r"))) return false;
	while (!is && fgets(line, sizeof line, f)) is = !strncmp(line, want, strlen(want));
	fclose(f);
	return is;
}

static bool write_index(const char *kept)
{
	char p[PATH_MAX], t[PATH_MAX];
	FILE *f;
	bool ok, any = false;

	snprintf(p, sizeof p, "%s/index", kept);
	snprintf(t, sizeof t, "%s/index.part", kept);
	for (int i = 0; i < g_needs; i++) any |= g_need[i].sum[0] != '\0';
	if (!any) return (unlink(p) == 0 || errno == ENOENT) && (unlink(t) == 0 || errno == ENOENT);
	if (!(f = fopen(t, "w"))) return false;
	for (int i = 0; i < g_needs; i++) {
		const need *n = &g_need[i];

		if (n->sum[0]) fprintf(f, "%.*s\t%s\t%s\t%s\t%d\n", SHORT, n->sum, n->file, n->core, n->version, n->clips);
	}
	ok = fflush(f) == 0 && !ferror(f) && fsync(fileno(f)) == 0;
	if (fclose(f) != 0) ok = false;
	return ok && rename(t, p) == 0 && sync_dir(kept);
}

int keepcores_run(const char *card, const char *zyperos)
{
	char kept[PATH_MAX], prev[PATH_MAX], p[PATH_MAX];
	struct dirent *e;
	int said = 0;
	DIR *d;

	snprintf(kept, sizeof kept, "%s/" KEPT, card);
	snprintf(prev, sizeof prev, "%s/ZyperOS.prev", card);
	g_needs = 0;
	snprintf(p, sizeof p, "%s/Screenshots", card);
	if (!walk(p, DEEP)) goto unread;
	/* A deleted one can be restored for 30 days */
	snprintf(p, sizeof p, "%s/.album/deleted", card);
	if (!walk(p, DEEP + 1)) goto unread;
	if (!g_needs && access(kept, F_OK) != 0) return 0;

	for (int i = 0; i < g_needs; i++) {
		need *n = &g_need[i];
		char sum[65];
		unsigned long long size;
		bool has = false;

		if (plays(zyperos, n) == PLAYS) continue;
		/* One that is kept already */
		if ((d = opendir(kept))) {
			while (!has && (e = readdir(d))) {
				playing is;

				if (strlen(e->d_name) != SHORT || snprintf(p, sizeof p, "%s/%s", kept, e->d_name) >= (int)sizeof p) continue;
				if (!listed(p, n->file, sum, &size) || strncmp(sum, e->d_name, SHORT)) continue;
				is = plays(p, n);
				has = is == PLAYS || (is == PLAYS_UNASKED && was_for(kept, e->d_name, n));
			}
			closedir(d);
		}
		if (has) {
			memcpy(n->sum, sum, sizeof sum);
		} else if (listed(prev, n->file, sum, &size) && plays(prev, n) == PLAYS) {
			memcpy(n->sum, sum, sizeof sum);
			n->size = size;
			n->copy = true;
		} else {
			printf("keep: %s %s is not on the card, for %d clip(s)\n", n->core, n->version, n->clips);
		}
	}
	/* What no clip needs goes first: its room may be what the others take, and
	 * the index. Until that is written it has a line for a folder that is gone,
	 * which a reader looks for (src/clipkeep.c). */
	if ((d = opendir(kept))) {
		while ((e = readdir(d))) {
			if (e->d_name[0] == '.' || needed(e->d_name) || (strlen(e->d_name) != SHORT && strcmp(e->d_name, "part"))) continue;
			if (snprintf(p, sizeof p, "%s/%s", kept, e->d_name) >= (int)sizeof p) continue;
			printf("keep: %s goes, no clip needs it\n", e->d_name);
			drop(p);
		}
		closedir(d);
	}
	for (int i = 0; i < g_needs; i++) {
		need *n = &g_need[i];
		struct stat st;
		int was;

		if (!n->copy) continue;
		/* Two needs can be of one core: the first has brought it */
		snprintf(p, sizeof p, "%s/%.*s", kept, SHORT, n->sum);
		if (stat(p, &st) == 0) continue;
		snprintf(p, sizeof p, "%s/userdata", card);
		if ((mkdir(p, 0755) != 0 && errno != EEXIST) || (mkdir(kept, 0755) != 0 && errno != EEXIST)) was = 1;
		else was = keep(kept, prev, n);
		if (was) {
			n->sum[0] = '\0';
			said = was;
		}
	}
	if (access(kept, F_OK) != 0) return said;
	if (!write_index(kept)) return 1;
	rmdir(kept);     /* with nothing in it */
	return said;
unread:
	fprintf(stderr, "keep: %s cannot be read: %s\n", p, strerror(errno));
	return 1;
}
