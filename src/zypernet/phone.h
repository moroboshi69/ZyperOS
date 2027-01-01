/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_PHONE_H
#define ZYPERNET_PHONE_H

#include <netinet/in.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Local trusted LAN only. The browser runs its own DS. The guest controls
 * no file paths, shell arguments or launcher messages. `hotspot`: own is on the
 * handheld's own, where every name leads to us. */
const char *phone_serve(struct in_addr own, struct in_addr mask, int port, bool hotspot,
                        const char *web, const char *lang, const char *title, int cart, size_t size,
                        const uint8_t sha[32], int (*listen_local)(int type));

#endif
