/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_HANDNAME_H
#define ZYPEROS_HANDNAME_H

/* How a handheld is named to another one: its model, as its profile's
 * short_name says it ("Pixel 2", "Brick"), a space and the last two bytes of its
 * radio's address, so two of one model are two names ("Pixel 2 7F2A"). In
 * Multiplayer, Share Games, Sync and the private network. */

#include <stdbool.h>

/* The model at most this long, so a network that says it fits WPA2's 32 */
#define HANDNAME_MODEL_MAX 14
#define HANDNAME_MAX       24

/* This handheld's own, made once as the launcher starts, from its model and the
 * radio when that is there, else from the end of its name on the cable
 * (`on_cable`, plat_cable_id's; NULL for none), so no handheld is "Pixel 2 0000"
 * and no digit of the chip's serial is shown (cableid.h). */
void handname_start(const char *model, const char *on_cable);
const char *handname(void);

/* A name for a model and a tail. A model of none, or longer than
 * HANDNAME_MODEL_MAX, or with a byte that is no printable ASCII, is "ZyperOS". */
void handname_make(const char *model, const char *tail, char *out, unsigned n);
/* Whether `name` is one: a model, a space and four capital hex digits */
bool handname_ok(const char *name);
/* The last two bytes of an address ("aa:bb:cc:dd:7f:2a") as four capitals,
 * "7F2A"; "0000" for an address that is not one */
void handname_tail(const char *mac, char out[5]);
/* `mac` when it is a radio's address, else one made from the last four hex
 * digits of `serial` ("pixel2-4f2a": "00:00:00:00:4f:2a"). False, and `out`
 * empty, when neither is one. */
bool handname_mac(const char *mac, const char *serial, char *out, unsigned n);

#endif
