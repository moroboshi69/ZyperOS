/* SPDX-License-Identifier: GPL-3.0-only */
/* bootstate.txt written in place (update/slots.c, up_bootstate_overwrite):
 * what a power cut inside each of its fsyncs leaves on the card. FAT writes a
 * file's bytes first and its size, in the folder's own sector, after them, so
 * the card can hold the new bytes under the old size. U-Boot and the updater
 * read up to the size or the first NUL: that is the whole old text or the
 * whole new one, at every cut. Called by tools/update-check.sh with a folder. */
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int cut_fsync(int fd);
#define fsync cut_fsync
#include "../update/slots.c"
#undef fsync

/* The one name slots.c has from the other files; nothing here calls it */
void up_sha256_hex(const unsigned char d[32], char out[UP_SHA_HEX + 1]) { (void)d; out[0] = 0; }

static char g_path[600], g_old[1024], g_new[1024];
static size_t g_size;   /* the size that is on the card */
static int g_cuts, g_bad, g_fail;

static void seen(size_t size, const char *when)
{
	char t[2048] = "";
	int fd = open(g_path, O_RDONLY);
	ssize_t n = read(fd, t, size < sizeof t ? size : sizeof t - 1);

	close(fd);
	t[n > 0 ? n : 0] = 0;
	g_cuts++;
	if (!strcmp(t, g_old) || !strcmp(t, g_new)) return;
	g_bad++;
	printf("bootstate-check: a cut %s leaves '%s'\n", when, t);
}

static int cut_fsync(int fd)
{
	struct stat st;

	if (g_fail) { errno = EIO; return -1; }
	if (fstat(fd, &st)) return -1;
	seen(g_size < (size_t)st.st_size ? g_size : (size_t)st.st_size, "between the bytes and the size");
	g_size = (size_t)st.st_size;
	seen(g_size, "after both");
	return 0;
}

static void write_over(const char *dir, const char *from, const char *to)
{
	up_bootstate b;
	FILE *f;

	memset(&b, 0, sizeof b);
	strcpy(b.slot, "a"); strcpy(b.trial, "0"); strcpy(b.try_, "0"); strcpy(b.fell, "-");
	snprintf(b.a, sizeof b.a, "1.1.2");
	snprintf(b.b, sizeof b.b, "%s", from);
	memset(g_old, 0, sizeof g_old);
	memset(g_new, 0, sizeof g_new);
	bootstate_text(g_old, sizeof g_old, &b);
	snprintf(b.b, sizeof b.b, "%s", to);
	bootstate_text(g_new, sizeof g_new, &b);
	if (!(f = fopen(g_path, "w")) || fputs(g_old, f) < 0 || fclose(f)) { g_bad++; return; }
	g_size = strlen(g_old);
	g_fail = 1;
	if (up_bootstate_overwrite(dir, &b) == SAFEMOVE_DONE) { g_bad++; puts("bootstate-check: an fsync that failed counts as done"); }
	g_fail = 0;
	if (!(f = fopen(g_path, "w")) || fputs(g_old, f) < 0 || fclose(f)) { g_bad++; return; }
	if (up_bootstate_overwrite(dir, &b) != SAFEMOVE_DONE) { g_bad++; puts("bootstate-check: not written"); }
	memset(g_old, 0, sizeof g_old);
	strcpy(g_old, g_new);
	seen(g_size, "after it was written");
}

int main(int c, char **v)
{
	if (c != 2) return 2;
	snprintf(g_path, sizeof g_path, "%s/bootstate.txt", v[1]);
	write_over(v[1], "-", "1.1.3");               /* longer */
	write_over(v[1], "1.1.3", "1.1.3-rc.11");
	write_over(v[1], "1.1.3-rc.11", "-");         /* shorter */
	write_over(v[1], "1.1.2", "1.1.3");           /* as long */
	if (g_cuts < 10) { g_bad++; puts("bootstate-check: fewer cuts than there are"); }
	return g_bad != 0;
}
