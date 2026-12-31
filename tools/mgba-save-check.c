/* A Game Boy and Game Boy Advance game's battery save across a resume, in a
 * built mGBA core (mk/mgba-save-check.sh).
 *
 * Diatom reads a game's save from the core's memory (RETRO_MEMORY_SAVE_RAM)
 * and writes it to the card, at the exit first the save and then the state
 * (diatom/src/save.c). mGBA keeps the save memory a state holds in a copy of
 * its own after a load, and puts it back once the game has written and then
 * paused for 15 frames. mk/patches/mgba-same-save.patch has it go on in the
 * real memory when the state's is the same; when it is not, as before.
 *
 * This loads the core the way Diatom does and plays small games it writes
 * itself. Each has a count in its battery memory, one more at each pass of
 * its loop while A is held, about once a frame, and never otherwise; the last
 * count is in work RAM too, and what the game reads back from its save.
 *
 *   mgba-save-check core.so [other.so]     every case, one line each
 *
 * Exit 0 when all hold. A line that starts with "flash bytes" is the hash of
 * a Flash game's save after a play with pauses, for another core's to be
 * compared with. With other.so, states cross between the two. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "libretro.h"

#define SAVE_MAX  0x20000u
#define STATE_MAX 0x100000u
#define ROM_MAX   0x40000u

/* The GBA games, assembled (ARM): the count at the save's start and near its end,
 * the Flash one in both its banks, the EEPROM one in each byte of its first
 * eight, by DMA as a game does it */
static const uint32_t GBA_SRAM[] = {
	0xE3A0040E, 0xE3A05402, 0xE3A06301, 0xE2866C01, 0xE2807C7F, 0xE5D01000, 0xE3A03A02, 0xE2533001,
	0x1AFFFFFD, 0xE5D02000, 0xE5C52002, 0xE1D623B0, 0xE3120001, 0x1AFFFFF7, 0xE2811001, 0xE5C01000,
	0xE5C71000, 0xE5C51000, 0xEAFFFFF2,
};

static const uint32_t GBA_FLASH[] = {
	0xE3A0040E, 0xE3A05402, 0xE3A06301, 0xE2866C01, 0xE2808C55, 0xE2888055, 0xE2809C2A, 0xE28990AA,
	0xE3A020AA, 0xE5C82000, 0xE3A02055, 0xE5C92000, 0xE3A020B0, 0xE5C82000, 0xE3A02000, 0xE5C02000,
	0xE5D01000, 0xE3A03A02, 0xE2533001, 0x1AFFFFFD, 0xE3A020AA, 0xE5C82000, 0xE3A02055, 0xE5C92000,
	0xE3A020B0, 0xE5C82000, 0xE3A02000, 0xE5C02000, 0xE5D02000, 0xE5C52002, 0xE1D623B0, 0xE3120001,
	0x1AFFFFEF, 0xE2811001, 0xE3A020AA, 0xE5C82000, 0xE3A02055, 0xE5C92000, 0xE3A020A0, 0xE5C82000,
	0xE5C01000, 0xE3A020AA, 0xE5C82000, 0xE3A02055, 0xE5C92000, 0xE3A020B0, 0xE5C82000, 0xE3A02001,
	0xE5C02000, 0xE3A020AA, 0xE5C82000, 0xE3A02055, 0xE5C92000, 0xE3A020A0, 0xE5C82000, 0xE5C01000,
	0xE5C51000, 0xEAFFFFD6,
};

