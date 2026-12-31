/* What a libretro core leaves on the heap when it is opened, initialized, put
 * down and closed, as Diatom does with a core that runs one game per load
 * (one_game_per_load in diatom/src/core.c), ten times
 * (mk/core-init-leak-check.sh). With a game, each round plays its first
 * FRAMES frames; without one it only opens the core.
 *
 *   core-init-leak-check core.so [game]
 *
 * The first rounds may leave what the C library and the core's libraries keep
 * once; every round after them must leave less than LEFT. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include "libretro.h"

#define WARM 2
#define ROUNDS 10
#define FRAMES 300               /* Doom: into the title's first demo */
#define LEFT (64 * 1024)   /* bytes a round */

/* PrBoom logs without asking whether it may */
static void quiet(enum retro_log_level level, const char *fmt, ...) { (void)level; (void)fmt; }

static bool env(unsigned cmd, void *data)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = "/tmp"; return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:   return true;
	case RETRO_ENVIRONMENT_SET_VARIABLES:      return true;
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		((struct retro_log_callback *)data)->log = quiet;
		return true;
	default: return false;
	}
}

static void video(const void *data, unsigned w, unsigned h, size_t pitch)
{
	(void)data; (void)w; (void)h; (void)pitch;
}

static void sample(int16_t left, int16_t right) { (void)left; (void)right; }
static size_t samples(const int16_t *data, size_t frames) { (void)data; return frames; }
static void poll(void) { }
static int16_t input(unsigned port, unsigned device, unsigned index, unsigned id)
{
	(void)port; (void)device; (void)index; (void)id;
	return 0;
}

/* The game's first frames, then the game put down. False: it did not load */
static bool play(void *h, const char *path)
{
	void (*set_video)(retro_video_refresh_t), (*set_sample)(retro_audio_sample_t);
	void (*set_samples)(retro_audio_sample_batch_t), (*set_poll)(retro_input_poll_t);
	void (*set_input)(retro_input_state_t), (*run)(void), (*unload)(void);
	bool (*load)(const struct retro_game_info *);
	struct retro_game_info game = { path, NULL, 0, NULL };
	int i;

	*(void **)&set_video = dlsym(h, "retro_set_video_refresh");
	*(void **)&set_sample = dlsym(h, "retro_set_audio_sample");
	*(void **)&set_samples = dlsym(h, "retro_set_audio_sample_batch");
	*(void **)&set_poll = dlsym(h, "retro_set_input_poll");
	*(void **)&set_input = dlsym(h, "retro_set_input_state");
	*(void **)&load = dlsym(h, "retro_load_game");
	*(void **)&run = dlsym(h, "retro_run");
	*(void **)&unload = dlsym(h, "retro_unload_game");
	if (!set_video || !set_sample || !set_samples || !set_poll || !set_input || !load || !run || !unload) return false;
	set_video(video);
	set_sample(sample);
	set_samples(samples);
	set_poll(poll);
	set_input(input);
	if (!load(&game)) return false;
	for (i = 0; i < FRAMES; i++) run();
	unload();
	return true;
}

/* Bytes in use: the heap's, and the big blocks malloc maps on their own */
static long in_use(void)
{
	struct mallinfo m = mallinfo();

	return (long)(unsigned)m.uordblks + (long)(unsigned)m.hblkhd;
}

int main(int argc, char **argv)
{
	long at[ROUNDS];
	long each;
	int i;

	if (argc != 2 && argc != 3) { fprintf(stderr, "usage: %s core.so [game]\n", argv[0]); return 2; }
	for (i = 0; i < ROUNDS; i++) {
		void (*set_env)(retro_environment_t), (*init)(void), (*deinit)(void);
		void *h = dlopen(argv[1], RTLD_NOW);

		if (!h) { printf("  FAIL dlopen: %s\n", dlerror()); return 1; }
		*(void **)&set_env = dlsym(h, "retro_set_environment");
		*(void **)&init = dlsym(h, "retro_init");
		*(void **)&deinit = dlsym(h, "retro_deinit");
		if (!set_env || !init || !deinit) { printf("  FAIL not a libretro core\n"); return 1; }
		set_env(env);
		init();
		if (argc == 3 && !play(h, argv[2])) { printf("  FAIL %s does not load\n", argv[2]); return 1; }
		deinit();
		dlclose(h);
		at[i] = in_use();
		printf("  round %d: %ld bytes in use\n", i + 1, at[i]);
	}
	each = (at[ROUNDS - 1] - at[WARM - 1]) / (ROUNDS - WARM);
	printf("  %s %ld bytes left a round (less than %d allowed)\n", each < LEFT ? "ok  " : "FAIL", each, LEFT);
	return each >= LEFT;
}
