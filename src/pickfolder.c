/* SPDX-License-Identifier: GPL-3.0-only */
/* The folder picker's list and the choice kept (src/pickfolder.h) */
#include "pickfolder.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static int by_name(const void *a, const void *b)
{
	int r = strcasecmp(a, b);

	return r ? r : strcmp(a, b);
}

int pickfolder_list(const char *card, char names[][ZYAPP_PICK_MAX + 1], int most)
{
	struct dirent *e;
	struct stat st;
	DIR *d = card ? opendir(card) : NULL;
	int n = 0;

	if (!d) return 0;
	while (n < most && (e = readdir(d)) != NULL) {
		if (!zyapp_pick_ok(e->d_name)) continue;
		/* A folder of the card's own: asked of the name itself, never
		 * through a link */
		if (fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISDIR(st.st_mode)) continue;
		/* zyapp_pick_ok held it to ZYAPP_PICK_MAX bytes: whole, never cut */
		memcpy(names[n++], e->d_name, strlen(e->d_name) + 1);
	}
	closedir(d);
	qsort(names, (size_t)n, ZYAPP_PICK_MAX + 1, by_name);
	return n;
}

bool pickfolder_keep(const char *app_dir, const char *name)
{
	char file[ZYAPP_PATH], part[ZYAPP_PATH + 8];
	char had[ZYAPP_PICKS * (ZYAPP_PICK_MAX + 2) + 1], text[ZYAPP_PICKS * (ZYAPP_PICK_MAX + 1) + 1];
	struct zyapp_picks picks;
	size_t n = 0, len;
	ssize_t r;
	bool ok;
	int fd;

	if (!app_dir || snprintf(file, sizeof file, "%s/" ZYAPP_FOLDERS, app_dir) >= (int)sizeof file) return false;
	snprintf(part, sizeof part, "%s.part", file);
	/* What it had: a file that is not there, or is no plain file, is none */
	fd = open(file, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	while (fd >= 0 && n < sizeof had - 1 && (r = read(fd, had + n, sizeof had - 1 - n)) > 0) n += (size_t)r;
	if (fd >= 0) close(fd);
	zyapp_picks_read(had, n, &picks);
	if (!zyapp_picks_add(&picks, name, text, sizeof text)) return false;
	len = strlen(text);
	/* Whole or not at all: beside it, on the card, then renamed in */
	fd = open(part, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
	if (fd < 0) return false;
	ok = write(fd, text, len) == (ssize_t)len && fsync(fd) == 0;
	if (close(fd) != 0) ok = false;
	if (ok && rename(part, file) != 0) ok = false;
	if (!ok) unlink(part);
	return ok;
}
