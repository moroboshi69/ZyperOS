/* SPDX-License-Identifier: GPL-3.0-only */
/* The picture codec: a game's XRGB8888 frame in, a small message out, for the
 * guest's browser (it inflates with DecompressionStream('deflate-raw')). Every
 * row, column and color arrives, and a picture that did not change needs no
 * message.
 *
 * Message, little-endian:
 *   byte 0      'F'
 *   byte 1      flags, below
 *   bytes 2-3   width, u16
 *   bytes 4-5   height, u16
 *   bytes 6-9   frame number, u32
 *   [PAL]       u16 count (1..256), then count x 3 bytes R, G, B
 *   rest        raw deflate of the pixels, in row order
 *
 *   bit 0 KEY    nothing before it is needed. Without it each pixel is XORed
 *                with the last picture's.
 *   bit 1 PAL    a palette follows. A pixel is one byte, its index.
 *   bit 2 WIDE   a pixel is two bytes, 5-6-5, low byte first, and there is no
 *                palette: a picture of more than 256 colors. WIDE from the
 *                first such picture, and back to the palette at a KEY's turn
 *                when the picture fits one again.
 *   bit 3 MOVES  never with KEY. The deflated bytes start with a table: u8 n,
 *                the moves (1 to 4, the first is no move); n - 1 times i8 dx,
 *                i8 dy; then a byte for each 16 x 16 block (left to right, top
 *                to bottom, the last ones cut by the edges): which move. Each
 *                pixel after it is XORed with the last picture's pixel at
 *                (x + dx, y + dy) of its block's move, or with 0 where that is
 *                off the picture.
 *   bit 4 RGB    alone with KEY: a pixel is R, G, B. For a picture whose
 *                colors neither WIDE format holds exactly. The next message is
 *                a KEY too.
 *   bit 5 1555   with WIDE: 0RGB1555 in place of 5-6-5, the high bit zero.
 *
 * WIDE needs KEY or MOVES, and a change of format needs KEY. A delta with a
 * palette and no move has no table.
 *
 * A delta is deflated by the codec itself and not by zlib: a run of one byte
 * as a match one byte back, any other byte as itself, in codes made from the
 * picture's own counts, or as they are when that is no shorter. A KEY goes as
 * that or as zlib's, whichever is smaller. Raw deflate all the same, to any
 * inflate. */
#ifndef ZYPERNET_CODEC_H
#define ZYPERNET_CODEC_H

#include <stddef.h>
#include <stdint.h>

#define ZN_PIC_KEY 1
#define ZN_PIC_PAL 2
#define ZN_PIC_WIDE 4
#define ZN_PIC_MOVES 8
#define ZN_PIC_RGB 16
#define ZN_PIC_1555 32
#define ZN_PIC_HEAD 10

typedef struct zn_pic_enc zn_pic_enc;

zn_pic_enc *zn_pic_new(void);
void zn_pic_free(zn_pic_enc *e);

/* The next message is a KEY, and starts a chain of its own. */
void zn_pic_reset(zn_pic_enc *e);

/* The message's length, 0 for the last picture again (nothing to send or to
 * acknowledge), or -1 when cap is too small or memory ran out. After a -1 the
 * encoder resets itself, so the next message decodes on a decoder that saw
 * only the messages that succeeded. */
long zn_pic_encode(zn_pic_enc *e, const uint8_t *xrgb, unsigned w, unsigned h,
                uint32_t frame, uint8_t *out, size_t cap);

typedef struct zn_pic_dec zn_pic_dec;

zn_pic_dec *zn_pic_dec_new(void);
void zn_pic_dec_free(zn_pic_dec *d);

/* The frame number, or -1 for a bad message. xrgb_out holds w x h x 4 bytes. */
long zn_pic_decode(zn_pic_dec *d, const uint8_t *msg, size_t n,
                uint8_t *xrgb_out, unsigned *w, unsigned *h);

#endif
