/* SPDX-License-Identifier: GPL-3.0-only */
/* Plays the ROM on a libretro core with no window and nothing to hear, and looks
 * into the console as it goes.
 *
 *   play CORE ROM SYM SCRIPT [FRAMES.rgb [SOUND.s16]]
 *
 * SCRIPT has a line a thing to do, `#` a note:
 *   to N                 run to frame N
 *   run N                run N frames
 *   pad P BUTTONS        hold these on controller P (1, 2): any of ABXYLRudlrsS, - for none
 *   until NAME VALUE N   run until a word of the game is VALUE, N frames at the most
 *   set NAME VALUE       write a word of the game
 *   is NAME VALUE        fail unless it is; also `min NAME VALUE` and `max NAME VALUE`
 *   print NAME           its value
 *   bot P 1 / bot P 0    a player that fetches holds controller P, or no longer
 *   card save FILE       what the battery keeps, to FILE; `card load FILE` puts it back
 *   shot FILE.ppm        the picture now
 *   hash                 a sum of the picture and of the console's memory
 *   record 1 / record 0  every picture from here to FRAMES.rgb and the sound to
 *                        SOUND.s16 (stereo, the core's rate), or no more
 * NAME is a name from SYM, with `+N` for bytes after it.
 *
 * On every frame it reads the sprites as the PPU will and counts them a line:
 * more than 32, or more than 34 tiles, and a console drops some. That may be a
 * burst's or a spark's and nothing else. It ends with the frames that came
 * late (the library's lag_frame_counter): none may. */
#include <dlfcn.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int g_format = 0;
static unsigned g_w, g_h;
static uint8_t g_rgb[512 * 480 * 3];
static uint16_t g_pad[2];
static FILE *g_record, *g_sound;
static bool g_on, g_failed;
static uint8_t *g_ram;
static unsigned g_frame, g_line_sprites, g_line_tiles, g_all_sprites, g_worst_frame, g_worst_line, g_slivers;
static uint8_t g_worst[544];             /* the sprites of that frame */

static void quiet(int level, const char *f, ...) { (void)level; (void)f; }
static bool env(unsigned cmd, void *data)
{
	static struct { void *log; } log = { (void *)quiet };
	switch (cmd) {
	case 10: g_format = *(int *)data; return true;                   /* SET_PIXEL_FORMAT */
	case 27: *(void **)data = log.log; return true;                  /* GET_LOG_INTERFACE */
	case 9: case 31: *(const char **)data = "/nonexistent"; return true;
	case 3: *(bool *)data = true; return true;                       /* GET_CAN_DUPE */
	default: return false;
	}
}
static void video(const void *p, unsigned w, unsigned h, size_t pitch)
{
	unsigned x, y;
	uint8_t *o = g_rgb;
	if (!p) return;
	g_w = w; g_h = h;
	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++, o += 3) {
			const uint8_t *q = (const uint8_t *)p + y * pitch;
			if (g_format == 1) { uint32_t v = ((const uint32_t *)q)[x]; o[0] = v >> 16; o[1] = v >> 8; o[2] = v; }
			else {
				unsigned v = ((const uint16_t *)q)[x], r, g, b;
				if (g_format == 2) { r = v >> 11; g = v >> 6 & 31; b = v & 31; }
				else { r = v >> 10 & 31; g = v >> 5 & 31; b = v & 31; }
				o[0] = r << 3 | r >> 2; o[1] = g << 3 | g >> 2; o[2] = b << 3 | b >> 2;
			}
		}
}
static void one(int16_t l, int16_t r) { if (g_on && g_sound) { fwrite(&l, 2, 1, g_sound); fwrite(&r, 2, 1, g_sound); } }
static size_t many(const int16_t *d, size_t n) { if (g_on && g_sound) fwrite(d, 4, n, g_sound); return n; }
static void poll(void) {}
static int16_t input(unsigned port, unsigned device, unsigned index, unsigned id)
{
	(void)index;
	if (port > 1 || (device & 255) != 1) return 0;
	if (id == 256) return (int16_t)g_pad[port];
	return id < 16 && g_pad[port] >> id & 1;
}

