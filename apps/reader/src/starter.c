/* SPDX-License-Identifier: MIT */
/* starter.c: the pack's books copied into the card's folder (starter.h). */
#include "starter.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* One file, whole or not at all */
static int copy_file(const char *from, const char *to)
{
	char part[1100], buf[32768];
	FILE *in = fopen(from, "rb"), *out;
	size_t n;
	int ok = 1;

	if (!in)
		return 0;
	snprintf(part, sizeof(part), "%s.part", to);
	out = fopen(part, "wb");
	if (!out) {
		fclose(in);
		return 0;
	}
	while (ok && (n = fread(buf, 1, sizeof(buf), in)) > 0)
		ok = fwrite(buf, 1, n, out) == n;
	ok = ok && !ferror(in);
	/* On the card before it has its name: a cut does not leave half a book */
	ok = ok && fflush(out) == 0 && fsync(fileno(out)) == 0;
	fclose(in);
	if (ok)
		ok = rename(part, to) == 0;
	/* And once more under its name, then the folder that has the name. A
	 * FAT card writes a renamed file's new name with no size and no place
	 * of its bytes, and has the real ones only with the file itself: the
	 * folder put on the card alone would show an empty book. */
	if (ok)
		ok = fsync(fileno(out)) == 0;
	ok = fclose(out) == 0 && ok;
	if (ok) {
		const char *slash = strrchr(to, '/');
		int dir;

		snprintf(part, sizeof(part), "%.*s", slash ? (int)(slash - to) : 1, slash ? to : ".");
		dir = open(part[0] ? part : "/", O_RDONLY);
		ok = dir >= 0 && fsync(dir) == 0;
		if (dir >= 0)
			close(dir);
		return ok;
	}
	remove(part);
	return 0;
}

int bk_starter_copy(const char *from, const char *to)
{
	DIR *dir = opendir(from);
	struct dirent *e;
	int copied = 0;

	if (!dir)
		return 0;
	while ((e = readdir(dir)) != NULL) {
		char src[1024], dst[1024];
		size_t len = strlen(e->d_name);
		struct stat st;

		if (len < 6 || len > 200 || e->d_name[0] == '.' || strcmp(e->d_name + len - 5, ".epub") != 0)
			continue;
		snprintf(src, sizeof(src), "%s/%s", from, e->d_name);
		snprintf(dst, sizeof(dst), "%s/%s", to, e->d_name);
		if (stat(dst, &st) == 0)
			continue;
		if (!copy_file(src, dst)) {
			closedir(dir);
			return -1;
		}
		copied++;
	}
	closedir(dir);
	return copied;
}
