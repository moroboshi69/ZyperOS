/* SPDX-License-Identifier: GPL-3.0-only */
/* The free games of a new card: see starter.h. */
#include "starter.h"
#include "safemove.h"
#include "cableid.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static starter_game g_games[STARTER_MAX];
static int g_n;

/* game|folder|file|bytes|sha256|author|license|source|notice */
static bool line_read(char *line, starter_game *g)
{
	char *f[9] = { 0 }, *p = line;
	int n = 0;

	line[strcspn(line, "\r\n")] = '\0';
	while (n < 9 && p) {
		f[n++] = p;
		if ((p = strchr(p, '|'))) *p++ = '\0';
	}
	if (n < 6 || strcmp(f[0], "game") || !f[1][0] || !f[2][0]) return false;
	/* A plain name in a plain folder: never a path that leaves Roms/ */
	if (strchr(f[1], '/') || strchr(f[2], '/') || f[1][0] == '.' || f[2][0] == '.') return false;
	if (strlen(f[1]) >= sizeof g->folder || strlen(f[2]) >= sizeof g->file) return false;
	snprintf(g->folder, sizeof g->folder, "%s", f[1]);
	snprintf(g->file, sizeof g->file, "%s", f[2]);
	snprintf(g->author, sizeof g->author, "%s", f[5]);
	snprintf(g->license, sizeof g->license, "%s", n > 6 ? f[6] : "");
	snprintf(g->sha256, sizeof g->sha256, "%s", f[4]);
	/* A plain name again: it is opened in the card's Licenses/ */
	snprintf(g->notice, sizeof g->notice, "%s", n > 8 && !strchr(f[8], '/') && f[8][0] != '.' ? f[8] : "");
	g->bytes = strtoull(f[3], NULL, 10);
	return true;
}

int starter_read(const char *path, const char *roms)
{
	char line[1024], file[1024];
	struct stat st;
	FILE *f = fopen(path, "r");

	g_n = 0;
	if (!f) return 0;
	while (g_n < STARTER_MAX && fgets(line, sizeof line, f)) {
		starter_game *g = &g_games[g_n];

		if (!line_read(line, g)) continue;
		snprintf(file, sizeof file, "%s/%s/%s", roms, g->folder, g->file);
		if (stat(file, &st) == 0 && S_ISREG(st.st_mode) && (unsigned long long)st.st_size == g->bytes) g_n++;
	}
	fclose(f);
	return g_n;
}

int starter_count(void) { return g_n; }

const starter_game *starter_at(int i) { return i >= 0 && i < g_n ? &g_games[i] : NULL; }

const starter_game *starter_find(const char *folder, const char *file)
{
	for (int i = 0; i < g_n; i++)
		if (!strcmp(g_games[i].folder, folder) && !strcmp(g_games[i].file, file)) return &g_games[i];
	return NULL;
}

bool starter_notice(const char *dir, const starter_game *g, char *out, size_t n)
{
	char path[1024];
	size_t got;
	char *rule;
	FILE *f;

	*out = '\0';
	if (!g || !g->notice[0]) return false;
	snprintf(path, sizeof path, "%s/Free Games/%s", dir, g->notice);
	if (!(f = fopen(path, "r"))) return false;
	got = fread(out, 1, n - 1, f);
	fclose(f);
	out[got] = '\0';
	if ((rule = strstr(out, "\n----"))) *rule = '\0';
	return out[0] != '\0';
}

int starter_same(const char *path, const starter_game *g)
{
	char hex[65];
	uint8_t d[32];
	struct stat st;
	void *p;
	int fd = open(path, O_RDONLY | O_CLOEXEC);

	if (fd < 0) return -1;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode)) { close(fd); return -1; }
	if (st.st_size <= 0 || (unsigned long long)st.st_size != g->bytes) { close(fd); return 0; }
	if ((p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0)) == MAP_FAILED) {
		close(fd);
		return -1;
	}
	close(fd);
	cableid_sha256(p, (size_t)st.st_size, d);
	munmap(p, (size_t)st.st_size);
	for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", d[i]);
	return !strcmp(hex, g->sha256);
}

/* `to` NULL takes the line off */
static bool list_change(const char *path, const char *folder, const char *file, const char *to)
{
	char line[1024], tmp[1024], want[512];
	bool found = false, ok;
	FILE *in = fopen(path, "r"), *out;

	if (!in) return false;
	snprintf(tmp, sizeof tmp, "%s.new", path);
	if ((to && strchr(to, '|')) || !(out = fopen(tmp, "w"))) { fclose(in); return false; }
	snprintf(want, sizeof want, "game|%s|%s|", folder, file);
	while (fgets(line, sizeof line, in)) {
		if (!found && !strncmp(line, want, strlen(want))) {
			if (to) fprintf(out, "game|%s|%s|%s", folder, to, line + strlen(want));
			found = true;
		} else {
			fputs(line, out);
		}
	}
	fclose(in);
	ok = !fflush(out) && !fsync(fileno(out));
	ok = !fclose(out) && ok;
	if (found && ok && safe_rename(tmp, path) >= 0) return true;
	unlink(tmp);
	return false;
}

bool starter_rename(const char *path, const char *folder, const char *file, const char *to)
{
	return list_change(path, folder, file, to);
}

bool starter_forget(const char *path, const char *folder, const char *file)
{
	return list_change(path, folder, file, NULL);
}