static char *g_sym;
static long look_up(const char *name);
/* The names a script or the player uses again and again, kept */
static long find(const char *name)
{
	static struct { char name[48]; long at; } known[64];
	static int n;
	for (int i = 0; i < n; i++) if (!strcmp(known[i].name, name)) return known[i].at;
	const long a = look_up(name);
	if (n < 64 && strlen(name) < sizeof known[0].name) { strcpy(known[n].name, name); known[n++].at = a; }
	return a;
}
static long look_up(const char *name)
{
	char want[80], *plus;
	size_t n;
	long extra = 0;
	snprintf(want, sizeof want, "%s", name);
	if ((plus = strchr(want, '+'))) { *plus = 0; extra = atol(plus + 1); }
	n = strlen(want);
	for (char *p = g_sym; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL)
		if (strlen(p) > 9 + n && p[8] == ' ' && !strncmp(p + 9, want, n) && (p[9 + n] == '\n' || p[9 + n] == '\r')) {
			const unsigned long a = strtoul(p, NULL, 16);
			if (a < 0x2000) return a + extra;
			if (a >> 17 == 0x7E0000 >> 17) return (a & 0x1FFFF) + extra;
			return ((a & 0xFFFF) < 0x2000 ? (long)(a & 0xFFFF) : -1) + extra;
		}
	fprintf(stderr, "play: no %s in the console's memory\n", name);
	exit(2);
}
static unsigned word(long a) { return g_ram[a] | g_ram[a + 1] << 8; }

static long g_oam, g_lag, g_fx_end;
/* The first 32 sprites of a line are the console's, and it takes their tiles
 * from the last of them to the first until it has 34. A sliver of a burst or
 * a spark may go, for a frame; nothing else */
static void left_out(const uint8_t *o, unsigned l)
{
	const bool was = g_failed;
	int in[32], n = 0, room = 34, i;
	for (i = 0; i < 128; i++) {
		const unsigned hi = o[512 + i / 4] >> (i % 4 * 2) & 3, size = hi & 2 ? 16 : 8;
		const int x = o[i * 4] - (hi & 1 ? 256 : 0);
		if (((l - o[i * 4 + 1]) & 255) >= size || (x <= -(int)size && x != -256)) continue;
		if (n < 32) in[n++] = i;
		else if (i * 4 >= (int)word(g_fx_end)) g_failed = true;
	}
	while (n-- > 0) {
		const unsigned hi = o[512 + in[n] / 4] >> (in[n] % 4 * 2) & 3;
		const int x = o[in[n] * 4] - (hi & 1 ? 256 : 0);
		for (int k = 0; k < (hi & 2 ? 16 : 8); k += 8) room -= x + k > -8 && x + k < 256;
		if (room < 0 && in[n] * 4 >= (int)word(g_fx_end)) g_failed = true;
	}
	if (g_failed && !was) fprintf(stderr, "  frame %u: a console leaves out more than a spark on line %u\n", g_frame, l);
	g_slivers++;
}
/* The sprites of the frame that comes, a line at a time */
static void lines(void)
{
	static uint8_t sprites[256], tiles[256];
	const uint8_t *o = g_ram + g_oam;
	unsigned n = 0;
	if (g_frame < 60) return;                /* the console's memory is not the game's yet */
	memset(sprites, 0, sizeof sprites);
	memset(tiles, 0, sizeof tiles);
	for (int i = 0; i < 128; i++) {
		const unsigned hi = o[512 + i / 4] >> (i % 4 * 2) & 3, size = hi & 2 ? 16 : 8, y = o[i * 4 + 1];
		int x = o[i * 4] - (hi & 1 ? 256 : 0);
		unsigned t = 0;
		if (x <= -(int)size && x != -256) continue;
		for (unsigned k = 0; k < size; k += 8) t += x + (int)k > -8 && x + (int)k < 256;
		n += y < 224;
		for (unsigned k = 0; k < size; k++) {
			const unsigned l = (y + k) & 255;
			if (l < 224) { sprites[l]++; tiles[l] += t; }
		}
	}
	for (int l = 0; l < 224; l++) {
		if (sprites[l] > 32 || tiles[l] > 34) left_out(o, l);
		if (sprites[l] > g_line_sprites) g_line_sprites = sprites[l];
		if (tiles[l] > g_line_tiles) { g_line_tiles = tiles[l]; g_worst_frame = g_frame; g_worst_line = l; memcpy(g_worst, o, sizeof g_worst); }
	}
	if (n > g_all_sprites) g_all_sprites = n;
}

/* Who shares the fullest line */
static void who(void)
{
	fprintf(stderr, "line %u of frame %u:\n", g_worst_line, g_worst_frame);
	for (int i = 0; i < 128; i++) {
		const unsigned hi = g_worst[512 + i / 4] >> (i % 4 * 2) & 3, size = hi & 2 ? 16 : 8;
		const uint8_t *o = g_worst + i * 4;
		if (((g_worst_line - o[1]) & 255) < size)
			fprintf(stderr, "  sprite %3d: %u at %d, %d, name %03x, palette %d, priority %d\n", i, size, o[0] - (hi & 1 ? 256 : 0), o[1], o[2] | (o[3] & 1) << 8, o[3] >> 1 & 7, o[3] >> 4 & 3);
	}
}

