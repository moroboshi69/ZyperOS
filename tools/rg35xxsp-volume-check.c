/* SPDX-License-Identifier: GPL-3.0-only */
/* The RG35XX SP's kept volume, moved once (src/device/rg35xxsp_volume.h),
 * over a real database in a scratch folder. The two windows are the
 * arithmetic the launcher and Diatom use (aout_level_to_raw), the old one's
 * numbers written here, as 1.1.2 and 1.1.3-rc.1 had them; the decibels are
 * the codec's (rg35xxsp_levels.h's note of its controls). No device. */
#include "audioout.h"
#include "device/rg35xxsp_volume.h"

#include <math.h>
#include <string.h>
#include <unistd.h>

#define OLD_LINEOUT 18
#define OLD_BOTTOM  29
#define TOP         20

static int fails, checks;
#define CK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("  FAIL " __VA_ARGS__); printf("\n"); } } while (0)

static double db_at(int step, int bottom, int lineout)
{
	const int raw = step ? RG35XXSP_GAIN_RAW_MAX - aout_level_to_raw(step, TOP, 0, bottom) : 0;

	return (raw - RG35XXSP_GAIN_RAW_MAX) * 1.16 + (lineout - 31) * 1.5;
}
static double was(int step) { return db_at(step, OLD_BOTTOM, OLD_LINEOUT); }

static char g_dir[] = "/tmp/sp-volume-XXXXXX", g_path[64];
static void scrub(void)
{
	static const char *const ends[] = { "", "-wal", "-shm", "-journal" };
	char p[96];

	for (size_t i = 0; i < sizeof ends / sizeof *ends; i++) {
		snprintf(p, sizeof p, "%s%s", g_path, ends[i]);
		unlink(p);
	}
}

/* A start of the launcher: the database opened and the kept volume read, as
 * plat_settings_init does. The volume the player hears */
static int start(void)
{
	db *d = db_open(g_path, DB_DEVICE);
	const int v = rg35xxsp_volume_once(d, db_get_int(d, "volume", -1));

	CK(db_get_int(d, "volume", -1) == v, "the volume used, %d, is not the one kept, %d", v, db_get_int(d, "volume", -1));
	db_close(d);
	return v;
}

static void keep(const char *key, int v)
{
	db *d = db_open(g_path, DB_DEVICE);

	db_set_int(d, key, v);
	db_close(d);
}
static int kept(const char *key)
{
	db *d = db_open(g_path, DB_DEVICE);
	const int v = db_get_int(d, key, -1);

	db_close(d);
	return v;
}

int main(void)
{
	static const struct { const char *name; int bottom; } out[] = {
		{ "the speaker", RG35XXSP_SPK_ATT_BOTTOM }, { "headphones", RG35XXSP_HP_ATT_BOTTOM } };

	if (!mkdtemp(g_dir)) { perror(g_dir); return 1; }
	snprintf(g_path, sizeof g_path, "%s/device.db", g_dir);

	/* An old card at each step: tutorial seen, no marker */
	for (int old = 0; old <= TOP; old++) {
		int v;

		scrub();
		keep("tour.done", 1);
		keep("volume", old);
		if (old == TOP) keep("volume_boost", 4);
		v = start();
		CK((old == 0) == (v == 0), "step %d became %d: silence is silence and nothing else", old, v);
		for (size_t o = 0; o < 2; o++) {
			const double more = db_at(v, out[o].bottom, RG35XXSP_LINEOUT_VOL) - was(old);

			if (old > 5)
				CK(more <= 0.001 && more >= -1.4, "%s: step %d became %d, %+.2f dB from what it was", out[o].name, old, v, more);
			else if (old)
				CK(v == 1, "%s: step %d became %d, not the bottom step", out[o].name, old, v);
		}
		CK(kept("volume_boost") <= 0, "step %d keeps a boost over a lower step", old);
		CK(start() == v && start() == v, "step %d is moved again at a later start", old);
	}

	/* What the player sets after that is theirs, the first volume of a new
	 * card and the old top among them */
	for (int set = 0; set <= TOP; set++) {
		keep("volume", set);
		CK(start() == set, "a volume of %d set after the move is moved", set);
	}

	/* A new card: seeded at the open, the tutorial still to come */
	scrub();
	CK(start() == RG35XXSP_VOL_SEEDED, "a new card does not start at %d", RG35XXSP_VOL_SEEDED);
	keep("tour.done", 1);
	CK(start() == RG35XXSP_VOL_SEEDED, "a new card's volume is moved once its tutorial is seen");
	/* An old card left before its tutorial ended, its volume turned up */
	scrub();
	keep("volume", 15);
	CK(start() == 7, "an old card with its tutorial unseen keeps 15");

	scrub();
	rmdir(g_dir);
	if (fails) { printf("rg35xxsp-volume: %d of %d failed\n", fails, checks); return 1; }
	printf("rg35xxsp-volume: %d checks passed\n", checks);
	return 0;
}
