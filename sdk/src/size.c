/* SPDX-License-Identifier: MIT */
/* A size in bytes as the system writes one, in the player's language: what
 * MENU > System > Storage says of a game or a card, so an app's sizes read
 * as the system's do and no app has units of its own.
 *
 * The rule is the system's:
 *
 *   under a megabyte     whole kilobytes, rounded up, so a file of one
 *                        byte is 1 KB and only an empty one is 0 KB
 *   under a gigabyte     whole megabytes, to the nearest
 *   under a terabyte     gigabytes with one decimal, the decimal mark the
 *                        language's own (1.4 GB, 1,4 Go)
 *   from a terabyte      terabytes with one decimal (2.0 TB)
 *
 * A unit is 1000 of the one under it, as a card's size is printed on it,
 * and a size steps up at 1000 of its unit; the step to terabytes is where
 * the tenth would read 1000.0 GB. The units and the mark are the
 * launcher's words (sizes.h, written from its strings): French writes
 * octets, Ko, Mo, Go and To. make check-sdk holds this to the launcher's
 * own rule, size for size. */
#include "internal.h"
#include "sizes.h"

#include <stdio.h>
#include <string.h>

#define KB 1000ull
#define MB (1000ull * 1000)
#define GB (1000ull * 1000 * 1000)
#define TB (1000ull * 1000 * 1000 * 1000)
/* From here a tenth of a gigabyte would read 1000.0 */
#define TB_FROM (999950ull * 1000 * 1000)

bool zy_size_text(zy_app *app, unsigned long long bytes, char *out, size_t n)
{
	const char *lang, *const *around;
	char number[32], *dot;
	size_t part, i, at = 0;
	int len;

	if (out && n) out[0] = '\0';
	if (!app || !out || !n) return false;
	lang = app->look.lang;
	part = strcspn(lang, "-");
	/* The language's own row, or the one the table has under another
	 * country's name, or English's */
	for (i = 0; i < sizeof ZY_SIZE_LANG / sizeof ZY_SIZE_LANG[0]; i++)
		if (strcmp(ZY_SIZE_LANG[i], lang) == 0) at = i + 1;
	for (i = 0; !at && i < sizeof ZY_SIZE_LANG / sizeof ZY_SIZE_LANG[0]; i++)
		if (strncmp(ZY_SIZE_LANG[i], lang, part) == 0 && strcspn(ZY_SIZE_LANG[i], "-") == part) at = i + 1;
	at = at ? at - 1 : 0;
	if (bytes < MB) {
		snprintf(number, sizeof number, "%llu", (bytes + KB - 1) / KB);
		around = ZY_SIZE[at].kb;
	} else if (bytes < GB) {
		snprintf(number, sizeof number, "%llu", (bytes + MB / 2) / MB);
		around = ZY_SIZE[at].mb;
	} else {
		const bool giga = bytes < TB_FROM;

		snprintf(number, sizeof number, "%.1f", (double)bytes / (double)(giga ? GB : TB));
		if ((dot = strchr(number, '.'))) *dot = ZY_SIZE[at].point[0];
		around = giga ? ZY_SIZE[at].gb : ZY_SIZE[at].tb;
	}
	len = snprintf(out, n, "%s%s%s", around[0], number, around[1]);
	if (len < 0 || (size_t)len >= n) {
		out[0] = '\0';
		zy__refuse("zy_size_text: %zu bytes are no room for a size", n);
		return false;
	}
	return true;
}