static uint16_t buttons(const char *s)
{
	static const char names[] = "BYsSudlrAXLR";      /* RetroPad's order: s SELECT, S START */
	uint16_t m = 0;
	for (; *s; s++) { const char *p = strchr(names, *s); if (p) m |= 1u << (p - names); }
	return m;
}
static void fail(int line, const char *f, ...)
{
	va_list a;
	va_start(a, f);
	fprintf(stderr, "  FAIL line %d, frame %u: ", line, g_frame);
	vfprintf(stderr, f, a);
	fputc('\n', stderr);
	va_end(a);
	g_failed = true;
}
static uint32_t sum(const uint8_t *p, size_t n)
{
	uint32_t h = 2166136261u;
	while (n--) h = (h ^ *p++) * 16777619u;
	return h;
}

/* A player: to the bubble that is nearest to him, along the meadow, up with
 * a jump, further up in his cape. The gold one is for both */
static bool g_bot[2];
static unsigned at(const char *name, int i) { return word(find(name) + i * 2); }
static uint16_t bot(int i)
{
	const int x = (int)at("dog_px", i), y = (int)at("dog_py", i), left = (int)at("dog_left", i), mode = (int)at("dog_mode", i);
	const int nose = i ? 22 : 14, top = i ? 30 : 21;
	int best = -1, far = 1 << 20, dx, dy;
	uint16_t m = 0;
	for (int b = 0; b < 3; b++) {
		if (!at("bub_on", b)) continue;
		dx = (int)at("bub_dx", b) - x; dy = (int)at("bub_dy", b) - y;
		if (dx * dx + dy * dy < far) { far = dx * dx + dy * dy; best = b; }
	}
	if (best < 0 || at("state", 0) != 2) return 0;
	dx = (int)at("bub_dx", best) - x; dy = (int)at("bub_dy", best) - (y - top);
	if (dx > (left ? 6 : nose + 4)) m |= buttons("r");
	else if (dx < (left ? -nose - 4 : -6)) m |= buttons("l");
	if (dy < -10 || mode != 0) {
		/* a jump, let go of only to fall on it */
		if (mode == 0) { if (g_frame & 1 && abs(dx) < 90) m |= buttons("B"); }
		else if (dy < 24) m |= buttons("B");
		if (mode == 2 && dy < -3) m |= buttons("u");
		if (mode == 2 && dy > 3) m |= buttons("d");
	}
	return m;
}

static void (*g_run)(void);
static void frame(void)
{
	for (int i = 0; i < 2; i++) if (g_bot[i]) g_pad[i] = bot(i);
	const unsigned late = g_frame > 60 ? word(g_lag) : 0;
	g_run();
	g_frame++;
	if (g_frame > 61 && word(g_lag) != late) fprintf(stderr, "  frame %u came late\n", g_frame);
	lines();
	if (g_on && g_record) fwrite(g_rgb, 3, g_w * g_h, g_record);
}

