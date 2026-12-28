/* SPDX-License-Identifier: GPL-3.0-only */
/* A size in bytes as ZyperOS writes one: the rule, with no words in it, so
 * a check holds it with nothing of the launcher linked
 * (tools/sizetext-check.c) and the app SDK's own writer is held to the
 * same answers (make check-sdk).
 *
 *   under a megabyte     whole kilobytes, rounded up: a file of one byte
 *                        is 1 KB, and only an empty one 0 KB
 *   under a gigabyte     whole megabytes, to the nearest
 *   under a terabyte     gigabytes with one decimal
 *   from a terabyte      terabytes with one decimal: a card of 2 TB is
 *                        "2.0 TB free" where it was "1958.5 GB"
 *
 * A unit is 1000 of the one under it, as a card's size is printed on it,
 * and a size steps up at 1000 of its unit; the step to terabytes is where
 * the tenth would read 1000.0 GB, so three digits at most stand before the
 * point. The words are the caller's (sysmenu.size_kb, _mb, _gb and _tb, and
 * menu.decimal_point for the mark: src/sys_menu.c's sys_menu_bytes). */
#ifndef ZYPEROS_SIZETEXT_H
#define ZYPEROS_SIZETEXT_H

#include <stddef.h>
#include <stdio.h>
#include <string.h>

enum sizetext_unit { SIZETEXT_KB, SIZETEXT_MB, SIZETEXT_GB, SIZETEXT_TB };

/* The number of `bytes` in its unit, into `num` of `n` bytes, with a point
 * where it has a decimal: the caller writes the language's own mark in the
 * point's place. Returns the unit. */
static inline enum sizetext_unit sizetext(unsigned long long bytes, char *num, size_t n)
{
	if (bytes < 1000ull * 1000) {
		snprintf(num, n, "%llu", (bytes + 999) / 1000);
		return SIZETEXT_KB;
	}
	if (bytes < 1000ull * 1000 * 1000) {
		snprintf(num, n, "%llu", (bytes + 500000) / 1000000);
		return SIZETEXT_MB;
	}
	if (bytes < 999950ull * 1000 * 1000) {
		snprintf(num, n, "%.1f", (double)bytes / 1e9);
		return SIZETEXT_GB;
	}
	snprintf(num, n, "%.1f", (double)bytes / 1e12);
	return SIZETEXT_TB;
}

/* A card's whole size, as Storage heads its page with it: the same size, with
 * a tenth only where there is one ("128 GB", "2 TB", "1.5 TB") */
static inline enum sizetext_unit sizetext_card(unsigned long long bytes, char *num, size_t n)
{
	const enum sizetext_unit unit = sizetext(bytes, num, n);
	char *dot = strchr(num, '.');

	if (dot && !strcmp(dot, ".0")) *dot = '\0';
	return unit;
}

#endif
