/* SPDX-License-Identifier: GPL-3.0-only */
#include "coverkeep.h"
#include "album.h"
#include "card2io.h"
#include "mediafetch.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PATH_MOST 1600
#define MOST 99                /* of one name */

/* The two files hold the same */
static bool same(const char *a, const char *b)
{
	char x[4096], y[4096];
	struct stat sa, sb;
	FILE *f, *g;
	bool ok;
	size_t n;

	if (card2io_stat(a, &sa) != 0 || card2io_stat(b, &sb) != 0 || sa.st_size != sb.st_size) return false;
	f = card2io_fopen(a, "rb");
	g = card2io_fopen(b, "rb");
	ok = f && g;
	while (ok && (n = fread(x, 1, sizeof x, f)) > 0) ok = fread(y, 1, n, g) == n && !memcmp(x, y, n);
	ok = ok && !ferror(f) && !ferror(g);
	if (f) fclose(f);
	if (g) fclose(g);
	return ok;
}

/* What is at `path`, a file or a folder, on the card */
static bool on_card(const char *path)
{
	const int fd = card2io_open(path, O_RDONLY | O_CLOEXEC, 0);
	bool ok = fd >= 0;

	if (ok && fsync(fd) != 0 && errno != EINVAL) ok = false;
	if (fd >= 0) close(fd);
	return ok;
}

/* `from` to `to`, which no file is, by `part` beside it where the two are on
 * two cards. Renamed and not written out (card2io_rename's 1) is moved on one
 * card; over two it is not yet, and `from` stays until the next look finds the
 * same picture at `to` */
static bool move(const char *from, const char *part, const char *to)
{
	int r;

	if (card2io_rename(from, to) >= 0) return true;
	if (errno != EXDEV) return false;
	card2io_unlink(part);
	if (!card2io_copy(from, part)) return false;
	if (!on_card(part) || (r = card2io_rename(part, to)) < 0) {
		card2io_unlink(part);
		return false;
	}
	return !r;
}

/* Which of a kept cover's names "<stem>.png" (1) and "<stem> (N).png" are
 * names of games in the folder: a picture with a game's name is that game's
 * in Album (coverkeep_is), so another game's kept cover never takes it. `own`:
 * the first is the game's own name, and so its own. */
static void games_named(const char *roms, const char *folder, const char *stem, bool own, bool taken[MOST + 1])
{
	char dir[PATH_MOST];
	const size_t n = strlen(stem);
	struct dirent *e;
	DIR *d;

	memset(taken, 0, (MOST + 1) * sizeof *taken);
	if (snprintf(dir, sizeof dir, "%s/%s", roms, folder) >= (int)sizeof dir || !(d = card2io_opendir(dir))) return;
	while ((e = readdir(d))) {
		const char *dot = strrchr(e->d_name, '.'), *p = e->d_name + n;
		size_t len = dot && dot != e->d_name ? (size_t)(dot - e->d_name) : strlen(e->d_name);
		char *end;
		long k;

		if (e->d_name[0] == '.' || len < n || strncmp(e->d_name, stem, n)) continue;
		/* A folder that is a game has no ending to take off */
		for (int whole = 0; whole < 2; whole++, len = strlen(e->d_name)) {
			if (len == n) { if (!own) taken[1] = true; continue; }
			if (p[0] != ' ' || p[1] != '(' || !isdigit((unsigned char)p[2])) continue;
			k = strtol(p + 2, &end, 10);
			if (*end == ')' && end + 1 == e->d_name + len && k >= 2 && k <= MOST) taken[k] = true;
		}
	}
	closedir(d);
}

