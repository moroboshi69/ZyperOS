/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * FreeJ2ME-Plus's core finds its Java runtime (bundled_jre.c, patched by
 * mk/patches/freej2me-plus-whole-runtime.patch): the file itself, compiled
 * into this, on a system folder of the check's own, with sync() taken over.
 * mk/freej2me-runtime-check.sh builds it and makes the archives.
 *
 *   freej2me-runtime-check DIR      (DIR/a.tar.gz, DIR/b.tar.gz whole ones
 *                                    whose bin/java says "a" and "b",
 *                                    DIR/cut.tar.gz the first half of one)
 */
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>
#include <utime.h>

static void at_sync(void);
#define sync at_sync
#include BUNDLED_JRE_C
#undef sync

static char g_sys[1024], g_java[BUNDLED_JRE_PATH_MAX];
static int  g_syncs, g_unpacks, g_fails;
static bool g_whole, g_stamped;   /* at the last sync(): the runtime in place, its stamp */

static const char *in(const char *rel)
{
	static char p[4][2048];
	static int  i;

	i = (i + 1) % 4;
	snprintf(p[i], sizeof p[i], "%s/freej2me_plus_runtime%s", g_sys, rel);
	return p[i];
}
#define PLACE "/" RUNTIME_PLATFORM

static void at_sync(void)
{
	g_syncs++;
	g_whole   = file_exists(in(PLACE "/bin/java")) && file_exists(in(PLACE "/lib/modules"));
	g_stamped = file_exists(in(PLACE "/.source"));
}

static void say(enum retro_log_level level, const char *fmt, ...)
{
	(void)level;
	if (!strncmp(fmt, "Unpacking", 9)) g_unpacks++;
}

static void put(const char *from, long when)
{
	char cmd[4096];
	struct utimbuf t = { when, when };

	snprintf(cmd, sizeof cmd, "cp '%s' '%s'", from, in("_" RUNTIME_PLATFORM RUNTIME_ARCHIVE_EXT));
	if (system(cmd) != 0 || utime(in("_" RUNTIME_PLATFORM RUNTIME_ARCHIVE_EXT), &t) != 0) { perror("put"); exit(1); }
}

/* What bin/java of the runtime in place says: its archive's letter, or 0 */
static int which(void)
{
	FILE *f = fopen(in(PLACE "/bin/java"), "r");
	int   c = f ? fgetc(f) : 0;

	if (f) fclose(f);
	return c;
}

static bool find(void)
{
	g_syncs = g_unpacks = 0;
	g_whole = g_stamped = false;
	return bundled_jre_find(g_sys, g_java, sizeof g_java, NULL, say);
}

static void is(bool ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) g_fails++;
}

int main(int argc, char **argv)
{
	char a[1024], b[1024], cut[1024];
	bool r;

	if (argc != 2) return 2;
	snprintf(a, sizeof a, "%s/a.tar.gz", argv[1]);
	snprintf(b, sizeof b, "%s/b.tar.gz", argv[1]);
	snprintf(cut, sizeof cut, "%s/cut.tar.gz", argv[1]);
	snprintf(g_sys, sizeof g_sys, "%s/sys", argv[1]);
	mkdir(g_sys, 0755);

	put(cut, 1000);
	r = find();
	is(!r && !file_exists(in(".tmp")), "no room and no runtime from before: none, and no part is left");

	put(a, 2000);
	r = find();
	is(r && which() == 'a' && !strcmp(g_java, in(PLACE "/bin/java")), "the first one is unpacked");
	is(g_syncs > 0 && g_whole && !g_stamped, "it is on the disk before its stamp is written");
	r = find();
	is(r && !g_unpacks && !g_syncs, "the next start unpacks nothing");

	put(cut, 3000);
	r = find();
	is(r && g_unpacks == 1 && which() == 'a', "a new archive and no room: the runtime from before");
	r = find();
	is(r && g_unpacks == 1, "and the start after tries the new one again");
	put(b, 4000);
	r = find();
	is(r && which() == 'b' && g_whole && !g_stamped, "with room it is unpacked, on the disk before its stamp");
	r = find();
	is(r && !g_unpacks, "and once");

	put(cut, 5000);
	unlink(in(PLACE "/.source"));
	r = find();
	is(!r, "one with no stamp, half removed or half written, is not used");
	put(a, 6000);
	r = find();
	is(r && which() == 'a', "and is replaced when there is room");

	printf(g_fails ? "freej2me-runtime-check: %d FAILED\n" : "freej2me-runtime-check: all hold\n", g_fails);
	return g_fails != 0;
}
