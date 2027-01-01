/* SPDX-License-Identifier: GPL-3.0-only */
/* For a check that links src/ui.c and draws no system's pixel art: ui_quit
 * frees the stills of src/ds/sysart.c, which would bring the card's paths
 * (platform.h) with it. */
#include "ds/sysart.h"

void ds_sysart_free(void) { }
