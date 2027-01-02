/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-zypernet-gpu: a Nintendo 64 match of two handhelds that each have
 * a GPU (src/netplay.c). Two processes, each with the match's own code and a
 * stand-in core, and the bytes between them.
 *
 * The stand-in draws as Glide64 does: with its switch off, pixels of its own
 * GPU get into the console's memory, and no two of these GPUs agree. So a
 * match that goes on for some hundred frames was started with the switch on,
 * and with Glide64, the way a game alone is drawn.
 *
 * Usage: matchgpu-test DIR, a folder that only this user can enter */
#include "netplay.h"

#include <assert.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

enum { RAM = 8 * 1024 * 1024, FRAMES = 300 };

/* ---- the core, its GPU and its options ---- */
static uint8_t ram[RAM];
static bool same_memory, drawn_with_gpu, gpu_fails;
static unsigned frame;
static char plugin[32], rsp[32], deadzone[32];
static retro_input_state_t pad;

static void core_info(struct retro_system_info *i) { *i = (struct retro_system_info){ .library_name = "ParaLLEl N64" }; }
static void core_poll(retro_input_poll_t f) { (void)f; }
static void core_state(retro_input_state_t f) { pad = f; }
static void core_port(unsigned p, unsigned d) { (void)p; (void)d; }
static void *core_ram(unsigned id) { return id == RETRO_MEMORY_SYSTEM_RAM ? ram : NULL; }
static size_t core_size(unsigned id) { return id == RETRO_MEMORY_SYSTEM_RAM ? RAM : 0; }
static void core_same(bool on) { same_memory = on; }
static void core_run(void)
{
	for (unsigned p = 0; p < 2; p++)
		ram[p * 4096 + frame] = (uint8_t)pad(p, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B);
	if (drawn_with_gpu && !same_memory) memcpy(ram + 0x300000, &(pid_t){ getpid() }, sizeof(pid_t));
	frame++;
}

bool diatom_options_set(const char *key, const char *value)
{
	if (!strcmp(key, "parallel-n64-gfxplugin")) snprintf(plugin, sizeof plugin, "%s", value);
	if (!strcmp(key, "parallel-n64-rspplugin")) snprintf(rsp, sizeof rsp, "%s", value);
	if (!strcmp(key, "parallel-n64-astick-deadzone")) snprintf(deadzone, sizeof deadzone, "%s", value);
	return true;
}

bool diatom_core_start_verified(diatom_core *c, const struct retro_game_info *g)
{
	(void)c;
	drawn_with_gpu = !strcmp(plugin, "glide64") && !gpu_fails;
	return g->size == 4096;
}

bool diatom_hw_active(void) { return drawn_with_gpu; }
uint32_t diatom_env_input_state(void) { return 0; }
uint16_t diatom_env_local_pad(void) { return 0; }
uint16_t diatom_env_local_controls(int16_t *x, int16_t *y, int16_t *rx, int16_t *ry)
{
	*x = (int16_t)(frame * 7);
	*y = *rx = *ry = 0;
	return (uint16_t)(frame / 3 & 1);
}

/* ---- one handheld ---- */
struct side { bool gpu, has_switch, gpu_fails; diatom_match_end end; };

static int handheld(const struct side *s, unsigned seat, const char *way, const char *game)
{
	diatom_core core = {
		.get_system_info = core_info, .set_input_poll = core_poll, .set_input_state = core_state,
		.set_controller_port_device = core_port, .get_memory_data = core_ram, .get_memory_size = core_size,
		.run = core_run, .zn_same_memory = s->has_switch ? core_same : NULL,
	};

	gpu_fails = s->gpu_fails;
	if (diatom_match_open("n64", seat, way, game, game, s->gpu, NULL) && diatom_match_start(&core) &&
	    diatom_match_ready(60)) {
		assert(!strcmp(plugin, s->gpu ? "glide64" : "angrylion") && !strcmp(rsp, s->gpu ? "hle" : "cxd4"));
		assert(!strcmp(deadzone, "15"));
		while (frame < FRAMES && !diatom_match_over()) {
			if (!diatom_match_offered()) diatom_match_offer();
			if (diatom_match_look(true) == MATCH_RUN) diatom_match_run();
		}
	}
	if (diatom_match_over() == s->end && (s->end || frame == FRAMES)) return 0;
	fprintf(stderr, "p%u: the match ended with %d at frame %u, not with %d\n", seat + 1, diatom_match_over(), frame, s->end);
	return 1;
}