static const uint32_t GBA_EEPROM[] = {
	0xE3A05402, 0xE3A06301, 0xE28680D4, 0xE2866C01, 0xE285AA01, 0xE3A0C40D, 0xEB000014, 0xE1A01002,
	0xE3A03A02, 0xE2533001, 0x1AFFFFFD, 0xEB00000F, 0xE5C52002, 0xE1D623B0, 0xE3120001, 0x1AFFFFF7,
	0xE2811001, 0xE20110FF, 0xEB000023, 0xE5C51000, 0xEAFFFFF2, 0xE5882000, 0xE5883004, 0xE3844102,
	0xE5884008, 0xE1A00000, 0xE1A00000, 0xE12FFF1E, 0xE1A0900E, 0xE1A0700A, 0xE3A00001, 0xE0C700B2,
	0xE0C700B2, 0xE3A00000, 0xE3A04007, 0xE0C700B2, 0xE2544001, 0x1AFFFFFC, 0xE1A0200A, 0xE1A0300C,
	0xE3A04009, 0xEBFFFFEA, 0xE1A0200C, 0xE1A0300A, 0xE3A04044, 0xEBFFFFE6, 0xE28A7008, 0xE3A02000,
	0xE3A04008, 0xE0D700B2, 0xE2000001, 0xE1802082, 0xE2544001, 0x1AFFFFFA, 0xE12FFF19, 0xE1A0900E,
	0xE1A0700A, 0xE3A00001, 0xE0C700B2, 0xE3A00000, 0xE3A04007, 0xE0C700B2, 0xE2544001, 0x1AFFFFFC,
	0xE3A03008, 0xE3A04007, 0xE1A00431, 0xE2000001, 0xE0C700B2, 0xE2544001, 0x5AFFFFFA, 0xE2533001,
	0x1AFFFFF7, 0xE3A00000, 0xE0C700B2, 0xE1A0200A, 0xE1A0300C, 0xE3A04049, 0xEBFFFFC5, 0xE12FFF19,
};

enum kind { GB1, GB5, GB3, ASRAM, AFLASH, AEEPROM, KINDS };
static const struct {
	const char *name, *file;
	size_t save, twin;    /* the save's bytes, and where the count is a second time */
} K[KINDS] = {
	[GB1]    = { "GB 8 KB",      "a.gb",  0x2000,  0 },
	[GB5]    = { "GB two banks", "b.gb",  0x8000,  0x2000 },
	[GB3]    = { "GB clock",     "c.gb",  0x8000,  0x2000 },
	[ASRAM]  = { "GBA SRAM",     "d.gba", 0x8000,  0x7F00 },
	[AFLASH] = { "GBA Flash",    "e.gba", 0x20000, 0x10000 },
	[AEEPROM] = { "GBA EEPROM",  "f.gba", 0x200,   7 },
};

static uint8_t rom[ROM_MAX];

static size_t make_gb(enum kind k)
{
	static const uint8_t logo[] = {
		0xCE,0xED,0x66,0x66,0xCC,0x0D,0x00,0x0B,0x03,0x73,0x00,0x83,0x00,0x0C,0x00,0x0D,
		0x00,0x08,0x11,0x1F,0x88,0x89,0x00,0x0E,0xDC,0xCC,0x6E,0xE6,0xDD,0xDD,0xD9,0x99,
		0xBB,0xBB,0x67,0x63,0x6E,0x0E,0xEC,0xCC,0xDD,0xDC,0x99,0x9F,0xBB,0xB9,0x33,0x3E };
	static const uint8_t code[] = {
		0xF3, 0x31,0xFE,0xDF,           /* di; ld sp,DFFE */
		0x3E,0x0A, 0xEA,0x00,0x00,      /* the battery RAM on */
		0xAF, 0xEA,0x00,0x40,           /* its bank 0 */
		0xEA,0x04,0xC0, 0x3E,0x01, 0xEA,0x04,0xC0,
#define LATCH0 15                       /* with a clock 6004, not C004: 0, then 1, and the clock is read, as such a */
#define LATCH1 20                       /* game does first. Until then a new save's clock has no time in it */
		0xFA,0x00,0xA0, 0x47,           /* b = the count */
#define PASS 25
		0x21,0x00,0x08,                 /* wait a little under a frame */
		0x2B, 0x7C, 0xB5, 0x20,0xFB,
		0xAF, 0xEA,0x00,0x40,           /* bank 0 */
		0xFA,0x00,0xA0, 0xEA,0x02,0xC0, /* C002 = the save's count */
		0x3E,0x10, 0xE0,0x00, 0xF0,0x00, 0xF0,0x00, 0xF0,0x00,
		0xCB,0x47,                      /* A held? */
		0x20,0x00,                      /* jr nz,PASS */
#define NOT_HELD 56
		0x04,
		0x78, 0xEA,0x00,0xA0,           /* the count in bank 0 */
		0x3E,0x01, 0xEA,0x00,0x40,
		0x78, 0xEA,0x00,0xA0,           /* and in bank 1 */
		0x78, 0xEA,0x00,0xC0,           /* C000 = the count */
		0x18,0x00,                      /* jr PASS */
	};
	unsigned sum = 0, i;
	uint8_t *c = rom + 0x150;

	memset(rom, 0xFF, 0x8000);
	memcpy(rom + 0x100, "\x00\xC3\x50\x01", 4);
	memcpy(rom + 0x104, logo, sizeof logo);
	memset(rom + 0x134, 0, 0x1C);
	memcpy(rom + 0x134, "ZYSAME", 6);
	rom[0x147] = k == GB1 ? 0x03 : k == GB5 ? 0x1B : 0x10;
	rom[0x149] = k == GB1 ? 2 : 3;
	rom[0x14A] = 1;
	memcpy(c, code, sizeof code);
	if (k == GB3) c[LATCH0] = c[LATCH1] = 0x60;
	c[NOT_HELD] = (uint8_t)(PASS - (NOT_HELD + 1));
	c[sizeof code - 1] = (uint8_t)(PASS - (int)sizeof code);
	for (i = 0x134; i < 0x14D; i++) sum += rom[i];
	rom[0x14D] = (uint8_t)(0u - sum - 25u);
	for (sum = 0, i = 0; i < 0x8000; i++) if (i != 0x14E && i != 0x14F) sum += rom[i];
	rom[0x14E] = sum >> 8;
	rom[0x14F] = sum;
	return 0x8000;
}

