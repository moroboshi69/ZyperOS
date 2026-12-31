/* SPDX-License-Identifier: GPL-3.0-only */
/* Starting the installer of a port's zip, and saying what it did. See
 * src/portzip.h. */
#ifndef ZYPEROS_PORTZIP_RUN_H
#define ZYPEROS_PORTZIP_RUN_H

#include <stdbool.h>

#include "app.h"

/* The shelves were read: the zips are looked at on the next tick */
void portzip_due(void);
/* The home's, each pass */
void portzip_tick(app *a);
/* Once after a port was installed: the shelf is to be read again */
bool portzip_shelf_due(void);
bool portzip_busy(void);
/* Whether `file` of the Ports shelf may not start now, said if so: PortMaster
 * (NULL for its Install page's own button), or the port being installed */
bool portzip_refuses(const char *file);

#endif
