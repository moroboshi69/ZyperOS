/* SPDX-License-Identifier: MPL-2.0 */
/* The theme the volume and brightness bar is drawn in over a game, as the
 * launcher left it (themefile.h): its colors into `colors`, and its corners
 * to the bar itself, which any thread may tell (osdbar_square). */
#ifndef ZYPEROS_BAR_THEME_H
#define ZYPEROS_BAR_THEME_H

#include "osdbar.h"
#include "themefile.h"

static inline int bar_theme(ds_theme *colors)
{
	bool square;
	const int theme = themefile_read_look(THEME_FILE, colors, &square);

	osdbar_square(square);
	return theme;
}

#endif