static size_t make_gba(enum kind k)
{
	const uint32_t *w = k == ASRAM ? GBA_SRAM : k == AFLASH ? GBA_FLASH : GBA_EEPROM;
	size_t n = k == ASRAM ? sizeof GBA_SRAM : k == AFLASH ? sizeof GBA_FLASH : sizeof GBA_EEPROM, i;
	unsigned sum = 0;

	memset(rom, 0, ROM_MAX);
	rom[0] = 0x2E; rom[3] = 0xEA;           /* b 0xC0 */
	memcpy(rom + 0xA0, "ZYSAME\0\0\0\0\0\0ZYSM00", 18);
	rom[0xB2] = 0x96;
	for (i = 0xA0; i < 0xBD; i++) sum += rom[i];
	rom[0xBD] = (uint8_t)(0u - sum - 0x19u);
	for (i = 0; i < n / 4; i++) {
		rom[0xC0 + 4 * i] = w[i];
		rom[0xC1 + 4 * i] = w[i] >> 8;
		rom[0xC2 + 4 * i] = w[i] >> 16;
		rom[0xC3 + 4 * i] = w[i] >> 24;
	}
	return ROM_MAX;
}

/* ---- the core, as Diatom has it ---- */

#define CORE(X) \
	X(retro_set_environment) X(retro_set_video_refresh) X(retro_set_audio_sample) \
	X(retro_set_audio_sample_batch) X(retro_set_input_poll) X(retro_set_input_state) \
	X(retro_init) X(retro_deinit) X(retro_load_game) X(retro_unload_game) X(retro_run) \
	X(retro_get_system_info) X(retro_get_memory_data) X(retro_get_memory_size) \
	X(retro_serialize_size) X(retro_serialize) X(retro_unserialize)
#define X(f) static __typeof__(f) *p_##f;
CORE(X)
#undef X

static const char *so;
static bool held;
static enum kind kind;
static uint8_t *mem;
static char why[400];

/* What lies on the card between two plays */
struct card { uint8_t save[SAVE_MAX]; bool there; uint8_t state[STATE_MAX]; size_t state_n; };

static void die(const char *fmt, ...)
{
	va_list a;

	va_start(a, fmt);
	vsnprintf(why, sizeof why, fmt, a);
	va_end(a);
	printf("NO: %s\n", why);
	fflush(stdout);
	_exit(1);
}

