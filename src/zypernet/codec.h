/* SPDX-License-Identifier: GPL-3.0-only */
/* The frame codec: a 256x240 XRGB8888 frame in, a small message out, for the
 * guest's browser (it inflates with DecompressionStream('deflate-raw')).
 *
 * Message, little-endian:
 *   byte 0      'F'
 *   byte 1      flags: bit 0 KEY (no delta), bit 1 PAL (a palette follows)
 *   bytes 2-3   width, u16
 *   bytes 4-5   height, u16
 *   bytes 6-9   frame number, u32
 *   [PAL]       u16 count (1..256), then count x 3 bytes R, G, B
 *   rest        raw deflate (zlib level 1, windowBits -15) of width x height
 *               palette indices, XORed with the previous frame's unless KEY
 *
 * That is an NES's frame, and it is never written another way. A system
 * whose picture scrolls in layers and can hold more than 256 colors (a Super
 * Nintendo's color math and gradients) gets the frames with moves, asked for
 * with zn_pic_moves. Two more flags:
 *
 *   bit 2 WIDE   a pixel is two bytes, 5-6-5, low byte first, and there is
 *                no palette: a frame of more than 256 colors. WIDE from the
 *                first such frame; back to the palette at a KEY frame's turn,
 *                when the frame fits one again.
 *   bit 3 MOVES  never with KEY. The deflated bytes start with a table: u8
 *                n, the moves (1 to 4, the first is no move); n - 1 times
 *                i8 dx, i8 dy; then a byte for each 16 x 16 block (left to
 *                right, top to bottom, the last ones cut by the edges):
 *                which move. Each pixel after it is XORed with the last
 *                frame's pixel at (x + dx, y + dy) of its block's move, or
 *                with 0 where that is off the picture.
 *
 * A frame with moves, and its key frames, are deflated by the codec itself
 * and not by zlib: a run of one byte as a match one byte back, any other
 * byte as itself, in codes made from the frame's own counts, or as they are
 * when that is no shorter. Raw deflate all the same, to any inflate. A frame
 * that is the last one again is found a row at a time as it comes in, and
 * costs next to nothing.
 *
 * In that way a frame 480 or more wide goes at half its width (each pair's
 * mean, as a tube blends them) and one 400 or more high at every second row
 * (an interlaced one's field), so a phone gets the 256 by 224 picture it can
 * show. WIDE is right for the cores here, which draw in 15 or 16 bits.
 *
 * ZyperNet (zn_pic_stream) keeps all rows, columns and colors. Either system
 * can use MOVES. An unchanged picture needs no message. Bit 5 (1555)
 * with WIDE selects 0RGB1555 instead of RGB565 (little-endian, high bit
 * zero). Either WIDE format needs KEY or MOVES, and a change needs KEY.
 * When neither WIDE format holds every color exactly, bit 4 (RGB), alone
 * with KEY, gives raw deflate of R, G, B triples in row order. The next
 * message after RGB must also be a KEY.
 */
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

/* Frames with moves from now on (above): before the first frame. */
void zn_pic_moves(zn_pic_enc *e);

/* Choose lossless ZyperNet or return to the original encoder (including
 * zn_pic_moves if requested). Both start a new chain with a KEY. */
void zn_pic_stream(zn_pic_enc *e);
void zn_pic_legacy(zn_pic_enc *e);

/* The next frame is KEY, with PAL if indexed. Keeps the selected mode. */
void zn_pic_reset(zn_pic_enc *e);

/* The message's length, 0 for an identical picture in stream mode only
 * (no message to send or acknowledge), or -1 when the frame has more than 256 colors (never
 * with moves) or cap is too small. After a -1 the encoder resets itself, so the next message
 * decodes on a decoder that saw only the messages that succeeded. */
long zn_pic_encode(zn_pic_enc *e, const uint8_t *xrgb, unsigned w, unsigned h,
                uint32_t frame, uint8_t *out, size_t cap);

typedef struct zn_pic_dec zn_pic_dec;

zn_pic_dec *zn_pic_dec_new(void);
void zn_pic_dec_free(zn_pic_dec *d);

/* The frame number, or -1 for a bad message. xrgb_out holds w x h x 4 bytes. */
long zn_pic_decode(zn_pic_dec *d, const uint8_t *msg, size_t n,
                uint8_t *xrgb_out, unsigned *w, unsigned *h);

#endif