int main(int argc, char **argv)
{
	struct { const char *path; const void *data; size_t size; const char *meta; } game = { 0 };
	char text[512];
	FILE *f;
	void *h;
	long lag;
	int line = 0;
	struct timespec t0, t1;
	if (argc < 5) { fprintf(stderr, "play CORE ROM SYM SCRIPT [FRAMES.rgb [SOUND.s16]]\n"); return 2; }
	if (!(h = dlopen(argv[1], RTLD_NOW))) { fprintf(stderr, "%s\n", dlerror()); return 2; }
#define CORE(name, type) ((type)dlsym(h, name))
	for (int i = 2; i < 4; i++) {
		char *d;
		long n;
		if (!(f = fopen(argv[i], "rb"))) { perror(argv[i]); return 2; }
		fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
		d = calloc(1, (size_t)n + 1);
		if (fread(d, 1, (size_t)n, f) != (size_t)n) return 2;
		fclose(f);
		if (i == 2) { game.path = argv[i]; game.data = d; game.size = (size_t)n; } else g_sym = d;
	}
	if (argc > 5) g_record = fopen(argv[5], "wb");
	if (argc > 6) g_sound = fopen(argv[6], "wb");
	CORE("retro_set_environment", void (*)(void *))((void *)env);
	CORE("retro_set_video_refresh", void (*)(void *))((void *)video);
	CORE("retro_set_audio_sample", void (*)(void *))((void *)one);
	CORE("retro_set_audio_sample_batch", void (*)(void *))((void *)many);
	CORE("retro_set_input_poll", void (*)(void *))((void *)poll);
	CORE("retro_set_input_state", void (*)(void *))((void *)input);
	CORE("retro_init", void (*)(void))();
	if (!CORE("retro_load_game", bool (*)(const void *))(&game)) { fprintf(stderr, "play: the core refuses the ROM\n"); return 1; }
	CORE("retro_set_controller_port_device", void (*)(unsigned, unsigned))(0, 1);
	CORE("retro_set_controller_port_device", void (*)(unsigned, unsigned))(1, 1);
	g_run = CORE("retro_run", void (*)(void));
	g_ram = CORE("retro_get_memory_data", void *(*)(unsigned))(2);
	if (!g_ram) { fprintf(stderr, "play: the core shows no memory\n"); return 1; }
	g_oam = find("oamMemory");
	g_fx_end = find("fx_end");
	g_lag = lag = find("lag_frame_counter");
	clock_gettime(CLOCK_MONOTONIC, &t0);
	if (!(f = fopen(argv[4], "r"))) { perror(argv[4]); return 2; }
	while (fgets(text, sizeof text, f)) {
		char op[16] = "", name[240] = "", value[240] = "", most[16] = "";
		line++;
		if (sscanf(text, "%15s %239s %239s %15s", op, name, value, most) < 1 || op[0] == '#') continue;
		if (!strcmp(op, "to")) while (g_frame < (unsigned)atoi(name)) frame();
		else if (!strcmp(op, "run")) for (int n = atoi(name); n > 0; n--) frame();
		else if (!strcmp(op, "pad")) g_pad[atoi(name) - 1] = buttons(value);
		else if (!strcmp(op, "bot")) { const int i = atoi(name) - 1; g_bot[i] = atoi(value) != 0; if (!g_bot[i]) g_pad[i] = 0; }
		else if (!strcmp(op, "until")) {
			const long a = find(name);
			int n = atoi(most);
			while (word(a) != (unsigned)atoi(value) && n-- > 0) frame();
			if (n < 0) fail(line, "%s is %u, never %s in %s frames", name, word(a), value, most);
		} else if (!strcmp(op, "set")) { const long a = find(name); g_ram[a] = atoi(value); g_ram[a + 1] = atoi(value) >> 8; }
		else if (!strcmp(op, "is")) { const unsigned v = word(find(name)); if (v != (unsigned)atoi(value)) fail(line, "%s is %u, not %s", name, v, value); }
		else if (!strcmp(op, "min")) { const unsigned v = word(find(name)); if (v < (unsigned)atoi(value)) fail(line, "%s is %u, under %s", name, v, value); }
		else if (!strcmp(op, "max")) { const unsigned v = word(find(name)); if (v > (unsigned)atoi(value)) fail(line, "%s is %u, over %s", name, v, value); }
		else if (!strcmp(op, "print")) printf("%u %s %u\n", g_frame, name, word(find(name)));
		else if (!strcmp(op, "hash")) printf("%u picture %08x memory %08x\n", g_frame, sum(g_rgb, g_w * g_h * 3), sum(g_ram, 0x20000));
		else if (!strcmp(op, "record")) g_on = atoi(name) != 0;
		else if (!strcmp(op, "card")) {              /* card save|load FILE: what the battery keeps */
			uint8_t *kept = CORE("retro_get_memory_data", void *(*)(unsigned))(0);
			const size_t size = CORE("retro_get_memory_size", size_t (*)(unsigned))(0);
			FILE *c = fopen(value, *name == 's' ? "wb" : "rb");
			if (!kept || size != 2048 || !c) fail(line, "no battery of 2 KB, or no %s", value);
			if ((*name == 's' ? fwrite(kept, 1, size, c) : fread(kept, 1, size, c)) != size) fail(line, "%s is not 2 KB", value);
			fclose(c);
		}
		else if (!strcmp(op, "shot")) {
			FILE *o = fopen(name, "wb");
			if (!o) { perror(name); return 2; }
			fprintf(o, "P6 %u %u 255\n", g_w, g_h);
			fwrite(g_rgb, 3, g_w * g_h, o);
			fclose(o);
		} else { fprintf(stderr, "play: line %d: %s?\n", line, op); return 2; }
	}
	clock_gettime(CLOCK_MONOTONIC, &t1);
	if (word(lag)) fail(line, "%u frames came late", word(lag));
	if (g_slivers && g_failed) who();
	printf("%u frames of %u x %u in %.2f s, %u late; sprites: %u at once, a line %u of 32, tiles %u of 34 (frame %u), %u lines short of a spark\n", g_frame, g_w, g_h,
	       (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9, word(lag), g_all_sprites, g_line_sprites, g_line_tiles, g_worst_frame, g_slivers);
	if (g_record) fclose(g_record);
	if (g_sound) fclose(g_sound);
	return g_failed;
}
