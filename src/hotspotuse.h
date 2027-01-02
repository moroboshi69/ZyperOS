/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_HOTSPOTUSE_H
#define ZYPEROS_HOTSPOTUSE_H

#include "hotspot.h"

/* File Transfer, a session of ZyperNet and Share Screen can use one access
 * point. The first two each need HTTP port 80, so never both at once. Share
 * Screen has its own port. */
typedef enum { HOT_FILES = 1, HOT_ZYPERNET = 2, HOT_WATCH = 4 } hotspot_user;

bool hotspot_acquire(hotspot_user user);
void hotspot_release(hotspot_user user);
bool hotspot_in_use(void);
bool hotspot_held(hotspot_user user);

#endif
