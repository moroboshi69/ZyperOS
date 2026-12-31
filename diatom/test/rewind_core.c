/* A real core under the tape (src/rewind.h): a game played with random
 * buttons, gone back into at random moments, and the core's whole state there
 * compared with what it was the first time; and apart from it the game's own
 * memory and its picture, which are what a player could tell. A core may write
 * into a state what is not the game's (a host pointer, a count of its own).
 * ProSystem, PCSX ReARMed, PicoDrive and Beetle VB do not go on exactly as
 * before after any load of a state, this tape's or a plain one, so for them
 * fewer than all come out the same (measured 2026-12-29). By hand, for a core and a game
 * on the computer; no check runs it, as neither is in the repository.
 *
 *   rewind_core CORE GAME [FRAMES] [SYSTEM_DIR]
 *
 * Says how many landings were exact, and of what is kept: the state's size,
 * the tape's for the time played, and each cost on this computer. */
#include <dlfcn.h>
#include <unistd.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "libretro.h"
#include "rewind.h"

static void   (*c_init)(void), (*c_run)(void);
static bool   (*c_load)(const struct retro_game_info *), (*c_ser)(void *, size_t), (*c_unser)(const void *, size_t);
static size_t (*c_size)(void);
static const char *sysdir = ".";
static int   bpp = 2, pw, ph;
static size_t pp;
static const void *pic;
static uint32_t *sums, *rams, *pics;
static void *(*c_mem)(unsigned);
static size_t (*c_memn)(unsigned);
static uint16_t held;

