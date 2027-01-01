/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_RG35XXSP_VOLUME_H
#define ZYPEROS_RG35XXSP_VOLUME_H

/* The RG35XX SP's volume kept by a ZyperOS that held the line out at
 * -19.5 dB (1.1.2, 1.1.3-rc.1), moved once to where it is heard now
 * (RG35XXSP_VOL_FROM_OLD, rg35xxsp_levels.h): the same step would play 9 to
 * 19.5 dB louder, headphones too, with nobody having asked for it. Its boost
 * goes with it, as it stands on the top step alone.
 *
 * "volume_ladder" says that it was done. A card with no such key and the
 * volume a new database starts at (src/db.c), its tutorial not seen yet, is
 * a new one, whose volume nobody chose on the old line out: it stays.
 *
 * Called by plat_settings_init, before anything reads the volume, and run by
 * tools/rg35xxsp-volume-check.c over a real database. */

#include "clamp.h"
#include "db.h"
#include "rg35xxsp_levels.h"
#include "tour.h"

#include <stdio.h>
#include <stdlib.h>

#define RG35XXSP_VOL_SEEDED 8   /* src/db.c's first volume */

/* `v` is the kept volume, -1 for none: the one to start at */
static inline int rg35xxsp_volume_once(db *d, int v)
{
	static const int from_old[] = RG35XXSP_VOL_FROM_OLD;
	const int top = (int)(sizeof from_old / sizeof from_old[0]) - 1;
	bool one;

	if (db_get_int(d, "volume_ladder", 0) >= 1) return v;
	/* One commit: a power cut leaves all of it or none, never a volume moved
	 * that would move again */
	one = db_begin(d);
	if (v >= 0 && !(v == RG35XXSP_VOL_SEEDED && !db_get_int(d, TOUR_DONE_KEY, 0))) {
		const int to = from_old[clampi(v, 0, top)];

		fprintf(stderr, "settings: volume %d of the quieter line out is now %d\n", v, to);
		v = to;
		db_set_int(d, "volume", v);
		db_set_int(d, "volume_boost", 0);
	}
	db_set_int(d, "volume_ladder", 1);
	if (one) db_commit(d);
	return v;
}

#endif
