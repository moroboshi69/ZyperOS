/* SPDX-License-Identifier: GPL-3.0-only */
/* A built Genesis Plus GX Beehive core, loaded and run as Diatom runs it, with
 * a Sega CD disc and boot ROMs this writes itself, no BIOS and no game needed
 * (mk/genesis_plus_gx_beehive-check.sh, which mk/build-small-cores.sh runs on
 * the core it builds, before it is installed).
 *
 *   gx-beehive-check core.so workdir disabled|4meg
 *
 * A boot ROM looks for a backup RAM cartridge as a game does, and leaves what
 * it found in the console's RAM: the cartridge's ID, and what is in its RAM
 * after a write there. Held:
 *
 *   - with "disabled", which src/coreopts.c gives every game, there is no
 *     cartridge: the ID reads 0xff, the RAM does not keep the write, and the
 *     game put down leaves no cartridge's file in Saves/;
 *   - with "4meg" there is one, its ID 6, its RAM keeps the write, and its
 *     file is there: the program does find a cartridge that is in.
 *
 *   gx-beehive-check core.so workdir save COUNT [restart]
 *
 * A boot ROM starts the CD unit's own 68000 on a program that saves in the
 * unit's backup RAM as a game does: it reads a count there, adds one, and
 * writes 256 bytes made from it. The save is loaded from
 * workdir/saves/disc.srm and written back to it by Diatom's own code
 * (diatom/src/save.c, compiled in). Held, on this core and on PicoDrive, so that a save
 * goes from one to the other:
 *
 *   - the core gives the frontend 8 KB of save for the disc, formatted when
 *     there is none on the card yet;
 *   - the game reads COUNT, what the last run left (0 the first time);
 *   - after it, all 8 KB are what was loaded with the game's own bytes
 *     changed, and no other, and so is the file: one that was longer (the
 *     next mode's) keeps its end;
 *   - "restart": an option that starts the console again in the middle of the
 *     game leaves the save there, and the game counts on from it.
 *
 *   gx-beehive-check picodrive.so workdir ramcart
 *
 * PicoDrive with its RAM cartridge on, whose save is 72 KB in the same
 * disc.srm: 8 KB it does not use, then the cartridge's 64. The first boot ROM
 * above writes its byte there. Held: the save is 72 KB, and after it the file
 * is what it was but for that byte. A pack played in between ("save") has the
 * first 8 KB and must leave the other 64.
 *
 * One core and one option a run: the core reads its options' first values
 * once. Exit 0 when all hold. */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../diatom/src/save.c"
#include "../diatom/test/savealone.h"

static char sysdir[512], savedir[512];
static const char *cart = "disabled";
static bool bios_on, changed, ramcart;

static void core_log(enum retro_log_level l, const char *fmt, ...)
{
	char line[512];
	va_list a;

	if (l < RETRO_LOG_WARN) return;
	va_start(a, fmt);
	vsnprintf(line, sizeof line, fmt, a);
	va_end(a);
	printf("    core: %s%s", line, strchr(line, '\n') ? "" : "\n");
}

static bool env(unsigned cmd, void *data)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *(const char **)data = sysdir; return true;
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:   *(const char **)data = savedir; return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		return *(const enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		((struct retro_log_callback *)data)->log = core_log;
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		struct retro_variable *v = data;

		if (!strcmp(v->key, "genesis_plus_gx_cart_size")) { v->value = cart; return true; }
		if (!strcmp(v->key, "picodrive_ramcart")) {
			v->value = ramcart ? "enabled" : "disabled";
			return true;
		}
		/* One of those that start the console again (libretro.c, reinit) */
		if (!strcmp(v->key, "genesis_plus_gx_bios")) {
			v->value = bios_on ? "enabled" : "disabled";
			return true;
		}
		return false;
	}
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*(bool *)data = changed;
		changed = false;
		return true;
	default: return false;
	}
}

