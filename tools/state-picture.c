/* SPDX-License-Identifier: GPL-3.0-only */
/* The picture after a save state is loaded (make check-state-picture).
 *
 *   state-picture CORE.so PROGRAM [first] [OPTION=VALUE]
 *
 * A core can take a state, say it did, run on with its sound, and draw
 * nothing: Genesis Plus GX b9c2316 did for every Game Gear state, and no
 * check looked. So this plays PROGRAM (tools/state-picture-roms.py), saves
 * at two moments (one with the display off, in the programs that turn it
 * off), and holds every picture of the 300 frames after a load to the ones
 * the run that saved drew itself:
 *
 *   - loaded in a new process, before its first frame, as Continue does
 *   - loaded in the process that saved, as Load does
 *   - loaded twice, as Load and Undo Load do
 *   - reset after a load: the picture of a start comes, and moves
 *
 * "first": the first picture after a load may be another one, for a core
 * that shows what it drew the frame before. It is said when it happens.
 * Each case is a process of its own. */
#include <dlfcn.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "libretro.h"

#define FRAMES 300

typedef struct { uint64_t hash; int colors; } pic;

static struct {
	void *so;
	void (*init)(void), (*run)(void), (*reset)(void);
	bool (*load_game)(const struct retro_game_info *);
	size_t (*state_size)(void);
	bool (*save)(void *, size_t), (*load)(const void *, size_t);
} C;
static enum retro_pixel_format g_fmt = RETRO_PIXEL_FORMAT_0RGB1555;
static const char *g_opt;
static char g_val[64], g_dir[256];
static pic  g_now;

static void quiet(enum retro_log_level l, const char *f, ...) { (void)l; (void)f; }

static bool env(unsigned cmd, void *d)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: g_fmt = *(enum retro_pixel_format *)d; return true;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)d = g_dir; return true;
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)d)->log = quiet; return true;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)d = true; return true;
	/* What Diatom answers: picture and sound, no fast states */
	case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE: *(int *)d = 3; return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		struct retro_variable *v = d;
		size_t n = strlen(v->key);

		v->value = NULL;
		if (!g_opt || strncmp(g_opt, v->key, n) != 0 || g_opt[n] != '=') return false;
		snprintf(g_val, sizeof g_val, "%s", g_opt + n + 1);
		v->value = g_val;
		return true;
	}
	default: return false;
	}
}

static void video(const void *data, unsigned w, unsigned h, size_t pitch)
{
	uint32_t seen[8];
	int      n = 0;
	uint64_t x = 1469598103934665603ull ^ w ^ (uint64_t)h << 16;

	if (!data) return;      /* the same picture again */
	for (unsigned y = 0; y < h; y++)
		for (unsigned i = 0; i < w; i++) {
			const uint8_t *row = (const uint8_t *)data + y * pitch;
			uint32_t p = g_fmt == RETRO_PIXEL_FORMAT_XRGB8888
			             ? ((const uint32_t *)row)[i] & 0xffffff : ((const uint16_t *)row)[i];
			int k = 0;

			x = (x ^ p) * 1099511628211ull;
			while (k < n && seen[k] != p) k++;
			if (k == n && n < 8) seen[n++] = p;
		}
	g_now = (pic){ x, n };
}

