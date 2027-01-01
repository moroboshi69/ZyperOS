/* SPDX-License-Identifier: GPL-3.0-only */
/* Build against the ordinary libretro core. No game data or BIOS needed. */
#include "libretro.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern bool retro_zypernet_multiplayer(void);
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "mGBA detector failed line %d: %s\n", __LINE__, #c); exit(1); } } while (0)

static bool env(unsigned key, void *value)
{
	if (key == RETRO_ENVIRONMENT_GET_CAN_DUPE) *(bool *)value = true;
	return key == RETRO_ENVIRONMENT_GET_CAN_DUPE || key == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT;
}
static void video(const void *p, unsigned w, unsigned h, size_t pitch)
{
	(void)p; (void)w; (void)h; (void)pitch;
}
static size_t audio(const int16_t *p, size_t n) { (void)p; return n; }
static void poll(void) {}
static int16_t button(unsigned p, unsigned device, unsigned index, unsigned id)
{
	return !p && !index && device == RETRO_DEVICE_JOYPAD && id == RETRO_DEVICE_ID_JOYPAD_START;
}
static void run(void) { for (unsigned i = 0; i < 4; i++) retro_run(); }

/* Original ARM7 program. Set RCNT, write SIOCNT, immediately clear it,
 * mark WRAM so we know the code ran, then loop. A frame-end MMIO
 * snapshot cannot see the start. The Game Boy Player uses normal 32-bit. */
static void gba(unsigned rcnt, unsigned control, bool expected)
{
	unsigned char rom[16384] = { 0x2e, 0, 0, 0xea };
	const uint32_t words[] = {
		0xe3a00301, 0xe2802c01, 0xe3a04900 | (rcnt >> 14), 0xe1c243b4,
		0xe3a04a00 | (control >> 12), 0xe3844000 | (control & 255), 0xe1c242b8,
		0xe3a04000, 0xe1c242b8, 0xe3a01402, 0xe3a03042, 0xe5813000, 0xeafffffe
	};
	memcpy(rom + 0xa0, "ZYPER SIGNALZTST01", 18);
	rom[0xb2] = 0x96;
	rom[0xbd] = -25;
	for (unsigned i = 0xa0; i < 0xbd; i++) rom[0xbd] -= rom[i];
	memcpy(rom + 0xc0, words, sizeof words);
	struct retro_game_info g = { .path = "signal.gba", .data = rom, .size = sizeof rom };
	CHECK(retro_load_game(&g));
	CHECK(!retro_zypernet_multiplayer());
	run();
	CHECK(((uint8_t *)retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM))[0] == 0x42);
	CHECK(retro_zypernet_multiplayer() == expected);
	CHECK(!retro_zypernet_multiplayer());
	if (expected) {
		size_t n = retro_serialize_size();
		void *state = malloc(n);
		CHECK(n && state && retro_serialize(state, n));
		retro_reset();
		run();
		CHECK(retro_unserialize(state, n));
		CHECK(!retro_zypernet_multiplayer());
		run();
		CHECK(!retro_zypernet_multiplayer());
		free(state);
		retro_reset();
		run();
		CHECK(retro_zypernet_multiplayer());
		retro_reset();
		run();
		retro_reset();
		CHECK(!retro_zypernet_multiplayer());
		run();
	}
	retro_unload_game();
	CHECK(!retro_zypernet_multiplayer());
	printf("RCNT=%04x SIOCNT=%04x -> %s\n", rcnt, control, expected ? "start" : "none");
}

/* The printer's two-byte prefix on normal and fast GB serial. The
 * four header magic bytes are sufficient for mGBA to detect a GB ROM. */
static void gb(bool color)
{
	unsigned char rom[32768] = {0};
	const unsigned char serial[] = {
		0x3e,0x88,0xe0,0x01, 0x3e,color ? 0x83 : 0x81,0xe0,0x02,
		0xf0,0x02,0xcb,0x7f,0x20,0xfa, /* wait until SC bit 7 clears */
		0x3e,0x33,0xe0,0x01, 0x3e,color ? 0x83 : 0x81,0xe0,0x02,
		0x3e,0x42,0xea,0x00,0xc0,0x18,0xfe
	};
	memcpy(rom + 0x100, "\x00\xc3\x50\x01\xce\xed\x66\x66", 8);
	rom[0x143] = color ? 0xc0 : 0;
	for (unsigned i = 0x134; i < 0x14d; i++) rom[0x14d] -= rom[i] + 1;
	memcpy(rom + 0x150, serial, sizeof serial);
	struct retro_game_info g = { .path = color ? "probe.gbc" : "probe.gb", .data = rom, .size = sizeof rom };
	CHECK(retro_load_game(&g));
	run();
	CHECK(((uint8_t *)retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM))[0] == 0x42);
	CHECK(!retro_zypernet_multiplayer());
	retro_unload_game();
}

int main(void)
{
	retro_set_environment(env);
	retro_set_video_refresh(video);
	retro_set_audio_sample_batch(audio);
	retro_set_input_poll(poll);
	retro_set_input_state(button);
	retro_init();
	CHECK(!retro_zypernet_multiplayer());
	gba(0, 0x2003, false);      /* Multi selected but idle */
	gba(0, 0x0081, false);      /* normal 8 */
	gba(0, 0x1081, false);      /* normal 32 */
	gba(0, 0x3080, false);      /* UART */
	gba(0x8000, 0x2083, false); /* GPIO */
	gba(0xc000, 0x2083, false); /* Joy Bus */
	gba(0, 0x2083, true);
	gba(0, 0x6080, true);       /* Multi, IRQ */
	gb(false);
	gb(true);
	retro_deinit();
	puts("mGBA Multi SIO hint passed");
}