static void logs(enum retro_log_level l, const char *f, ...) { (void)l; (void)f; }
static bool env(unsigned cmd, void *d)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)d = true; return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
		const enum retro_pixel_format f = *(enum retro_pixel_format *)d;

		bpp = f == RETRO_PIXEL_FORMAT_XRGB8888 ? 4 : 2;
		return true;
	}
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)d = sysdir; return true;
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)d)->log = logs; return true;
	default: return false;
	}
}
static void video(const void *p, unsigned w, unsigned h, size_t pitch) { if (p) { pic = p; pw = (int)w; ph = (int)h; pp = pitch; } }
static void sound1(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t sound(const int16_t *d, size_t n) { (void)d; return n; }
static void poll(void) {}
static int16_t input(unsigned port, unsigned dev, unsigned ix, unsigned id)
{
	int16_t v;

	if (rw_replaying()) return rw_replay_input();
	v = port || dev != RETRO_DEVICE_JOYPAD || ix ? 0 : id == RETRO_DEVICE_ID_JOYPAD_MASK ? (int16_t)held : id < 16 ? held >> id & 1 : 0;
	rw_input(v);
	return v;
}

static uint64_t now_us(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}
static size_t size(void *c) { (void)c; return c_size(); }
static bool take(void *c, void *to, size_t n) { (void)c; memset(to, 0, n); return c_ser(to, n); }
static bool put(void *c, const void *from, size_t n) { (void)c; return c_unser(from, n); }

static uint8_t *buf;
static size_t   cap;
static uint32_t whole(void)
{
	const size_t n = c_size();
	uint32_t h = 2166136261u;
	size_t i;

	if (n > cap) buf = realloc(buf, cap = n);
	memset(buf, 0, n);
	if (!c_ser(buf, n)) return 0;
	for (i = 0; i + 4 <= n; i += 4) { uint32_t v; memcpy(&v, buf + i, 4); h = (h ^ v) * 16777619u; }
	return h;
}

static uint32_t mix(uint32_t h, const void *p, size_t n)
{
	const uint8_t *b = p;

	while (n--) h = (h ^ *b++) * 16777619u;
	return h;
}
static uint32_t ram(void)
{
	void *p = c_mem(RETRO_MEMORY_SYSTEM_RAM);

	return p ? mix(2166136261u, p, c_memn(RETRO_MEMORY_SYSTEM_RAM)) : 0;
}
static uint32_t picture(void)
{
	uint32_t h = 2166136261u;
	int y;

	for (y = 0; pic && y < ph; y++) h = mix(h, (const uint8_t *)pic + (size_t)y * pp, (size_t)(pw * bpp));
	return h;
}

int main(int argc, char **argv)
{
	const rw_core core = { size, take, put, NULL, now_us };
	const long frames = argc > 3 ? atol(argv[3]) : 1500;
	struct retro_system_info si = { 0 };
	struct retro_system_av_info av = { 0 };
	struct retro_game_info gi = { 0 };
	long i, exact = 0, tries = 0, off = 0, runs = 0, same_ram = 0, same_pic = 0;
	double land_ms = 0, show_ms = 0, worst = 0;
	long shows = 0;
	rw_stats s;
	FILE *f;
	void *so;

	if (argc < 3 || !(so = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL))) { fprintf(stderr, "%s\n", argc < 3 ? "CORE GAME" : dlerror()); return 2; }
	if (argc > 4) sysdir = argv[4];
#define SYM(v, n) *(void **)&v = dlsym(so, n)
	{
		void (*p)(void *);

		SYM(p, "retro_set_environment"); p((void *)env);
		SYM(p, "retro_set_video_refresh"); p((void *)video);
		SYM(p, "retro_set_audio_sample"); p((void *)sound1);
		SYM(p, "retro_set_audio_sample_batch"); p((void *)sound);
		SYM(p, "retro_set_input_poll"); p((void *)poll);
		SYM(p, "retro_set_input_state"); p((void *)input);
	}
	SYM(c_init, "retro_init"); SYM(c_run, "retro_run"); SYM(c_load, "retro_load_game");
	SYM(c_ser, "retro_serialize"); SYM(c_unser, "retro_unserialize"); SYM(c_size, "retro_serialize_size");
	SYM(c_mem, "retro_get_memory_data"); SYM(c_memn, "retro_get_memory_size");
	c_init();
	{ void (*p)(struct retro_system_info *); SYM(p, "retro_get_system_info"); p(&si); }
	gi.path = argv[2];
	if (!si.need_fullpath && (f = fopen(argv[2], "rb"))) {
		void *d;

		fseek(f, 0, SEEK_END); gi.size = (size_t)ftell(f); rewind(f);
		d = malloc(gi.size);
		if (fread(d, 1, gi.size, f) != gi.size) return 2;
		gi.data = d;
		fclose(f);
	}
	if (!c_load(&gi)) { fprintf(stderr, "%s: refused the game\n", argv[1]); return 2; }
	{ void (*p)(struct retro_system_av_info *); SYM(p, "retro_get_system_av_info"); p(&av); }
	for (i = 0; i < 300; i++) { held = (uint16_t)(i % 60 < 5 ? 8 : 0); c_run(); }
	if (!rw_start(&core, 30, av.timing.fps, 48u << 20)) { printf("%s: no state\n", si.library_name); return 2; }
	sums = calloc((size_t)frames * 12 + 10, 4);
	rams = calloc((size_t)frames * 12 + 10, 4);
	pics = calloc((size_t)frames * 12 + 10, 4);
	srand(3);
	sums[0] = whole();
	for (tries = -1; tries < 40; tries++) {
		const long play = tries < 0 ? frames : 20 + rand() % 200;
		long at;
		int behind, k;
		uint64_t t0;

		for (i = 0; i < play; i++) {
			if (i % 7 == 0) held = (uint16_t)(rand() & 0x0ff3 & (rand() | 0x80));
			rw_frame_begin(1e9);
			pic = NULL;
			c_run();
			rw_frame_end(pic, pw, ph, pp, bpp);
			rams[rw_last()] = ram();
			pics[rw_last()] = picture();
			sums[rw_last()] = whole();
		}
		if (tries < 0) rw_figures(&s);
		if (!rw_hold()) { printf("%s: no hold\n", si.library_name); return 1; }
		at = rw_last() - 1 - rand() % (rw_last() - rw_first() < 1200 ? rw_last() - rw_first() - 1 : 1200);
		if (at < rw_first()) at = rw_first();
		for (i = rw_last(); i > at; i -= 4) {
			rw_pic p;

			t0 = now_us();
			rw_show(i, &p);
			show_ms += (double)(now_us() - t0) / 1000.0;
			shows++;
		}
		t0 = now_us();
		if (!rw_land(at, &behind)) { printf("%s: no landing\n", si.library_name); return 1; }
		pic = NULL;
		for (k = 0; k < behind; k++) { rw_replay(k); pic = NULL; c_run(); }
		rw_replay_end();
		{
			const double ms = (double)(now_us() - t0) / 1000.0;

			land_ms += ms;
			if (ms > worst) worst = ms;
		}
		if (behind) { runs++; same_ram += ram() == rams[at]; same_pic += picture() == pics[at]; }
		if (whole() == sums[at]) exact++; else off++;
	}
	printf("%-22s %2ld of %ld exact, run again: memory %ld, picture %ld of %ld | state %5zu KB, tape %5.1f MB for %2.0f s | take %.2f ms, pack %.2f, picture %.2f, land %.1f (%.1f)\n",
	       si.library_name, exact, exact + off, same_ram, same_pic, runs, s.state / 1024, (double)s.bytes / 1048576.0, (double)s.moments / av.timing.fps,
	       s.take_ms, s.pack_ms, show_ms / (double)shows, land_ms / (double)(exact + off), worst);
	fflush(stdout);
	_exit(off != 0);
}
