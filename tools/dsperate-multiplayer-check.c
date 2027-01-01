/* SPDX-License-Identifier: GPL-3.0-only */
/* Check the ordinary DS core, including reuse by a resident frontend.
 * tools/zypernet/ds/rom.py supplies the two synthetic ARM7 cartridges. */
#include "libretro.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern bool retro_zypernet_multiplayer(void);

#define CHECK(test) do { if (!(test)) { \
	fprintf(stderr, "DS multiplayer check failed at %d: %s\n", __LINE__, #test); \
	exit(1); \
} } while (0)

static bool press_a;

static bool environment(unsigned cmd, void *data)
{
	(void)data;
	return cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT ||
	       cmd == RETRO_ENVIRONMENT_SET_VARIABLES ||
	       cmd == RETRO_ENVIRONMENT_SET_MEMORY_MAPS;
}

static void poll_pad(void) {}

static int16_t button(unsigned port, unsigned device, unsigned index, unsigned id)
{
	return press_a && !port && device == RETRO_DEVICE_JOYPAD &&
	       !index && id == RETRO_DEVICE_ID_JOYPAD_A;
}

static size_t audio(const int16_t *p, size_t n) { (void)p; return n; }

static void video(const void *p, unsigned w, unsigned h, size_t pitch)
{
	CHECK(p && w == 256 && h == 384 && pitch == 1024);
}

static void play(const char *path, bool host, bool generic)
{
	struct retro_game_info game = { .path = path };
	press_a = host || generic;
	CHECK(retro_load_game(&game));
	CHECK(!retro_zypernet_multiplayer());
	for (int i = 0; i < 12; i++) retro_run();
	const uint8_t *ram = retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
	uint32_t result;
	CHECK(ram && retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM) >= 0x10000c);
	/* The probe sends A without arming a beacon. The association
	 * host attempts CMD slots, all unanswered without a radio peer. */
	memcpy(&result, ram + 0x100008, sizeof result);
	if (generic) CHECK(result == 1);
	if (host) CHECK(result >= 1);
	CHECK(retro_zypernet_multiplayer() == host);
	if (host) {
		press_a = false;   /* reboot as an unassociated receiver */
		retro_reset();
		for (int i = 0; i < 8; i++) retro_run();
		CHECK(retro_zypernet_multiplayer());
	}
	retro_unload_game();
	CHECK(!retro_zypernet_multiplayer());
}

int main(int argc, char **argv)
{
	CHECK(argc == 3);
	retro_set_environment(environment);
	retro_set_input_poll(poll_pad);
	retro_set_input_state(button);
	retro_set_audio_sample_batch(audio);
	retro_set_video_refresh(video);
	retro_init();
	CHECK(!retro_zypernet_multiplayer());
	play(argv[1], false, true);
	play(argv[2], true, false);
	play(argv[2], false, false);
	play(argv[1], false, true);
	retro_deinit();
	puts("  ok   DS local multiplayer, generic traffic, idle receiver, reset and unload");
	return 0;
}