static bool out(const char *card, const char *roms, const char *folder, const char *stem, const char *kept)
{
	char dir[PATH_MOST], to[PATH_MOST + 300], part[PATH_MOST + 20], name[sizeof ((alb_item *)0)->path];
	bool taken[MOST + 1], looked = false;
	struct stat st;
	bool there = false, free_name = false;
	/* A path longer than Album's is one that it does not show: a name too long
	 * for it is cut, with room for the longest number, at a letter's start.
	 * The picture is in Album then, though not as that game's; one left
	 * beside the game would stand in the way of every later change. */
	const size_t fixed = strlen(COVERKEEP_DIR) + strlen(folder) + 6 + 5;
	size_t cut = strlen(stem);

	if (fixed + 1 >= sizeof name) return false;
	if (cut > sizeof name - 1 - fixed) {
		cut = sizeof name - 1 - fixed;
		while (cut > 0 && ((unsigned char)stem[cut] & 0xC0) == 0x80) cut--;
	}
	if (!cut) return false;
	snprintf(name, sizeof name, "%.*s", (int)cut, stem);
	for (int i = 1; i <= MOST; i++) {
		char num[8] = "";

		if (i > 1) snprintf(num, sizeof num, " (%d)", i);
		if (i == 1) {
			snprintf(dir, sizeof dir, "%s/%s", card, ALB_PICTURES_DIR);
			card2io_mkdir(dir, 0777);
			snprintf(dir, sizeof dir, "%s/%s", card, COVERKEEP_DIR);
			card2io_mkdir(dir, 0777);
			snprintf(dir, sizeof dir, "%s/%s/%s", card, COVERKEEP_DIR, folder);
			card2io_mkdir(dir, 0777);
		}
		snprintf(to, sizeof to, "%s/%s%s.png", dir, name, num);
		if (card2io_lstat(to, &st) == 0) {
			if (!same(kept, to)) continue;
			there = true;          /* put there before, by this or by a power cut in it */
			break;
		}
		if (errno != ENOENT) return false;
		/* A free name that another game has is that game's */
		if (i > 1 || stem[cut]) {
			if (!looked) games_named(roms, folder, name, !stem[cut], taken);
			looked = true;
			if (taken[i]) continue;
		}
		free_name = true;
		break;
	}
	if (!there) {
		if (!free_name) return false;     /* every name taken */
		snprintf(part, sizeof part, "%s/.cover.part", dir);
		if (!move(kept, part, to)) return false;
	}
	/* The first goes only once the second is on the card, its name too */
	if (!on_card(to) || (on_card(dir), card2io_unlink(kept) != 0 && errno != ENOENT)) return false;
	return true;
}

int coverkeep_out(const char *card, const char *roms, const char *folder, const char *stem)
{
	static const char *const KEPT[] = { ".png.kept", ".png.kept2" };
	char kept[PATH_MOST];
	struct stat st;
	int n = 0;

	if (!folder[0] || folder[0] == '.' || stem[0] == '.' || strchr(folder, '/') || strchr(stem, '/')) return 0;
	for (int i = 0; i < 2; i++)
		if (mf_media_path(roms, folder, stem, KEPT[i], kept, sizeof kept) && card2io_stat(kept, &st) == 0 && S_ISREG(st.st_mode))
			n += out(card, roms, folder, stem, kept);
	return n;
}

bool coverkeep_path(const char *path, char *folder, size_t fn, char *name, size_t nn)
{
	const size_t head = strlen(COVERKEEP_DIR);
	const char *f, *s;
	size_t len;

	if (strncmp(path, COVERKEEP_DIR, head) || path[head] != '/') return false;
	f = path + head + 1;
	if (!(s = strchr(f, '/')) || s == f || strchr(s + 1, '/')) return false;
	len = strlen(s + 1);
	if (len <= 4 || strcmp(s + 1 + len - 4, ".png") || (size_t)(s - f) >= fn || len - 4 >= nn) return false;
	snprintf(folder, fn, "%.*s", (int)(s - f), f);
	snprintf(name, nn, "%.*s", (int)(len - 4), s + 1);
	return true;
}

bool coverkeep_is(const char *name, const char *stem)
{
	const size_t n = strlen(stem);
	const char *p = name + n;

	if (strncmp(name, stem, n)) return false;
	if (!*p) return true;
	if (*p++ != ' ' || *p++ != '(' || !isdigit((unsigned char)*p)) return false;
	while (isdigit((unsigned char)*p)) p++;
	return !strcmp(p, ")");
}
