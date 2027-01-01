/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_RG35XXSP_STILL_WRITE_H
#define ZYPEROS_RG35XXSP_STILL_WRITE_H

#include "atomic.h"

/* The launcher alone writes these stills on its drawing thread. Its
 * callers have removed any earlier still before asking for a new one.
 * A failed read or failed return to screen_tex must not publish a new
 * file: splash and usbdrive can look for the file by name. */
static inline bool rg35xxsp_still_publish(const char *path, const void *px,
                                        size_t n, bool captured, bool restored)
{
	FILE *f;

	if (!captured || !restored || !px || !n) return false;
	/* Same creation mode as fopen(path, "wb"), subject to umask. */
	if (!(f = atomic_open(path, 0666))) return false;
	if (fwrite(px, 1, n, f) != n) {
		atomic_abort(f, path);
		return false;
	}
	return atomic_commit(f, path);
}

#endif
