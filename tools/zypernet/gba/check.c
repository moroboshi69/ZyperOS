/* SPDX-License-Identifier: GPL-3.0-only */
/* Run once per seat. Compare the checkpoint logs from the two processes.
 * Each console must observe both serial replies, including its peer's keys. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libretro.h"

extern const void *retro_zypernet_screen(unsigned port, unsigned *w, unsigned *h, size_t *pitch);
extern void retro_zypernet_listen(unsigned port);
extern void retro_zypernet_audio(void (*cb)(const int16_t *, size_t));

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "link tick %u line %d: %s\n", tick, __LINE__, #x); exit(1); } } while (0)

enum { HOLD = 12 };
static unsigned tick, pictures, polls, samples, guest_samples, seat, bytes;
static bool gb, color, different;
static uint16_t pixel;
static const uint16_t masks[] = { 256, 1, 4, 8, 128, 64, 16, 32, 2048, 1024, 0 };

static bool environment(unsigned cmd, void *data)
{
	CHECK(cmd != RETRO_ENVIRONMENT_SHUTDOWN);
	return cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT && *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
}

static void poll_pad(void) { polls++; }

static unsigned key(unsigned player) { return (tick / HOLD + player) % 11; }

static int16_t button(unsigned port, unsigned device, unsigned index, unsigned id)
{
	CHECK(port < 2 && device == RETRO_DEVICE_JOYPAD && !index && id < 16);
	/* Start the GB probe from one port only. It exchanges the serial
	 * clock every 32 transfers, without changing input or screen seats. */
	if (gb) return port == (unsigned)color && id == RETRO_DEVICE_ID_JOYPAD_START && tick >= 10 && tick < 40;
	return !!(masks[key(port)] & (1u << id));
}

static size_t audio(const int16_t *pcm, size_t n)
{
	CHECK(pcm && n <= 2048);
	samples += (unsigned)n;
	return n;
}

static void guest(const int16_t *pcm, size_t n)
{
	CHECK(pcm && n <= 2048);
	guest_samples += (unsigned)n;
}

static void video(const void *pixels, unsigned w, unsigned h, size_t pitch)
{
	unsigned sw, sh;
	size_t stride;
	const void *cur = retro_zypernet_screen(seat, &sw, &sh, &stride);
	const void *other = retro_zypernet_screen(1 - seat, NULL, NULL, NULL);
	CHECK(pixels && w == (gb ? 160u : 240u) && h == (gb ? 144u : 160u) && pitch == 2 * w);
	CHECK(cur == pixels && other && other != cur && sw == w && sh == h && stride == pitch);
	if (!different && memcmp(cur, other, h * pitch)) different = true;
	memcpy(&pixel, pixels, 2);
	pictures++;
}

static uint16_t word(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t digest(const uint8_t *ram)
{
	uint32_t h = 2166136261u;
	for (size_t i = 0; i < 2 * bytes; i++) h = (h ^ ram[i]) * 16777619u;
	return h;
}

int main(int argc, char **argv)
{
	uint8_t rom[0x8000];
	CHECK(argc == 4);
	seat = (unsigned)atoi(argv[2]);
	unsigned frames = (unsigned)atoi(argv[3]);
	CHECK(seat < 2 && frames >= 240);
	color = !strcmp(strrchr(argv[1], '.'), ".gbc");
	gb = color || !strcmp(strrchr(argv[1], '.'), ".gb");
	bytes = gb ? 0x8000 : 0x48000;
	FILE *f = fopen(argv[1], "rb");
	size_t size = gb ? 0x8000 : 0x4000;
	CHECK(f && fread(rom, 1, size, f) == size && fclose(f) == 0);
	struct retro_game_info game = { .path = argv[1], .data = rom, .size = size, .meta = seat ? "zypernet:2" : "zypernet:1" };
	retro_set_environment(environment);
	retro_set_input_poll(poll_pad);
	retro_set_input_state(button);
	retro_set_video_refresh(video);
	retro_set_audio_sample_batch(audio);
	retro_init();
	CHECK(!retro_load_game(&(struct retro_game_info){ .data = rom, .size = 1 }));
	CHECK(retro_load_game(&game));
	CHECK(!retro_serialize_size() && !retro_get_memory_size(RETRO_MEMORY_SAVE_RAM));
	CHECK(retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM) == 2 * bytes);
	CHECK(!retro_zypernet_screen(2, NULL, NULL, NULL));
	retro_zypernet_audio(guest);
	uint32_t cold = digest(retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM));
	for (tick = 0; tick < frames; tick++) {
		if (tick == 60 || tick == 120) {
			seat = 1 - seat;
			retro_zypernet_listen(seat);
		}
		retro_run();
		CHECK(pictures == tick + 1 && polls == tick + 1);
		if (tick % HOLD != HOLD - 1) continue;
		const uint8_t *ram = retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
		unsigned expected[2] = { (1u << key(0)) & 1023, (1u << key(1)) & 1023 };
		for (unsigned i = 0; i < 2; i++) {
			const uint8_t *m = ram + bytes * i;
			if (gb) {
				/* tools/gblink-rom.py: BAD, internal and external OK. */
				CHECK(word(m + 0x10) == 0);
				if (tick >= 180) CHECK(word(m + 0xa) >= 16 && word(m + 0xe) >= 16);
				continue;
			}
			CHECK(word(m) == expected[i] && word(m + 6) == i);
			CHECK(word(m + 2) == expected[0] && word(m + 4) == expected[1]);
			CHECK((uint16_t)(tick + 1 - word(m + 8)) <= 1);
		}
		if (!gb) CHECK((pixel & 0x10) == (seat << 4));
		printf("%u %08x\n", tick + 1, digest(ram));
	}
	CHECK(different && samples > frames * 1090 && samples < frames * 1100);
	CHECK(guest_samples > frames * 1090 && guest_samples < frames * 1100);
	retro_zypernet_audio(NULL);
	retro_unload_game();
	CHECK(!retro_zypernet_screen(0, NULL, NULL, NULL));
	CHECK(!retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM));
	CHECK(retro_load_game(&game));
	CHECK(cold == digest(retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM)));
	retro_unload_game();
	retro_deinit();
	return 0;
}
