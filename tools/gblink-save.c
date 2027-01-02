/* SPDX-License-Identifier: GPL-3.0-only */
/* Gambatte as it is, in front of the core of GBLINK_CORE, and what its game
 * has on the cartridge told to a file after each frame: what its save on the
 * card must be (tools/zypernet/link-desk.py). GBLINK_TOLD is the file: the
 * save's size, the frames run, and the save. */
#include <dlfcn.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "libretro.h"

static void *in_core(const char *name)
{
	static void *core;
	void *p;

	if (!core && !(core = dlopen(getenv("GBLINK_CORE"), RTLD_NOW | RTLD_LOCAL))) { puts(dlerror()); abort(); }
	if (!(p = dlsym(core, name))) { puts(dlerror()); abort(); }
	return p;
}

/* Each function of the core, as it has it */
#define PASS(R, name, args, call) \
	R name args { static R (*f) args; if (!f) *(void **)&f = in_core(#name); return f call; }
#define TELL(name, before, after) \
	void name(void) { static void (*f)(void); if (!f) *(void **)&f = in_core(#name); before; f(); after; }

PASS(void, retro_set_environment, (retro_environment_t f_), (f_))
PASS(void, retro_set_video_refresh, (retro_video_refresh_t f_), (f_))
PASS(void, retro_set_audio_sample, (retro_audio_sample_t f_), (f_))
PASS(void, retro_set_audio_sample_batch, (retro_audio_sample_batch_t f_), (f_))
PASS(void, retro_set_input_poll, (retro_input_poll_t f_), (f_))
PASS(void, retro_set_input_state, (retro_input_state_t f_), (f_))
PASS(void, retro_init, (void), ())
PASS(void, retro_deinit, (void), ())
PASS(unsigned, retro_api_version, (void), ())
PASS(void, retro_get_system_info, (struct retro_system_info *i), (i))
PASS(void, retro_get_system_av_info, (struct retro_system_av_info *i), (i))
PASS(void, retro_set_controller_port_device, (unsigned p, unsigned d), (p, d))
PASS(void, retro_reset, (void), ())
PASS(size_t, retro_serialize_size, (void), ())
PASS(bool, retro_serialize, (void *d, size_t n), (d, n))
PASS(bool, retro_unserialize, (const void *d, size_t n), (d, n))
PASS(void, retro_cheat_reset, (void), ())
PASS(void, retro_cheat_set, (unsigned i, bool on, const char *c), (i, on, c))
PASS(bool, retro_load_game, (const struct retro_game_info *g), (g))
PASS(bool, retro_load_game_special, (unsigned t, const struct retro_game_info *g, size_t n), (t, g, n))
PASS(unsigned, retro_get_region, (void), ())
PASS(void *, retro_get_memory_data, (unsigned id), (id))
PASS(size_t, retro_get_memory_size, (unsigned id), (id))
PASS(void, retro_zyperos_link_pause, (bool on), (on))
PASS(void, retro_zyperos_link_use, (int fd), (fd))

static void tell(void)
{
	static struct told { uint32_t size, frames; uint8_t save[0x8000]; } *told;
	const size_t n = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);

	if (!told) {
		const int fd = open(getenv("GBLINK_TOLD"), O_RDWR | O_CREAT, 0600);

		if (fd < 0 || ftruncate(fd, sizeof *told) || n > sizeof told->save) abort();
		told = mmap(NULL, sizeof *told, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		if (told == MAP_FAILED) abort();
		close(fd);
	}
	memcpy(told->save, retro_get_memory_data(RETRO_MEMORY_SAVE_RAM), n);
	told->size = (uint32_t)n;
	told->frames++;
}

TELL(retro_run, (void)0, tell())
TELL(retro_unload_game, tell(), (void)0)
