/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zycap/fb/fbread.h: the shown page of a panel that is a framebuffer of
 * its own (fbdev.c's fb0), copied as zycap's picture: upright and halved
 * where asked, the same picture src/zycap/cpuread.c makes of a DRM panel,
 * then NV12 (fbread_nv12), as the GPU gives a DRM panel's. Pure: no Linux
 * header and no file, so tools/zycap-fbdev-check.c
 * drives it on any computer.
 *
 * A framebuffer that programs flip by panning (Allwinner's disp2: every flip
 * is FBIOPAN_DISPLAY on fb0, src/sunxi_layer.h) holds two or more pages one
 * under the other; yoffset says which one shows. Its rows can be wider than
 * the picture (line), and its picture can start further right (xoffset). The
 * panel's memory is slow to read, so each of its bytes is read once, a row
 * at a time, into memory the CPU caches (cpuread.c's way). */
#ifndef ZYCAP_FBREAD_H
#define ZYCAP_FBREAD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The widest panel side read: cpuread.c's */
#define FBREAD_SIDE 4096u

/* What the framebuffer says of itself: FBIOGET_VSCREENINFO's and
 * FBIOGET_FSCREENINFO's fields, and the bytes mapped */
typedef struct {
	uint32_t xres, yres;          /* the shown picture */
	uint32_t xoffset, yoffset;    /* where it starts: yoffset is the page a flip panned to */
	uint32_t bpp;                 /* bits a pixel: 32 alone is read */
	uint32_t red, green, blue;    /* each colour's bit offset: 16, 8, 0 (ARGB8888) or 0, 8, 16 */
	uint32_t line;                /* bytes a row (line_length) */
	size_t   len;                 /* bytes mapped (smem_len) */
} fbread_geom;

/* Whether the shown page is one this reads, and lies whole in the mapping */
static inline bool fbread_ok(const fbread_geom *g)
{
	const bool argb = g->red == 16 && g->green == 8 && g->blue == 0;
	const bool abgr = g->red == 0 && g->green == 8 && g->blue == 16;

	if (!g->xres || !g->yres || g->xres > FBREAD_SIDE || g->yres > FBREAD_SIDE) return false;
	if (g->bpp != 32 || !(argb || abgr)) return false;
	if ((uint64_t)g->line < ((uint64_t)g->xoffset + g->xres) * 4) return false;
	return ((uint64_t)g->yoffset + g->yres) * g->line <= g->len;
}

/* The picture's size, upright (a panel on its side turned back), halved
 * where asked, each side even, as zycap's handheld.c gives a DRM panel's */
static inline bool fbread_size(const fbread_geom *g, bool half, uint32_t *w, uint32_t *h, bool *turn)
{
	*turn = g->yres > g->xres;
	*w = (*turn ? g->yres : g->xres) / (half ? 2 : 1) & ~1u;
	*h = (*turn ? g->xres : g->yres) / (half ? 2 : 1) & ~1u;
	return *w && *h;
}

/* w/h in 1/65536: the panels' pixels are square */
static inline uint32_t fbread_aspect(uint32_t w, uint32_t h)
{
	return h ? (uint32_t)(((uint64_t)w << 16) / h) : 0;
}

/* The shown page's row y, xres pixels, into `to` as XRGB8888 */
static inline void fbread_row(const uint8_t *mem, const fbread_geom *g, uint32_t y, uint32_t *to)
{
	const uint8_t *s = mem + ((size_t)g->yoffset + y) * g->line + (size_t)g->xoffset * 4;

	memcpy(to, s, (size_t)g->xres * 4);
	if (g->red == 16) return;
	for (uint32_t x = 0; x < g->xres; x++) {
		const uint32_t p = to[x];

		to[x] = (p & 0xff00ff00u) | (p & 0xff) << 16 | (p >> 16 & 0xff);
	}
}

/* A panel on its side back upright: (x, y) of the picture is (y, W - 1 - x)
 * of the panel, in blocks the cache holds (cpuread.c's upright) */
static inline void fbread_upright(const uint32_t *in, uint32_t pw, uint32_t ph, uint32_t *out)
{
	for (uint32_t by = 0; by < ph; by += 16)
		for (uint32_t bx = 0; bx < pw; bx += 16)
			for (uint32_t y = by; y < by + 16 && y < ph; y++)
				for (uint32_t x = bx; x < bx + 16 && x < pw; x++) out[(size_t)x * ph + (ph - 1 - y)] = in[(size_t)y * pw + x];
}

/* The shown page as the picture: into `panel` (w * h pixels) as the panel
 * holds it, then upright into `up` (w * h) where the panel is on its side.
 * a and b are two rows of FBREAD_SIDE. The picture, or NULL for a page this
 * does not read. A half picture is each 2 x 2 block's mean, rounded, as
 * cpuread.c's. */
static inline const uint32_t *fbread_copy(const uint8_t *mem, const fbread_geom *g, bool half,
                                          uint32_t *panel, uint32_t *up, uint32_t *a, uint32_t *b)
{
	uint32_t w, h, pw, ph;
	bool turn;

	if (!fbread_ok(g) || !fbread_size(g, half, &w, &h, &turn)) return NULL;
	pw = turn ? h : w;
	ph = turn ? w : h;
	for (uint32_t y = 0; y < ph; y++) {
		uint32_t *o = panel + (size_t)y * pw;

		fbread_row(mem, g, half ? 2 * y : y, a);
		if (!half) {
			memcpy(o, a, (size_t)pw * 4);
			continue;
		}
		fbread_row(mem, g, 2 * y + 1, b);
		for (uint32_t x = 0; x < pw; x++) {
			const uint32_t p = a[2 * x], q = a[2 * x + 1], r = b[2 * x], s = b[2 * x + 1];
			const uint32_t rb = (p & 0xff00ff) + (q & 0xff00ff) + (r & 0xff00ff) + (s & 0xff00ff) + 0x20002;
			const uint32_t gg = (p & 0xff00) + (q & 0xff00) + (r & 0xff00) + (s & 0xff00) + 0x200;

			o[x] = (rb >> 2 & 0xff00ff) | (gg >> 2 & 0xff00);
		}
	}
	if (!turn) return panel;
	fbread_upright(panel, pw, ph, up);
	return up;
}

/* The picture as NV12, what x264 and Share Screen take as it is (h rows of
 * w Y, then h / 2 rows of w, U and V by turns): BT.601, limited range, the
 * numbers of src/zystream/source.c's to_i420, so a picture is the same
 * whichever side turns it. Each 2 x 2 block's U and V are its top-left
 * pixel's, as to_i420's. w and h even. From the copy, in memory the CPU
 * caches: fb0 is read once. */
static inline void fbread_nv12(const uint32_t *px, uint32_t w, uint32_t h, uint8_t *out)
{
	uint8_t *y = out, *uv = out + (size_t)w * h;

	for (uint32_t r = 0; r < h; r++)
		for (uint32_t c = 0; c < w; c++) {
			const uint32_t p = px[(size_t)r * w + c];
			const int R = (int)(p >> 16 & 0xff), G = (int)(p >> 8 & 0xff), B = (int)(p & 0xff);

			y[(size_t)r * w + c] = (uint8_t)((66 * R + 129 * G + 25 * B + 128 + 16 * 256) >> 8);
			if (!(r & 1) && !(c & 1)) {
				uint8_t *o = uv + (size_t)(r / 2) * w + c;

				o[0] = (uint8_t)((-38 * R - 74 * G + 112 * B + 128 + 128 * 256) >> 8);
				o[1] = (uint8_t)((112 * R - 94 * G - 18 * B + 128 + 128 * 256) >> 8);
			}
		}
}

#endif