static void video(const void *d, unsigned w, unsigned h, size_t p) { (void)d; (void)w; (void)h; (void)p; }
static void audio1(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t audio(const int16_t *d, size_t f) { (void)d; return f; }
static void poll_(void) {}
static int16_t input(unsigned a, unsigned b, unsigned c, unsigned d) { (void)a; (void)b; (void)c; (void)d; return 0; }

static int put(const char *path, const void *d, size_t n)
{
	FILE *f = fopen(path, "wb");

	if (!f || fwrite(d, 1, n, f) != n) return -1;
	return fclose(f);
}

/* The cartridge's boot ROM: the stack and the start in its first 8 bytes, and
 * at $200
 *
 *   move.b $400001,$FF0000    the cartridge's ID
 *   move.b #1,$700001         its RAM opened for writing
 *   move.b #$5A,$600001       a byte in its RAM
 *   move.b $600001,$FF0001    and what is there then
 *   move.b #$C3,$FF0002       done
 *   bra.s  *
 */
static const uint8_t vec[8] = { 0x00, 0xFF, 0xFE, 0x00, 0x00, 0x00, 0x02, 0x00 };

static int write_boot(const char *path)
{
	static const uint8_t code[] = {
		0x13, 0xF9, 0x00, 0x40, 0x00, 0x01, 0x00, 0xFF, 0x00, 0x00,
		0x13, 0xFC, 0x00, 0x01, 0x00, 0x70, 0x00, 0x01,
		0x13, 0xFC, 0x00, 0x5A, 0x00, 0x60, 0x00, 0x01,
		0x13, 0xF9, 0x00, 0x60, 0x00, 0x01, 0x00, 0xFF, 0x00, 0x01,
		0x13, 0xFC, 0x00, 0xC3, 0x00, 0xFF, 0x00, 0x02,
		0x60, 0xFE,
	};
	static uint8_t rom[128 * 1024];

	memcpy(rom, vec, sizeof vec);
	memcpy(rom + 0x200, code, sizeof code);
	return put(path, rom, sizeof rom);
}

/* The save's boot ROM. At $200, on the console's 68000:
 *
 *   move.b #2,$A12001         the CD unit's 68000 stopped, its RAM ours
 *   move.b #0,$A12002         and not write protected
 *   lea    $300,a0            512 bytes from $300 here
 *   lea    $20000,a1          to the start of its RAM
 *   move.w #255,d0
 * 1 move.w (a0)+,(a1)+
 *   dbra   d0,1
 *   move.b #1,$A12001         it runs
 * 2 move.b $A12020,d0         until it says it is done
 *   cmpi.b #$C3,d0
 *   bne.s  2
 *   move.b $A12021,$FF0000    the count it read
 *   move.b #$C3,$FF0002       done
 *   bra.s  *
 *
 * At $300, the unit's own: its stack and start, and at $400 ($100 there)
 *
 *   lea    $FE0081,a0         byte $40 of the backup RAM, one every two
 *   move.b (a0),d0
 *   move.b d0,$FF8021         the count, as it was
 *   addq.b #1,d0
 *   move.b d0,(a0)            one more
 *   lea    2(a0),a0
 *   move.w #254,d1
 * 3 addq.b #1,d0              and 255 bytes after it, each one more
 *   move.b d0,(a0)
 *   addq.l #2,a0
 *   dbra   d1,3
 *   move.b #$C3,$FF8020       done
 *   bra.s  *
 */
#define SAVED_AT 0x40
#define SAVED_N  256
static int write_save_boot(const char *path)
{
	static const uint8_t code[] = {
		0x13, 0xFC, 0x00, 0x02, 0x00, 0xA1, 0x20, 0x01,
		0x13, 0xFC, 0x00, 0x00, 0x00, 0xA1, 0x20, 0x02,
		0x41, 0xF9, 0x00, 0x00, 0x03, 0x00,
		0x43, 0xF9, 0x00, 0x02, 0x00, 0x00,
		0x30, 0x3C, 0x00, 0xFF,
		0x32, 0xD8,
		0x51, 0xC8, 0xFF, 0xFC,
		0x13, 0xFC, 0x00, 0x01, 0x00, 0xA1, 0x20, 0x01,
		0x10, 0x39, 0x00, 0xA1, 0x20, 0x20,
		0x0C, 0x00, 0x00, 0xC3,
		0x66, 0xF4,
		0x13, 0xF9, 0x00, 0xA1, 0x20, 0x21, 0x00, 0xFF, 0x00, 0x00,
		0x13, 0xFC, 0x00, 0xC3, 0x00, 0xFF, 0x00, 0x02,
		0x60, 0xFE,
	};
	static const uint8_t unit_vec[8] = { 0x00, 0x00, 0x50, 0x00, 0x00, 0x00, 0x01, 0x00 };
	static const uint8_t unit[] = {
		0x41, 0xF9, 0x00, 0xFE, 0x00, 0x81,
		0x10, 0x10,
		0x13, 0xC0, 0x00, 0xFF, 0x80, 0x21,
		0x52, 0x00,
		0x10, 0x80,
		0x41, 0xE8, 0x00, 0x02,
		0x32, 0x3C, 0x00, 0xFE,
		0x52, 0x00,
		0x10, 0x80,
		0x54, 0x88,
		0x51, 0xC9, 0xFF, 0xF8,
		0x13, 0xFC, 0x00, 0xC3, 0x00, 0xFF, 0x80, 0x20,
		0x60, 0xFE,
	};
	static uint8_t rom[128 * 1024];

	memcpy(rom, vec, sizeof vec);
	memcpy(rom + 0x200, code, sizeof code);
	memcpy(rom + 0x300, unit_vec, sizeof unit_vec);
	memcpy(rom + 0x400, unit, sizeof unit);
	return put(path, rom, sizeof rom);
}

/* What that program makes of a save that had `count` in it */
static void play(uint8_t *save, uint8_t count)
{
	int i;

	for (i = 0; i < SAVED_N; i++) save[SAVED_AT + i] = (uint8_t)(count + 1 + i);
}

/* An American Sega CD disc of 300 empty sectors but for its first line */
static int write_disc(const char *path)
{
	static uint8_t iso[300 * 2048];

	memcpy(iso, "SEGADISCSYSTEM  ", 16);
	iso[0x20b] = 0x7a;
	return put(path, iso, sizeof iso);
}

/* disc.srm as it is on the card: its length, 0 for none */
#define FILE_MAX 0x12000
static size_t card(const char *srm, uint8_t *b)
{
	FILE *f = fopen(srm, "rb");
	size_t n;

	if (!f) return 0;
	n = fread(b, 1, FILE_MAX, f);
	fclose(f);
	return n;
}

/* The files in Saves/ that a cartridge is kept in */
static int cart_files(void)
{
	struct dirent *e;
	DIR *d = opendir(savedir);
	int n = 0;

	while (d && (e = readdir(d)))
		if (strstr(e->d_name, "cart")) { printf("    Saves/%s\n", e->d_name); n++; }
	if (d) closedir(d);
	return n;
}

int main(int argc, char **argv)
{
	static uint8_t want[FILE_MAX], now[FILE_MAX];
	char path[600], srm[600];
	uint8_t *save;
	void *h;
	diatom_core dc = { 0 };
	size_t n = 0, was;
	struct retro_game_info game;
	struct retro_system_info si;
	const uint8_t *ram;
	uint8_t id, kept, done;
	int i, in, saving, count = 0;

	saving = argc >= 5 && !strcmp(argv[3], "save");
	ramcart = argc == 4 && !strcmp(argv[3], "ramcart");
	if (saving ? argc > 6 || (argc == 6 && strcmp(argv[5], "restart"))
	           : argc != 4 || (!ramcart && strcmp(argv[3], "disabled") && strcmp(argv[3], "4meg"))) {
		fprintf(stderr, "usage: %s core.so workdir disabled|4meg\n"
		                "       %s core.so workdir save COUNT [restart]\n"
		                "       %s picodrive.so workdir ramcart\n", argv[0], argv[0], argv[0]);
		return 2;
	}
	if (saving) count = atoi(argv[4]);
	else if (ramcart) {}
	else cart = argv[3];
	in = !strcmp(cart, "4meg");
	snprintf(sysdir, sizeof sysdir, "%s/system", argv[2]);
	snprintf(savedir, sizeof savedir, "%s/saves", argv[2]);
	mkdir(sysdir, 0755);
	mkdir(savedir, 0755);
	snprintf(path, sizeof path, "%s/bios_CD_U.bin", sysdir);
	if (saving ? write_save_boot(path) : write_boot(path)) { perror(path); return 2; }
	snprintf(srm, sizeof srm, "%s/disc.srm", savedir);
	snprintf(path, sizeof path, "%s/disc.iso", argv[2]);
	if (write_disc(path)) { perror(path); return 2; }

	h = dlopen(argv[1], RTLD_NOW);
	if (!h) { printf("  FAIL dlopen: %s\n", dlerror()); return 1; }
#define SYM(ret, name, args) ret (*name)args = (ret (*)args)dlsym(h, #name); \
	if (!name) { printf("  FAIL no %s in the core\n", #name); return 1; }
	SYM(void, retro_set_environment, (retro_environment_t))
	SYM(void, retro_set_video_refresh, (retro_video_refresh_t))
	SYM(void, retro_set_audio_sample, (retro_audio_sample_t))
	SYM(void, retro_set_audio_sample_batch, (retro_audio_sample_batch_t))
	SYM(void, retro_set_input_poll, (retro_input_poll_t))
	SYM(void, retro_set_input_state, (retro_input_state_t))
	SYM(void, retro_get_system_info, (struct retro_system_info *))
	SYM(void, retro_init, (void))
	SYM(bool, retro_load_game, (const struct retro_game_info *))
	SYM(void, retro_run, (void))
	SYM(void, retro_unload_game, (void))
	SYM(void, retro_deinit, (void))
	SYM(void *, retro_get_memory_data, (unsigned))
	SYM(size_t, retro_get_memory_size, (unsigned))

	retro_set_environment(env);
	retro_set_video_refresh(video);
	retro_set_audio_sample(audio1);
	retro_set_audio_sample_batch(audio);
	retro_set_input_poll(poll_);
	retro_set_input_state(input);
	retro_init();
	retro_get_system_info(&si);
	if (saving) {
		printf("%s, a Sega CD disc, its save's count %d\n", si.library_name, count);
	} else if (ramcart) {
		printf("%s, a Sega CD disc, its RAM cartridge on\n", si.library_name);
	} else {
		printf("%s %s, a Sega CD disc, the cartridge %s\n", si.library_name, si.library_version, cart);
		check(!strcmp(si.library_name, "Genesis Plus GX Beehive"),
		      "it names itself \"%s\", as src/corestate.c keeps it", si.library_name);
	}

	memset(&game, 0, sizeof game);
	game.path = path;
	if (!retro_load_game(&game)) { printf("  FAIL the core did not load the disc\n"); return 1; }
	ram = retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
	if (!ram) { printf("  FAIL no RAM from the core\n"); return 1; }
	/* The save as Diatom loads it, and below as it writes it back */
	dc.get_memory_data = retro_get_memory_data;
	dc.get_memory_size = retro_get_memory_size;
	was = card(srm, want);
	if (saving || ramcart) {
		n = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
		save = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
		check(save && n == (ramcart ? 0x12000 : 0x2000), "the disc's save is the frontend's, %zu bytes", n);
		if (fails) return 1;
		if (!was && saving)
			check(!memcmp(save + 0x1fe0, "SEGA_CD_ROM", 11), "none on the card: an empty one, formatted");
		diatom_save_init(&dc, savedir, path);
		if (was)
			check(!memcmp(save, want, was < n ? was : n), "disc.srm loaded, %zu bytes of its %zu",
			      was < n ? was : n, was);
		memcpy(want, save, n);
	}
	if (ramcart) {
		for (i = 0; i < 10; i++) retro_run();
		check(ram[3] == 0xC3, "the boot ROM ran to its end");
		check(ram[0] == 0x5A, "the cartridge's RAM keeps a write: %02x", ram[0]);
		want[0x2000] = 0x5A;
	}
	if (saving) {
		for (i = 0; i < 10; i++) retro_run();
		check(ram[3] == 0xC3, "the boot ROM ran to its end");
		check(ram[1] == count, "the game finds %d in its save, not %d", count, ram[1]);
		play(want, (uint8_t)count);
		check(!memcmp(want, save, n), "all 8 KB are as loaded but for what the game saved");
		if (argc == 6) {
			bios_on = changed = true;
			for (i = 0; i < 10; i++) retro_run();
			check(ram[3] == 0xC3 && ram[1] == count + 1,
			      "the console started again, and the game finds %d, not %d", count + 1, ram[1]);
			play(want, (uint8_t)(count + 1));
			check(!memcmp(want, save, n), "and all 8 KB are still the save");
		}
	}
	if (saving || ramcart) {
		diatom_save_shutdown();
		if (was < n) was = n;
		check(card(srm, now) == was && !memcmp(now, want, was),
		      "disc.srm written: %zu bytes, as it was but for what the game saved", was);
		retro_unload_game();
		retro_deinit();
		return fails != 0;
	}
	for (i = 0; i < 10; i++) retro_run();
	/* The 68000's bytes as the core keeps them, each pair turned round */
	id = ram[1];
	kept = ram[0];
	done = ram[3];
	check(done == 0xC3, "the boot ROM ran to its end");
	if (in) {
		check(id == 6, "the cartridge's ID is 512 KB's: %02x", id);
		check(kept == 0x5A, "its RAM keeps a write: %02x", kept);
	} else {
		check(id == 0xFF, "no cartridge's ID: %02x", id);
		check(kept == 0xFF, "and no RAM keeps a write: %02x", kept);
	}
	retro_unload_game();
	retro_deinit();
	i = cart_files();
	check(in ? i == 1 : i == 0, "%s", in ? "it is saved in a file of its own" : "nor is one saved");
	return fails != 0;
}
