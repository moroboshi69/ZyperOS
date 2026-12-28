/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYCAP_CARD_H
#define ZYCAP_CARD_H

/* What a hidden screen is in the picture. The launcher draws it once, in the
 * player's language (src/reccard.h), as a DTOV file: "DTOV", the width and
 * the height (16-bit LE), then BGRA rows, a pixel a unit of a screen 768 units
 * tall. Here it goes in the middle of a picture of any size and format, on the
 * color of its own first pixel. With no such file the card is plain black. */
#include "../capshare.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
	uint8_t *px;                  /* the file's, NULL for none */
	int      w, h;
	uint8_t *out;                 /* as the last picture had it */
	size_t   out_n;
	cap_slot is;
} capcard;

/* False for no file, or one that is not whole: the plain card */
bool capcard_open(capcard *c, const char *path);
/* The card as a picture like `is`, kept until one is asked for that is
 * not like it; NULL for a format or a size there is none of */
const uint8_t *capcard_get(capcard *c, const cap_slot *is);
void capcard_close(capcard *c);

#endif
