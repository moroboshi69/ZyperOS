/* A rewind's picture (src/tapelook.h): its sizes, its speeds, a game's name,
 * and that no strength, size or moment of it reads or writes past a picture
 * (built with the address sanitizer). How it looks is the eye's to judge. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tapelook.h"

static int g_fail, g_pass;
static void ck(int cond, const char *what)
{
	if (cond) { g_pass++; return; }
	g_fail++;
	printf("  FAIL %s\n", what);
}
static void name(const char *path, int most, const char *want)
{
	char got[64];

	tape_name(path, got, sizeof got, most);
	if (strcmp(got, want)) printf("  \"%s\" gave \"%s\"\n", path, got);
	ck(!strcmp(got, want), want);
}

int main(void)
{
	static const int size[][2] = { { 1, 1 }, { 96, 64 }, { 160, 144 }, { 160, 102 }, { 240, 160 }, { 256, 224 }, { 320, 240 }, { 640, 480 }, { 224, 320 } };
	unsigned i, j, w;
	int ow, oh;

	for (i = 0; i < sizeof size / sizeof size[0]; i++)
		for (j = 2; j <= 4; j += 2) {
			const int W = size[i][0], H = size[i][1];
			uint8_t *px = malloc((size_t)(W * H) * j);
			bool all = true;

			memset(px, 0xff, (size_t)(W * H) * j);
			tape_begin();
			for (w = 0; w < 240; w++) {
				const tape_look l = { .k = (w % 9) / 8.0, .worn = (w % 7) / 6.0, .forward = w & 1, .slow = w % 5 == 0, .still = w % 10 ? 0 : 1000, .still_y = (w % 7) / 7.0, .slow_ms = (uint64_t)w * 40, .gone = (w % 11) / 10.0,
				                      .top = "REW <<", .under = "-0:17", .foot = "A GAME WITH A LONG NAME!" };
				const uint32_t *o = tape_draw(px, W, H, (size_t)W * (size_t)j, (int)j, &l, w * 50, &ow, &oh);

				all = all && o && ow % W == 0 && oh == H * (ow / W) && oh >= 200 && !(o[ow * oh - 1] >> 24);
			}
			ck(all, "a picture of every size, look and moment");
			free(px);
		}
	tape_free();

	ck(tape_speed(0) == 1.5 && tape_speed(1000) == 1.5, "1.5x for a second");
	ck(tape_speed(3000) == 4.0 && tape_speed(5500) == 6.0 && tape_speed(60000) == 6.0, "4x at 3 s, 6x from 5.5");
	ck(tape_worn(1.5) == 0.0 && tape_worn(6.0) == 1.0, "worn from 2.5x to 6x");

	name("/mnt/SDCARD/Roms/SNES/Donkey Kong Country (USA) (Rev 2).sfc", 24, "DONKEY KONG COUNTRY");
	name("Mega Man X (World) (Rev 1) (Mega Man X Legacy Collection).zip", 24, "MEGA MAN X");
	name("1943 - The Battle of Midway (USA).nes", 19, "1943");
	name("Wario Land 4.hive", 24, "WARIO LAND 4");
	name("A Very Long Name Of A Game.gb", 12, "A VERY LO...");
	name("Pok\xc3\xa9mon Red [!].gb", 24, "POKMON RED");
	name("", 24, "");
	printf("tapelook: %d passed, %d failed\n", g_pass, g_fail);
	return g_fail != 0;
}
