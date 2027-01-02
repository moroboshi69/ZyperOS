/* SPDX-License-Identifier: GPL-3.0-only */
/* The discs that an .m3u names go into the Dreamcast's drive, however the
 * list was made (mk/patches/flycast2021-m3u-lines.patch,
 * mk/flycast2021-discs-check.sh).
 *
 *   flycast2021-discs-check core.so folder
 *
 * It makes two empty disc images and one list after another in `folder`, and
 * loads each list as Diatom does. What is in the drive is what the core holds
 * open: a disc's tracks stay open as long as it is in (/proc/self/fd). */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "libretro.h"

#define ONE "Our Game (Disc 1)"
#define TWO "Our Game (Disc 2)"

static const struct { const char *what, *list, *text; } CASE[] = {
	{ "beside its discs", "Our Game/Our Game.m3u", ONE ".gdi\n" TWO ".gdi\n" },
	{ "beside their folder", "Our Game.m3u", "Our Game/" ONE ".gdi\nOur Game/" TWO ".gdi\n" },
	{ "the same from Windows, with backslashes", "Our Game.m3u", "Our Game\\" ONE ".gdi\r\nOur Game\\" TWO ".gdi\r\n" },
	{ "with .\\ before the folder", "Our Game.m3u", ".\\Our Game\\" ONE ".gdi\r\n.\\Our Game\\" TWO ".gdi" },
	{ "with a byte order mark", "Our Game/Our Game.m3u", "\xEF\xBB\xBF" ONE ".gdi\r\n" TWO ".gdi\r\n" },
	{ "with a mark before a comment", "Our Game/Our Game.m3u", "\xEF\xBB\xBF#EXTM3U\r\n" ONE ".gdi\r\n" TWO ".gdi\r\n" },
	{ "with blanks around the names", "Our Game/Our Game.m3u", " " ONE ".gdi \n\t" TWO ".gdi\t\n" },
	{ "with quotes, and a line with nothing in them", "Our Game.m3u", "\"Our Game/" ONE ".gdi\"\n\"\"\n\n\"Our Game/" TWO ".gdi\"\n" },
};

static int bad;
#define CHECK(ok, ...) do { bool ok_ = (ok); bad += !ok_; printf(ok_ ? "  ok   " : "  FAIL "); printf(__VA_ARGS__); printf("\n"); } while (0)

static const char *folder;
static struct retro_disk_control_ext_callback tray;

static void quiet(enum retro_log_level level, const char *fmt, ...) { (void)level; (void)fmt; }

static bool env(unsigned cmd, void *data)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = folder; return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
	case RETRO_ENVIRONMENT_SET_VARIABLES:
	case RETRO_ENVIRONMENT_SET_HW_RENDER: return true;
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		((struct retro_log_callback *)data)->log = quiet;
		return true;
	case RETRO_ENVIRONMENT_GET_DISK_CONTROL_INTERFACE_VERSION: *(unsigned *)data = 1; return true;
	case RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE:
		tray = *(struct retro_disk_control_ext_callback *)data;
		return true;
	default: return false;
	}
}

static void put(const char *name, const void *data, size_t n)
{
	char path[1024];
	FILE *f;

	snprintf(path, sizeof path, "%s/%s", folder, name);
	if (!(f = fopen(path, "wb")) || fwrite(data, 1, n, f) != n || fclose(f)) { perror(path); exit(2); }
}

/* A disc of a game's three tracks with nothing on them */
static void disc(const char *name)
{
	static const int START[3] = { 0, 450, 45000 }, KIND[3] = { 4, 0, 4 };
	static char empty[600 * 2352];
	char sheet[1024] = "3\n", file[256];
	int i;

	for (i = 0; i < 3; i++) {
		snprintf(file, sizeof file, "Our Game/%s track %d.bin", name, i + 1);
		put(file, empty, sizeof empty);
		snprintf(sheet + strlen(sheet), sizeof sheet - strlen(sheet), "%d %d %d 2352 \"%s track %d.bin\" 0\n",
		         i + 1, START[i], KIND[i], name, i + 1);
	}
	snprintf(file, sizeof file, "Our Game/%s.gdi", name);
	put(file, sheet, strlen(sheet));
}

/* The disc in the drive: 1, 2, 0 for none, by the tracks that are open */
static int in_drive(void)
{
	char at[64], file[1024];
	int fd, in = 0;
	ssize_t n;

	for (fd = 3; fd < 1024; fd++) {
		snprintf(at, sizeof at, "/proc/self/fd/%d", fd);
		if ((n = readlink(at, file, sizeof file - 1)) <= 0) continue;
		file[n] = '\0';
		if (strstr(file, ONE " track ")) in |= 1;
		if (strstr(file, TWO " track ")) in |= 2;
	}
	return in;
}

static bool (*load)(const struct retro_game_info *);

static bool core_opens(const char *so)
{
	void (*set_env)(retro_environment_t), (*init)(void);
	void *h = dlopen(so, RTLD_NOW);

	if (!h) { printf("%s\n", dlerror()); return false; }
	*(void **)&set_env = dlsym(h, "retro_set_environment");
	*(void **)&init = dlsym(h, "retro_init");
	*(void **)&load = dlsym(h, "retro_load_game");
	if (!set_env || !init || !load) { printf("no libretro core\n"); return false; }
	set_env(env);
	init();
	return true;
}

/* A game started: the disc that is in, 0 for none. With an empty drive and no
 * BIOS the core refuses the load, and with one it is the console's menu */
static int start(const char *name)
{
	char path[1024];
	struct retro_game_info game = { path, NULL, 0, NULL };

	snprintf(path, sizeof path, "%s/%s", folder, name);
	return load(&game) ? in_drive() : 0;
}

static int change_to(unsigned i)
{
	tray.set_eject_state(true);
	tray.set_image_index(i);
	tray.set_eject_state(false);
	return in_drive();
}

static void one_list(const char *what, const char *list, const char *text)
{
	int in;

	put(list, text, strlen(text));
	in = start(list);
	CHECK(in == 1, "a list %s: disc %d is in", what, in);
	if (!in) return;
	CHECK(tray.get_num_images() == 2, "  it has %u discs", tray.get_num_images());
	in = change_to(1);
	CHECK(in == 2, "  changed to the second: disc %d is in", in);
}

int main(int argc, char **argv)
{
	const size_t n = sizeof CASE / sizeof CASE[0];
	char path[1024];
	size_t i;
	int st;

	if (argc != 3) { fprintf(stderr, "usage: %s core.so folder\n", argv[0]); return 2; }
	folder = argv[2];
	snprintf(path, sizeof path, "%s/Our Game", folder);
	mkdir(path, 0755);
	snprintf(path, sizeof path, "%s/dc", folder);
	mkdir(path, 0755);
	disc(ONE);
	disc(TWO);
	/* A process for each, as the core was given no picture to draw and keeps
	 * what it has */
	for (i = 0; i < n; i++) {
		fflush(stdout);
		if (!fork()) {
			bad = 0;
			if (core_opens(argv[1])) one_list(CASE[i].what, CASE[i].list, CASE[i].text);
			else bad++;
			fflush(stdout);
			_exit(bad != 0);
		}
		wait(&st);
		if (!WIFEXITED(st)) printf("  FAIL the core died\n");
		bad += st != 0;
	}
	printf(bad ? "%d of %zu lists failed\n" : "ok: every list's discs go into the drive\n", bad, n);
	return bad != 0;
}