static void core_log(enum retro_log_level l, const char *fmt, ...) { (void)l; (void)fmt; }
static bool env(unsigned cmd, void *data)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = "/nowhere"; return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:   return true;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE:       *(bool *)data = true; return true;
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:  ((struct retro_log_callback *)data)->log = core_log; return true;
	default: return false;
	}
}
static void video(const void *d, unsigned w, unsigned h, size_t p) { (void)d; (void)w; (void)h; (void)p; }
static void audio1(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t audio(const int16_t *d, size_t f) { (void)d; return f; }
static void poll_(void) {}
static int16_t input(unsigned port, unsigned dev, unsigned i, unsigned id)
{
	return held && port == 0 && dev == RETRO_DEVICE_JOYPAD && i == 0 && id == RETRO_DEVICE_ID_JOYPAD_A;
}

static uint8_t work(int at) { return ((const uint8_t *)p_retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM))[at]; }

static void play(int frames, bool a)
{
	held = a;
	while (frames-- > 0) p_retro_run();
	held = false;
}

static void state_load(const struct card *c)
{
	if (!p_retro_unserialize(c->state, c->state_n)) die("the core refuses the state");
}

static void state_save(struct card *c)
{
	c->state_n = p_retro_serialize_size();
	if (!c->state_n || c->state_n > STATE_MAX) die("a state of %zu bytes", c->state_n);
	if (!p_retro_serialize(c->state, c->state_n)) die("the core makes no state");
}

static void start_in(const char *lib, const struct card *c, bool resume)
{
	struct retro_game_info g = { .path = K[kind].file, .data = rom };
	void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
	size_t n;

	if (!h) die("%s", dlerror());
#define X(f) if (!(p_##f = (__typeof__(f) *)dlsym(h, #f))) die("no " #f);
	CORE(X)
#undef X
	g.size = kind < ASRAM ? make_gb(kind) : make_gba(kind);
	p_retro_set_environment(env);
	p_retro_set_video_refresh(video);
	p_retro_set_audio_sample(audio1);
	p_retro_set_audio_sample_batch(audio);
	p_retro_set_input_poll(poll_);
	p_retro_set_input_state(input);
	p_retro_init();
	if (!p_retro_load_game(&g)) die("the core does not start %s", K[kind].name);
	mem = p_retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
	n = p_retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
	if (!mem || n < K[kind].save) die("%zu bytes of save memory, not %zu", n, K[kind].save);
	if (c && c->there) memcpy(mem, c->save, K[kind].save);
	if (resume) state_load(c);
	else play(20, false);
}
static void start(const struct card *c, bool resume) { start_in(so, c, resume); }

/* Diatom's way out: the save as it is in the core's memory, then the state */
static void leave(struct card *c)
{
	memcpy(c->save, mem, K[kind].save);
	c->there = true;
	state_save(c);
	p_retro_unload_game();
	p_retro_deinit();
}

/* The save has the game's last count, whole: a frame can end between the
 * save's write and the count's in work RAM, so one more is the same moment */
static void follows(const char *when)
{
	uint8_t w = work(0), a = mem[0], b = mem[K[kind].twin];

	if (a != w && a != (uint8_t)(w + 1)) die("%s: the save has %u, the game is at %u", when, a, w);
	if (b != a && (uint8_t)(b + 1) != a) die("%s: the save's two places have %u and %u", when, a, b);
}

static void untouched(const uint8_t *was, const char *when)
{
	size_t i;

	for (i = 0; i < K[kind].save; i++)
		if (mem[i] != was[i]) die("%s: byte %zu of the save was %u and is %u", when, i, was[i], mem[i]);
}

/* One play is one process, as a game is one Diatom session with its core
 * loaded anew: a play is a function run in a child, and the card is shared */
static struct card *A, *B;
static void in_child(void (*f)(void))
{
	pid_t p = fork();
	int st;

	if (p < 0) die("fork");
	if (!p) { f(); _exit(0); }
	if (waitpid(p, &st, 0) != p || !WIFEXITED(st)) die("the core died");
	if (WEXITSTATUS(st)) _exit(1);
}

/* ---- the plays ---- */

