/* SPDX-License-Identifier: GPL-3.0-only */
/* A program of the checks' own: zyrun's answer to a kernel's version text and
 * the level a handheld asks, by the functions zyrun --probe and zyapp start
 * go by (src/zyrun.h, "What a kernel states about apps"), on any computer.
 *
 *   zyrun-level VERSION-TEXT [LEVEL]
 *
 * Prints the level the text states (0: none) and ends 0 where an app may
 * start; else zyrun's line on stderr and its status for that lack. */
#include "zyrun.h"

#include <stdio.h>

int main(int argc, char **argv)
{
	char why[160];

	if (argc != 2 && argc != 3) {
		fprintf(stderr, "usage: zyrun-level VERSION-TEXT [LEVEL]\n");
		return 2;
	}
	printf("%d\n", zyrun_kernel_level(argv[1]));
	if (zyrun_level_holds(argv[1], argc == 3 ? argv[2] : NULL, why, sizeof why)) return ZYRUN_HOLDS;
	fprintf(stderr, "zyrun: no box on this system: %s\n", why);
	return ZYRUN_LACK_LEVEL;
}
