/* SPDX-License-Identifier: GPL-3.0-only */
/* See clipkeep.h. */
#include "clipkeep.h"

#include "../diatom/src/clipfile.h"
#include "db.h"
#include "platform.h"
#include "spawn.h"
#include "textadd.h"
#include "wdog.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#define KEY  "album.clipcores_told"
#define NAME 16                        /* a kept folder's, of the core's sum */

/* looked: the index was read for news since the last run ended */
static struct { bool owed, looked; long pid; } g = { .owed = true };
static char g_told[32 * 1024];

static void begin(void)
{
	char bin[1024];
	char *argv[] = { bin, "--keep-cores", (char *)(uintptr_t)P_CARD, (char *)(uintptr_t)P_ROOT, NULL };

	g.owed = false;
	snprintf(bin, sizeof bin, "%s/diatom", P_ROOT);
	if (access(bin, X_OK) != 0) return;
	g.pid = spawn_own(argv, NULL, NULL);
	if (g.pid > 0) return;
	g.pid = 0;
	fprintf(stderr, "clipkeep: %s did not start\n", bin);
}

static void ended(int status)
{
	g.pid = 0;
	g.looked = false;
	if (status) fprintf(stderr, "clipkeep: ended with %d\n", status);
}

void clipkeep_go(void)
{
	int status;

	if (g.pid) {
		if (spawn_ended(g.pid, &status)) ended(status);
	} else if (g.owed) {
		begin();
	}
}

void clipkeep_ask(void) { g.owed = true; }

void clipkeep_stop(void)
{
	if (!g.pid) return;
	kill((pid_t)g.pid, SIGKILL);
	(void)spawn_wait(g.pid);
	g.pid = 0;
	g.owed = true;
}

bool clipkeep_finish(void)
{
	if (!g.pid && !g.owed) return false;
	if (!g.pid) begin();
	if (!g.pid) return false;
	wdog_hold("the emulators a card's clips need");
	ended(spawn_wait(g.pid));
	wdog_release();
	return true;
}

/* One line of the index after another: false at its end */
typedef struct { FILE *f; char line[512], *field[5]; } kept_index;

static bool index_next(kept_index *x)
{
	while (x->f && fgets(x->line, sizeof x->line, x->f)) {
		char *s = x->line;
		int n = 0;

		s[strcspn(s, "\n")] = '\0';
		for (; s && n < 5; n++) {
			char *tab = strchr(s, '\t');

			if (tab) *tab = '\0';
			x->field[n] = s;
			s = tab ? tab + 1 : NULL;
		}
		if (n == 5 && strlen(x->field[0]) == NAME && strspn(x->field[0], "0123456789abcdef") == NAME && !strchr(x->field[1], '/')) return true;
	}
	if (x->f) fclose(x->f);
	x->f = NULL;
	return false;
}

static kept_index index_open(void)
{
	char p[1024];

	snprintf(p, sizeof p, "%s/userdata/clipcores/index", P_CARD);
	return (kept_index){ .f = fopen(p, "r") };
}

bool clipkeep_root(const char *file, const char *core, const char *version, char *root, size_t n)
{
	kept_index x = index_open();

	while (index_next(&x)) {
		char p[1200];

		if (strcmp(x.field[1], file) || strcmp(x.field[2], core) || strcmp(x.field[3], version)) continue;
		snprintf(root, n, "%s/userdata/clipcores/%s", P_CARD, x.field[0]);
		fclose(x.f);
		snprintf(p, sizeof p, "%s/cores/%s_libretro.so", root, file);
		return access(p, R_OK) == 0;
	}
	return false;
}

bool clipkeep_for(const char *path, char *root, size_t n)
{
	char meta[CLIP_META_MOST], file[64], core[128], version[128];

	return clip_meta(path, meta, sizeof meta) && clip_said(meta, "file", file, sizeof file) && clip_said(meta, "core", core, sizeof core) &&
	       clip_said(meta, "version", version, sizeof version) && clipkeep_root(file, core, version, root, n);
}

int clipkeep_news(void)
{
	kept_index x;
	int clips = 0;

	if (g.pid || g.owed || g.looked) return 0;
	g.looked = true;
	db_get_str(db_lib(), KEY, g_told, sizeof g_told, "");
	x = index_open();
	while (index_next(&x))
		if (!strstr(g_told, x.field[0])) clips += atoi(x.field[4]);
	return clips;
}

void clipkeep_told(void)
{
	size_t n = 0;
	kept_index x = index_open();

	g_told[0] = '\0';
	/* Those that are kept now, and no others: one let go and kept again is news */
	while (index_next(&x))
		if (!strstr(g_told, x.field[0]) && n + NAME + 2 < sizeof g_told) (void)text_addf(g_told, sizeof g_told, &n, "%s ", x.field[0]);
	if (!db_set_str(db_lib(), KEY, g_told)) fprintf(stderr, "clipkeep: what was said is not written down, and is said again after the next start\n");
}