static void first_play(void)  { start(A, false); play(40, true); play(40, false); follows("a new game"); leave(A); }
/* Longer than any play of the older state after it: a game that went on in the
 * wrong save must not end on the number that save has */
static void newer_play(void)  { start(B, false); play(90, true); play(40, false); follows("a second start"); leave(B); }
static void busy_new(void)    { start(A, false); play(40, true); follows("a new game that never pauses"); leave(A); }
static void busy_resume(void)
{
	uint8_t was = A->save[0];

	start(A, true); play(60, true);
	if (work(0) == was) die("the game did not go on");
	follows("resumed, writing all the time"); leave(A);
}
static void quick_leave(void) { start(A, true); play(4, true); follows("left right after a save"); leave(A); }
static void pausing(void)     { start(A, true); play(4, true); play(40, false); follows("a save and a pause"); leave(A); }

/* A: the older save with its state; B: a newer save */
static void two_ages(void)
{
	in_child(first_play);
	*B = *A;
	in_child(newer_play);
	if (B->save[0] == A->save[0]) die("the two saves are one");
}
static void older_with_newer(void)
{
	struct card c = *A;

	memcpy(c.save, B->save, sizeof c.save);
	start(&c, true);
}

static void older_looked_at(void) { older_with_newer(); play(120, false); untouched(B->save, "an older state looked at"); }
static void older_busy(void)      { older_with_newer(); play(60, true); untouched(B->save, "an older state, writing all the time"); }
static void older_then_saved(void){ older_with_newer(); play(4, true); play(40, false); follows("an older state, a save and a pause"); }
static void write_then_load(void)
{
	static uint8_t was[SAVE_MAX];

	start(B, false); play(4, true);
	follows("a save"); memcpy(was, mem, sizeof was);
	state_load(A); play(60, false);
	untouched(was, "a state loaded right after a save");
}
static void one_byte(size_t at, const char *what)
{
	struct card c = *A;
	char s[80];

	c.save[at] ^= 0x5A;
	start(&c, true); play(120, false);
	snprintf(s, sizeof s, "only %s is another", what);
	untouched(c.save, s);
	play(30, true);
	untouched(c.save, s);
}
static void last_byte(void)  { one_byte(K[kind].save - 1, "the last byte"); }
static void first_byte(void) { one_byte(1, "the second byte"); }
static void loaded_twice(void)
{
	older_with_newer(); play(2, false); state_load(A); play(3, false);
	if (work(2) != A->save[0]) die("the game reads %u from its save, its state had %u", work(2), A->save[0]);
	play(60, true); untouched(B->save, "an older state loaded twice");
}
static void back_to_own(void)
{
	/* An older slot looked at, then the state that goes with the save */
	start(B, true); play(2, false); state_load(A); play(5, false); state_load(B); play(60, true);
	follows("back in the save's own state");
}
static void clock_kept(void)
{
	uint8_t *r;
	uint64_t t = 0;
	int i;

	start(A, true); play(4, true); play(40, false);
	follows("a game with a clock");
	r = p_retro_get_memory_data(RETRO_MEMORY_RTC);
	if (!r || r != mem + K[kind].save) die("the clock is not behind the save");
	for (i = 0; i < 4; i++) t |= (uint64_t)r[40 + i] << (8 * i);
	if (t + 60 < (uint64_t)time(NULL) || t > (uint64_t)time(NULL) + 60) die("the clock was written at %llu", (unsigned long long)t);
	if (r[0] > 59 || r[4] > 59 || r[8] > 23) die("the clock says %u:%u:%u", r[8], r[4], r[0]);
}
static void flash_bytes(void)
{
	uint64_t h = 0xcbf29ce484222325ull;
	size_t i;

	for (i = 0; i < K[kind].save; i++) h = (h ^ A->save[i]) * 0x100000001b3ull;
	printf("flash bytes %016llx, count %u ... ", (unsigned long long)h, A->save[0]);
	fflush(stdout);
}

static const char *other;
static void other_first(void) { start_in(other, A, false); play(40, true); play(40, false); leave(A); }
static void other_then(void)  { start_in(other, A, true); play(4, true); play(40, false); follows("this core's state in the other"); leave(A); }

