/* SPDX-License-Identifier: GPL-3.0-only */
/* The installer of a port's zip as the launcher starts it and says what it
 * did. See src/portzip.h. */
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "card2.h"
#include "card2_shelf.h"
#include "card2io.h"
#include "hare.h"
#include "hometoast.h"
#include "launch_screen.h"
#include "panel.h"
#include "platform.h"
#include "pminstall.h"
#include "portzip.h"
#include "portzip_run.h"
#include "shelfbuild.h"
#include "sys_menu.h"
#include "uisound.h"
#include "zyperdraw.h"

#define PZ_LOOK_MS 1000
/* Python takes a moment to start and take its lock */
#define PZ_START_MS 5000

static bool g_due = true;          /* the start's own reading */
static bool g_shelf;
static unsigned g_started;         /* when it was started here, 0 for not */
static long g_pid;                 /* ...and what was, for the moment before it has its lock */
static char g_name[128];           /* the port going in, "" for none said */

static void run_path(char *out, size_t n, const char *name)
{
	const char *dir = getenv("ZYPEROS_PORTZIP_DIR");      /* a check's own */

	snprintf(out, n, "%s/%s", dir && *dir ? dir : PM_STATUS_DIR, name);
}

void portzip_due(void)
{
	g_due = true;
}

bool portzip_shelf_due(void)
{
	bool due = g_shelf;

	g_shelf = false;
	return due;
}

bool portzip_busy(void)
{
	char p[LIB_PATH];
	bool busy;
	int fd;

	run_path(p, sizeof p, PZ_LOCK);
	if (g_pid > 0 && kill((pid_t)g_pid, 0) == 0) return true;
	g_pid = 0;
	if ((fd = open(p, O_RDONLY | O_CLOEXEC)) < 0) return false;
	busy = flock(fd, LOCK_SH | LOCK_NB) != 0;
	close(fd);
	return busy;
}

/* The lines not said yet, each its toast. Which were is in a file beside
 * them: a game played over the install ends this process, and the next one
 * says the rest. */
static void say_news(void)
{
	static struct timespec seen_at;
	static long seen = -1;
	char path[LIB_PATH], text[8192], buf[32];
	pz_line l[PZ_MAX];
	struct stat st;
	long last;
	FILE *f;
	int n;

	run_path(path, sizeof path, PZ_LINES);
	if (stat(path, &st) != 0) return;
#ifdef __APPLE__
	if (seen >= 0 && !memcmp(&st.st_mtimespec, &seen_at, sizeof seen_at)) return;
	seen_at = st.st_mtimespec;
#else
	if (seen >= 0 && !memcmp(&st.st_mtim, &seen_at, sizeof seen_at)) return;
	seen_at = st.st_mtim;
#endif
	if (!up_read(path, text, sizeof text)) return;
	run_path(path, sizeof path, PZ_SEEN);
	if (seen < 0) seen = up_read(path, buf, sizeof buf) ? strtol(buf, NULL, 10) : 0;
	n = pz_parse(text, seen, l, &last);
	for (int i = 0; i < n; i++) {
		char say[512], size[32];

		sys_menu_bytes(l[i].bytes, size, sizeof size);
		pz_text(&l[i], size, say, sizeof say);
		hometoast_say(TOASTART_SD, pz_tone(l[i].kind), say, false);
		snprintf(g_name, sizeof g_name, "%s", l[i].kind == PZ_INSTALLING ? l[i].name : "");
		if (l[i].kind == PZ_INSTALLED) g_shelf = true;
	}
	if (last == seen) return;
	seen = last;
	if ((f = fopen(path, "w"))) {
		fprintf(f, "%ld\n", seen);
		fclose(f);
	}
}

/* A zip there, or a note of an install cut off */
static bool any_in(const char *dir)
{
	bool any = false;
	struct dirent *e;
	DIR *d = opendir(dir);

	while (d && !any && (e = readdir(d))) {
		size_t len = strlen(e->d_name);

		any = !strcmp(e->d_name, PZ_NOTE) ||
		      (e->d_name[0] != '.' && len > 4 && !strcasecmp(e->d_name + len - 4, ".zip"));
	}
	if (d) closedir(d);
	return any;
}

static void start(app *a)
{
	char script[LIB_PATH], ports[LIB_PATH], into[LIB_PATH] = "", run[LIB_PATH], said[LIB_PATH];
	char *argv[] = { (char *)"/usr/bin/python3", (char *)"-I", script, (char *)"--ports", ports,
	                 (char *)"--into", into, (char *)"--run", run, (char *)"--said", said, NULL };
	const system_cfg *s = NULL;
	card2_state c2;

	for (int i = 0; i < sys_kept(a) && !s; i++)      /* Ports off the home too */
		if (!strcmp(a->sys.systems[i].core, PORT_CORE)) s = &a->sys.systems[i];
	snprintf(script, sizeof script, "%s/%s", P_ROOT, PZ_INSTALLER);
	if (!s || access(script, R_OK) != 0) return;
	snprintf(ports, sizeof ports, "%s/%s", P_ROMS, s->folder);
	/* The second card's Ports folder where PortMaster keeps its ports there,
	 * as launch.sh gives it to PortMaster */
	if (card2_offered() && card2_read(card2_state_path(), &c2))
		card2_pm_dir(db_dev(), &c2, card2_mount_path(), into, sizeof into);
	if (!any_in(ports) && !(into[0] && any_in(into))) return;
	if (into[0] && mkdir(into, 0755) != 0 && access(into, W_OK) != 0) into[0] = '\0';
	run_path(run, sizeof run, "");
	run[strlen(run) - 1] = '\0';
	snprintf(said, sizeof said, "%s/port-zips", P_SHARED);
	fprintf(stderr, "port zip: looking at the zips in %s\n", ports);
	g_pid = plat_spawn_detached_pid(argv, NULL, P_ROOT);
	g_started = plat_now_ms();
	if (!g_started) g_started = 1;
}

void portzip_tick(app *a)
{
	static unsigned at;
	unsigned t = plat_now_ms();

	/* The installer starts after the first frame, never beside it */
	if (!late_work_may()) return;
	if (at && t - at < PZ_LOOK_MS) return;
	at = t ? t : 1;
	say_news();
	if (g_started && t - g_started < PZ_START_MS) return;
	g_started = 0;
	/* Not beside itself or PortMaster's installer, and no file still on its
	 * way in: it stays due until then */
	if (!g_due || pm_installing() || hare_inflight() > 0) return;
	g_due = false;
	start(a);
}

bool portzip_refuses(const char *file)
{
	size_t len;
	pz_line l = { .kind = PZ_INSTALLING };
	char say[512];

	if (!portzip_busy()) return false;
	say_news();
	len = strlen(g_name);
	/* Looking at the zips and none going in yet: nothing to say, and a
	 * moment later PortMaster may */
	if (file && strcasecmp(file, PM_SCRIPT) &&
	    !(len && !strncasecmp(file, g_name, len) && !strcasecmp(file + len, ".sh")))
		return false;
	uisound_play(DS_SOUND_DENY);
	if (!len) return true;
	snprintf(l.name, sizeof l.name, "%s", g_name);
	pz_text(&l, "", say, sizeof say);
	hometoast_say(TOASTART_SD, pz_tone(l.kind), say, true);
	return true;
}
