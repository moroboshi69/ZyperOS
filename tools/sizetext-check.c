/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-sizetext: a size in bytes as ZyperOS writes one
 * (src/sizetext.h), the rule alone: the unit steps up at 1000 of the one
 * under it, kilobytes are rounded up, megabytes to the nearest, gigabytes
 * and terabytes have one decimal; and a card's size as it is sold
 * (sizetext_card), a tenth only where there is one. src/sys_menu.c's sys_menu_bytes puts the
 * language's words round it, and make check-sdk holds the app SDK's
 * zy_size_text to the same answers. */
#include "../src/sizetext.h"

#include <stdio.h>
#include <string.h>

static int fails;

static void is(unsigned long long bytes, enum sizetext_unit unit, const char *num)
{
	static const char *const UNIT[] = { "KB", "MB", "GB", "TB" };
	char got[32];
	const enum sizetext_unit u = sizetext(bytes, got, sizeof got);

	if (u == unit && strcmp(got, num) == 0) {
		printf("  ok   %llu bytes: %s %s\n", bytes, got, UNIT[u]);
	} else {
		printf("  FAIL %llu bytes: %s %s (wanted: %s %s)\n", bytes, got, UNIT[u], num, UNIT[unit]);
		fails++;
	}
}

static void sold(unsigned long long bytes, enum sizetext_unit unit, const char *num)
{
	static const char *const UNIT[] = { "KB", "MB", "GB", "TB" };
	char got[32];
	const enum sizetext_unit u = sizetext_card(bytes, got, sizeof got);

	if (u == unit && strcmp(got, num) == 0) {
		printf("  ok   a card sold as %llu bytes: %s %s\n", bytes, got, UNIT[u]);
	} else {
		printf("  FAIL a card sold as %llu bytes: %s %s (wanted: %s %s)\n", bytes, got, UNIT[u], num, UNIT[unit]);
		fails++;
	}
}

int main(void)
{
	printf("a size in bytes\n");
	is(0, SIZETEXT_KB, "0");
	is(1, SIZETEXT_KB, "1");
	is(1000, SIZETEXT_KB, "1");
	is(1001, SIZETEXT_KB, "2");
	is(212000, SIZETEXT_KB, "212");
	is(999999, SIZETEXT_KB, "1000");
	is(1000000, SIZETEXT_MB, "1");
	is(1499999, SIZETEXT_MB, "1");
	is(1500000, SIZETEXT_MB, "2");
	is(999999999, SIZETEXT_MB, "1000");
	is(1000000000, SIZETEXT_GB, "1.0");
	is(1440000000, SIZETEXT_GB, "1.4");
	is(127900000000ull, SIZETEXT_GB, "127.9");
	is(999949999999ull, SIZETEXT_GB, "999.9");
	/* Where a tenth would read 1000.0 GB it is a terabyte */
	is(999950000000ull, SIZETEXT_TB, "1.0");
	is(999999999999ull, SIZETEXT_TB, "1.0");
	/* From a terabyte on: a card of 1 TB and one of 2 TB, as their free
	 * room read "1000.2 GB" and "1958.5 GB" */
	is(1000000000000ull, SIZETEXT_TB, "1.0");
	is(1000204886016ull, SIZETEXT_TB, "1.0");
	is(1958505086976ull, SIZETEXT_TB, "2.0");
	is(1440000000000ull, SIZETEXT_TB, "1.4");
	is(18000000000000000000ull, SIZETEXT_TB, "18000000.0");
	printf("a card's size as it is sold\n");
	sold(32000000000ull, SIZETEXT_GB, "32");
	sold(128000000000ull, SIZETEXT_GB, "128");
	sold(512000000000ull, SIZETEXT_GB, "512");
	sold(999000000000ull, SIZETEXT_GB, "999");
	sold(1000000000000ull, SIZETEXT_TB, "1");
	sold(1500000000000ull, SIZETEXT_TB, "1.5");
	sold(2000000000000ull, SIZETEXT_TB, "2");
	sold(4000000000000ull, SIZETEXT_TB, "4");
	sold(7400000000ull, SIZETEXT_GB, "7.4");
	sold(212000000ull, SIZETEXT_MB, "212");
	printf("sizetext: %d failed\n", fails);
	return fails ? 1 : 0;
}
