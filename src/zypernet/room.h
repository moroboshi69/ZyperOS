/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_ROOM_H
#define ZYPERNET_ROOM_H

#include <stdbool.h>
#include <netinet/in.h>

/* One connection to a user-selected relay. On success TLS takes over
 * the stream at the first byte after the GO line. */
int room_open(struct in_addr local, const char *endpoint, bool host);
#endif
