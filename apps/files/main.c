/* SPDX-License-Identifier: MIT */
/* Files: the file manager for ZyperOS. Copy, move, rename and delete what
 * is on the cards, on the handheld, with no computer.
 *
 * The app is src/app.c and what it names; this is only its loop. */
#include "src/files.h"

int main(void)
{
	files *f = files_open();

	if (!f) return 1;
	while (files_frame(f)) {
	}
	files_close(f);
	return 0;
}