static int ways[2], listens[2];
static char names[2][PATH_MAX];

/* The bytes between the two, until both are gone */
static void wire(int a, int b)
{
	struct pollfd p[2] = { { a, POLLIN, 0 }, { b, POLLIN, 0 } };

	while (p[0].fd >= 0 || p[1].fd >= 0) {
		const int got = poll(p, 2, 20000);

		assert(got > 0);
		for (int i = 0; i < 2; i++) {
			char buf[4096];
			ssize_t n;

			if (p[i].fd < 0 || !p[i].revents) continue;
			n = read(p[i].fd, buf, sizeof buf);
			if (n > 0 && write(i ? a : b, buf, (size_t)n) == n) continue;
			if (n <= 0) {
				shutdown(i ? a : b, SHUT_WR);
				p[i].fd = -1;
			}
		}
	}
}

static int pass(const char *what, const struct side *a, const struct side *b, const char *game)
{
	pid_t pid[2];
	int bad = 0;

	for (int i = 0; i < 2; i++) {
		pid[i] = fork();
		assert(pid[i] >= 0);
		if (!pid[i]) _exit(handheld(i ? b : a, (unsigned)i, names[i], game));
		ways[i] = accept(listens[i], NULL, NULL);
		assert(ways[i] >= 0);
	}
	wire(ways[0], ways[1]);
	for (int i = 0; i < 2; i++) {
		int st;

		close(ways[i]);
		assert(waitpid(pid[i], &st, 0) == pid[i]);
		bad |= st != 0;
	}
	printf("N64 match, %s: %s\n", what, bad ? "FAILED" : "passed");
	fflush(stdout);
	return bad;
}

int main(int argc, char **argv)
{
	const struct side gpu = { .gpu = true, .has_switch = true }, none = { 0 };
	static const char cartridge[4096] = { (char)0x80, 0x37, 0x12, 0x40 };
	char dir[PATH_MAX], game[PATH_MAX + 16];
	struct side x = gpu, y = none;
	int bad = 0;
	FILE *f;

	if (argc != 2 || !realpath(argv[1], dir)) return 2;
	signal(SIGPIPE, SIG_IGN);
	snprintf(game, sizeof game, "%s/game.z64", dir);
	f = fopen(game, "wb");
	assert(f && fwrite(cartridge, 1, sizeof cartridge, f) == sizeof cartridge && !fclose(f));
	for (int i = 0; i < 2; i++) {
		struct sockaddr_un at = { .sun_family = AF_UNIX };

		assert((size_t)snprintf(at.sun_path, sizeof at.sun_path, "%s/%d-%d", dir, (int)getpid(), i) < sizeof at.sun_path);
		strcpy(names[i], at.sun_path);
		listens[i] = socket(AF_UNIX, SOCK_STREAM, 0);
		assert(listens[i] >= 0 && !bind(listens[i], (struct sockaddr *)&at, sizeof at) &&
		       !chmod(at.sun_path, 0600) && !listen(listens[i], 1));
	}
	bad |= pass("two GPUs", &gpu, &gpu, game);
	bad |= pass("two with none", &none, &none, game);
	x.end = y.end = MATCH_DIFFERS;
	bad |= pass("a GPU and none do not play together", &x, &y, game);
	x = (struct side){ .gpu = true, .end = MATCH_REFUSED };
	bad |= pass("a core that lets the pixels in is refused", &x, &x, game);
	x = (struct side){ .gpu = true, .has_switch = true, .gpu_fails = true, .end = MATCH_REFUSED };
	bad |= pass("a GPU that did not start is refused", &x, &x, game);
	return bad;
}