static void sample(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t samples(const int16_t *d, size_t n) { (void)d; return n; }
static void poll(void) { }
static int16_t input(unsigned a, unsigned b, unsigned c, unsigned d)
{ (void)a; (void)b; (void)c; (void)d; return 0; }

static void *sym(const char *n)
{
	void *p = dlsym(C.so, n);

	if (!p) { printf("no %s\n", n); exit(2); }
	return p;
}
#define SET(name, f) do { void (*s)(__typeof__(f)); *(void **)&s = sym("retro_set_" name); s(f); } while (0)

static void start(const char *core, const char *rom)
{
	static struct retro_game_info g;
	struct retro_system_av_info av;
	void (*info)(struct retro_system_av_info *);
	FILE *f = fopen(rom, "rb");
	void *b;

	if (!f || !(C.so = dlopen(core, RTLD_NOW))) { printf("cannot open: %s\n", f ? dlerror() : rom); exit(2); }
	*(void **)&C.init = sym("retro_init");
	*(void **)&C.run = sym("retro_run");
	*(void **)&C.reset = sym("retro_reset");
	*(void **)&C.load_game = sym("retro_load_game");
	*(void **)&C.state_size = sym("retro_serialize_size");
	*(void **)&C.save = sym("retro_serialize");
	*(void **)&C.load = sym("retro_unserialize");
	*(void **)&info = sym("retro_get_system_av_info");
	SET("environment", &env);
	SET("video_refresh", &video);
	SET("audio_sample", &sample);
	SET("audio_sample_batch", &samples);
	SET("input_poll", &poll);
	SET("input_state", &input);
	C.init();
	fseek(f, 0, SEEK_END);
	g.size = (size_t)ftell(f);
	rewind(f);
	b = malloc(g.size);
	if (!b || fread(b, 1, g.size, f) != g.size) exit(2);
	fclose(f);
	g.path = rom;
	g.data = b;
	if (!C.load_game(&g)) { printf("the core refused %s\n", rom); exit(2); }
	info(&av);
}

static void run(int n, pic *out)
{
	for (int i = 0; i < n; i++) { C.run(); if (out) out[i] = g_now; }
}

/* Everything a case hands on: the state and the pictures after it */
typedef struct { size_t n; uint8_t *state; pic pics[FRAMES]; } shot;

static void put(const char *path, const shot *s)
{
	FILE *f = fopen(path, "wb");

	if (!f || fwrite(&s->n, sizeof s->n, 1, f) != 1 || fwrite(s->pics, sizeof s->pics, 1, f) != 1 ||
	    (s->n && fwrite(s->state, 1, s->n, f) != s->n) || fclose(f) != 0) exit(2);
}

static void get(const char *path, shot *s)
{
	FILE *f = fopen(path, "rb");

	if (!f || fread(&s->n, sizeof s->n, 1, f) != 1 || fread(s->pics, sizeof s->pics, 1, f) != 1) exit(2);
	s->state = malloc(s->n + 1);
	if (!s->state || fread(s->state, 1, s->n, f) != s->n) exit(2);
	fclose(f);
}

enum { PLAY, FRESH, SAME, TWICE, RESET };
static const char *const NAME[] = { "", "loaded in a new process", "loaded in the process that saved",
	"loaded twice", "reset after a load" };

static void one(int what, const char *core, const char *rom, int at, const char *in, const char *out)
{
	static shot s, had;

	start(core, rom);
	if (what == PLAY || what == SAME) run(at, NULL);
	if (what == PLAY) {
		s.n = C.state_size();
		s.state = calloc(1, s.n + 1);
		if (!s.n || !s.state || !C.save(s.state, s.n)) { printf("no state\n"); exit(2); }
		run(FRAMES, s.pics);
		put(out, &s);
		return;
	}
	get(in, &had);
	for (int i = what == TWICE ? 2 : 1; i > 0; i--) {
		if (what == SAME) run(40, NULL);
		if (!C.load(had.state, had.n)) { printf("the state was refused\n"); exit(2); }
		if (i == 2) run(40, NULL);
	}
	if (what == RESET) { run(40, NULL); C.reset(); }
	run(FRAMES, s.pics);
	put(out, &s);
}

static int apart(int what, const char *core, const char *rom, int at, const char *in, const char *out)
{
	pid_t p;
	int   st = 0;

	fflush(stdout);
	if ((p = fork()) == 0) { one(what, core, rom, at, in, out); fflush(stdout); _exit(0); }
	if (p < 0 || waitpid(p, &st, 0) != p) return 2;
	return WIFEXITED(st) ? WEXITSTATUS(st) : 3;
}

static int moves(const pic *p, int *flat)
{
	int n = 0;

	*flat = 0;
	for (int i = 0; i < FRAMES; i++) {
		if (i && p[i].hash != p[i - 1].hash) n++;
		if (p[i].colors < 2) ++*flat;
	}
	return n;
}

int main(int argc, char **argv)
{
	static const int AT[] = { 300, 190 };
	const char *base, *so;
	bool first = false;
	int  bad = 0;

	if (argc < 3) return 2;
	for (int i = 3; i < argc; i++) {
		if (!strcmp(argv[i], "first")) first = true;
		else g_opt = argv[i];
	}
	snprintf(g_dir, sizeof g_dir, "/tmp/state-picture.XXXXXX");
	if (!mkdtemp(g_dir)) return 2;
	so = strrchr(argv[1], '/') ? strrchr(argv[1], '/') + 1 : argv[1];
	base = strrchr(argv[2], '/') ? strrchr(argv[2], '/') + 1 : argv[2];
	printf("%s, %s%s%s\n", so, base, g_opt ? ", " : "", g_opt ? g_opt : "");
	for (int k = 0; k < 2; k++) {
		char play[300], got[300];
		shot a = { 0 };
		int  flat, rc, n;

		snprintf(play, sizeof play, "%s/play", g_dir);
		snprintf(got, sizeof got, "%s/got", g_dir);
		if ((rc = apart(PLAY, argv[1], argv[2], AT[k], NULL, play)) != 0) {
			printf("  FAIL the program does not play or save (%d)\n", rc);
			return 1;
		}
		get(play, &a);
		n = moves(a.pics, &flat);
		if (n < 100 || flat > 200) {
			printf("  FAIL saved at %d: the program's own picture is no test: %d changes, %d flat\n", AT[k], n, flat);
			return 1;
		}
		for (int what = FRESH; what <= RESET; what++) {
			shot b = { 0 };
			int  off = 0, from = 0, bflat;

			if ((rc = apart(what, argv[1], argv[2], AT[k], play, got)) != 0) {
				printf("  FAIL saved at %d, %s: it ended early (%d)\n", AT[k], NAME[what], rc);
				bad++;
				continue;
			}
			get(got, &b);
			n = moves(b.pics, &bflat);
			if (what == RESET) {
				bool ok = n >= 100 && bflat <= 200;

				printf("  %s saved at %d, %s: %d changes, %d of %d flat\n", ok ? "ok  " : "FAIL",
				       AT[k], NAME[what], n, bflat, FRAMES);
				bad += !ok;
				free(b.state);
				continue;
			}
			for (int i = 0; i < FRAMES; i++)
				if (a.pics[i].hash != b.pics[i].hash && !off++) from = i + 1;
			if (!off || (first && off == 1 && from == 1))
				printf("  ok   saved at %d, %s: the same %d pictures%s\n", AT[k], NAME[what], FRAMES,
				       off ? " but the first" : "");
			else {
				printf("  FAIL saved at %d, %s: %d of %d pictures differ, from frame %d; %d flat, %d when played\n",
				       AT[k], NAME[what], off, FRAMES, from, bflat, flat);
				bad++;
			}
			free(b.state);
		}
		free(a.state);
		unlink(play);
		unlink(got);
	}
	rmdir(g_dir);
	return bad != 0;
}