/* ---- the cases ---- */

static void c_all_the_time(void) { in_child(busy_new); in_child(busy_resume); in_child(busy_resume); }
static void c_quick(void)        { in_child(first_play); in_child(quick_leave); in_child(quick_leave); }
static void c_pausing(void)      { in_child(first_play); in_child(pausing); in_child(pausing); }
static void c_looked_at(void)    { two_ages(); in_child(older_looked_at); }
static void c_older_busy(void)   { two_ages(); in_child(older_busy); }
static void c_older_saved(void)  { two_ages(); in_child(older_then_saved); }
static void c_dirty(void)        { two_ages(); in_child(write_then_load); }
static void c_bytes(void)        { in_child(first_play); in_child(last_byte); in_child(first_byte); }
static void c_twice(void)        { two_ages(); in_child(loaded_twice); }
static void c_back(void)         { two_ages(); in_child(back_to_own); }
static void c_clock(void)        { in_child(first_play); in_child(clock_kept); }
static void c_flash(void)        { in_child(first_play); in_child(pausing); in_child(pausing); flash_bytes(); }
static void c_cross(void)        { in_child(other_first); in_child(pausing); in_child(other_then); in_child(pausing); }

#define EACH  ((1u << KINDS) - 1)
static const struct { const char *id, *what; void (*f)(void); unsigned kinds; } CASES[] = {
	{ "always",   "resumed twice, a write each frame: in the save",        c_all_the_time, EACH },
	{ "quick",    "left right after a save: in the save",                  c_quick,        EACH },
	{ "pausing",  "a save and a pause: in the save",                       c_pausing,      EACH },
	{ "looked",   "an older state looked at: the save as it was",          c_looked_at,    EACH },
	{ "older",    "an older state, a write each frame: the save as it was", c_older_busy,  EACH },
	{ "saved",    "an older state, a save and a pause: in the save",       c_older_saved,  EACH },
	{ "dirty",    "a state loaded right after a save: the save as it was", c_dirty,        EACH },
	{ "bytes",    "one byte is another: the save as it was",               c_bytes,        EACH },
	{ "twice",    "an older state loaded twice: the save as it was",       c_twice,        EACH },
	{ "back",     "from an older state to the save's own: in the save",    c_back,         EACH },
	{ "clock",    "the clock behind the save is written",                  c_clock,        1u << GB3 },
	{ "flash",    "a Flash save's bytes",                                  c_flash,        1u << AFLASH },
	{ "cross",    "states cross between the two cores",                    c_cross,        EACH },
};

int main(int argc, char **argv)
{
	unsigned c, bad = 0, ran = 0;

	if (argc < 2) { fprintf(stderr, "mgba-save-check core.so [other.so]\n"); return 2; }
	so = argv[1];
	other = argc > 2 ? argv[2] : NULL;
	/* shared, so that a play's card is there for the next */
	A = mmap(NULL, 2 * sizeof *A, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (A == MAP_FAILED) return 2;
	B = A + 1;
	for (c = 0; c < sizeof CASES / sizeof CASES[0]; c++)
		for (kind = 0; kind < KINDS; kind++) {
			int st;
			pid_t p;

			if (!(CASES[c].kinds & (1u << kind)) || (CASES[c].f == c_cross && !other)) continue;
			memset(A, 0, 2 * sizeof *A);
			memset(A->save, 0xFF, SAVE_MAX);
			memset(B->save, 0xFF, SAVE_MAX);
			printf("%-8s %-13s %s ... ", CASES[c].id, K[kind].name, CASES[c].what);
			fflush(stdout);
			ran++;
			if (!(p = fork())) { alarm(60); CASES[c].f(); _exit(0); }
			if (p < 0 || waitpid(p, &st, 0) != p || !WIFEXITED(st) || WEXITSTATUS(st)) {
				bad++;
				if (WIFSIGNALED(st)) printf("NO: ended by signal %d\n", WTERMSIG(st));
			} else printf("ok\n");
			fflush(stdout);
		}
	printf("== %u cases, %u not held\n", ran, bad);
	return bad ? 1 : 0;
}
