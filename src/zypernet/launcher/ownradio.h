/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_OWNRADIO_H
#define ZYPERNET_OWNRADIO_H

/* For the launcher's other users of the Wi-Fi: two handhelds have a network of
 * their own (near.h). device.c has the two. */

#include <stdbool.h>

/* The handheld is on one now. Whoever has ZyperOS can be on it, so nothing
 * else of the launcher's is served there: no SSH, no zyperos.local, no share. */
bool zn_own_network(void);
/* ...or its radio looks for one */
bool zn_own_radio(void);

#endif
