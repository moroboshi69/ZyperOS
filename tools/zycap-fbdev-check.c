/* zycap's picture on a panel that is a framebuffer of its own (the Brick, the
 * Brick Pro, the Smart Pro): src/zycap/fb/fbread.h on a framebuffer made
 * here, and src/zycap/fb/fbdev.c read for what it may do to the real one.
 *
 * The shown page is the one yoffset names, of two one under the other; rows
 * wider than the picture and a picture further right are read where they
 * are; the other colour order is turned to XRGB8888; a half picture is each
 * 2 x 2 block's rounded mean, as src/zycap/cpuread.c's; a panel on its side
 * (a framebuffer of 720x1280) comes out upright by cpuread.c's rule, checked
 * here against a rule of its own; the sizes are even; and a page this does not read (16 bits a pixel,
 * past the mapping, rows too short, a side over 4096, another colour order)
 * gives nothing. Then fbdev.c: fb0 opened and mapped to read alone, the two
 * GET ioctls and no other, no word to the display engine (/dev/disp), and a
 * copy of its own given, never the mapping.
 *
 *   zycap-fbdev-check FBDEV.C
 *
 * And the picture's NV12: BT.601 limited, Share Screen's to_i420 numbers,
 * U and V by turns.
 *
 * Built with the address sanitizer: a read past the mapping fails here. */
#include "../src/zycap/fb/fbread.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;

static void check(int ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}

/* A pixel by its place and page, so any one read from the wrong place shows */
static uint32_t mark(uint32_t x, uint32_t y, uint32_t page)
{
	return 0xff000000u | (page * 0x40 + (y & 0x3f)) << 16 | (x & 0xff) << 8 | ((x >> 8) * 16 + (y >> 6 & 15));
}

/* A framebuffer of `pages` pages: each pixel its mark, ARGB (or ABGR: R and B
 * the other way), and the padding beyond each row 0x55 */
static uint8_t *made(const fbread_geom *g, uint32_t pages, uint32_t vyres, int abgr)
{
	uint8_t *m = malloc(g->len);

	memset(m, 0x55, g->len);
	for (uint32_t p = 0; p < pages; p++)
		for (uint32_t y = 0; y < vyres; y++)
			for (uint32_t x = 0; x < g->xoffset + g->xres; x++) {
				uint32_t v = mark(x, y, p);

				if (abgr) v = (v & 0xff00ff00u) | (v & 0xff) << 16 | (v >> 16 & 0xff);
				memcpy(m + ((size_t)p * vyres + y) * g->line + (size_t)x * 4, &v, 4);
			}
	return m;
}

static int all_marks(const uint32_t *px, uint32_t w, uint32_t h, uint32_t x0, uint32_t page)
{
	for (uint32_t y = 0; y < h; y++)
		for (uint32_t x = 0; x < w; x++)
			if (px[(size_t)y * w + x] != mark(x0 + x, y, page)) return 0;
	return 1;
}

/* The source text, whole */
static char *text_of(const char *path)
{
	FILE *f = fopen(path, "rb");
	char *s;
	long n;

	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	s = calloc((size_t)n + 1, 1);
	if (s && fread(s, 1, (size_t)n, f) != (size_t)n) {
		free(s);
		s = NULL;
	}
	fclose(f);
	return s;
}

int main(int argc, char **argv)
{
	static uint32_t a[FBREAD_SIDE], b[FBREAD_SIDE];
	uint32_t w, h;
	bool turn;
	const uint32_t *px;

	if (argc != 2) {
		fprintf(stderr, "usage: zycap-fbdev-check FBDEV.C\n");
		return 2;
	}

	/* The Brick's: 1024x768, two pages, rows as wide as the picture */
	{
		fbread_geom g = { .xres = 1024, .yres = 768, .bpp = 32, .red = 16, .green = 8, .blue = 0,
		                  .line = 1024 * 4, .len = (size_t)1024 * 4 * 768 * 2 };
		uint8_t *m = made(&g, 2, 768, 0);
		uint32_t *panel = malloc((size_t)1024 * 768 * 4), *up = malloc((size_t)1024 * 768 * 4);

		check(fbread_ok(&g) && fbread_size(&g, false, &w, &h, &turn) && w == 1024 && h == 768 && !turn &&
		      fbread_aspect(w, h) == (1024u << 16) / 768, "the Brick's 1024x768: that size, upright, 4:3 in 16.16");
		px = fbread_copy(m, &g, false, panel, up, a, b);
		check(px && all_marks(px, 1024, 768, 0, 0), "page 1 shown (yoffset 0): every pixel its own");
		g.yoffset = 768;
		px = fbread_copy(m, &g, false, panel, up, a, b);
		check(px && all_marks(px, 1024, 768, 0, 1), "after a flip (yoffset 768): page 2, every pixel its own");
		g.yoffset = 769;
		check(!fbread_ok(&g) && !fbread_copy(m, &g, false, panel, up, a, b),
		      "a page that would end past the mapping: nothing read");
		free(m);
		free(panel);
		free(up);
	}

	/* Rows wider than the picture, the picture further right, the other colour order */
	{
		fbread_geom g = { .xres = 640, .yres = 480, .xoffset = 16, .bpp = 32, .red = 0, .green = 8, .blue = 16,
		                  .line = 700 * 4, .len = (size_t)700 * 4 * 480 };
		uint8_t *m = made(&g, 1, 480, 1);
		uint32_t *panel = malloc((size_t)640 * 480 * 4), *up = malloc((size_t)640 * 480 * 4);

		px = fbread_copy(m, &g, false, panel, up, a, b);
		check(px && all_marks(px, 640, 480, 16, 0),
		      "padded rows, a picture 16 pixels in, R and B the other way: each pixel its own, as XRGB8888");
		free(m);
		free(panel);
		free(up);
	}

	/* Half: each 2 x 2 block's mean, rounded, as cpuread.c's */
	{
		fbread_geom g = { .xres = 8, .yres = 6, .bpp = 32, .red = 16, .green = 8, .blue = 0, .line = 8 * 4,
		                  .len = (size_t)8 * 4 * 6 };
		uint32_t m[8 * 6], panel[4 * 3], up[4 * 3];
		int ok = 1;

		for (int i = 0; i < 8 * 6; i++) m[i] = (uint32_t)(i * 37 % 256) << 16 | (uint32_t)(i * 91 % 256) << 8 | (uint32_t)(i * 53 % 256);
		check(fbread_size(&g, true, &w, &h, &turn) && w == 4 && h == 2, "8x6 halved: 4x2 (an odd 3 made even)");
		px = fbread_copy((const uint8_t *)m, &g, true, panel, up, a, b);
		for (uint32_t y = 0; px && y < h; y++)
			for (uint32_t x = 0; x < w; x++) {
				const uint32_t q[4] = { m[2 * y * 8 + 2 * x], m[2 * y * 8 + 2 * x + 1], m[(2 * y + 1) * 8 + 2 * x],
				                        m[(2 * y + 1) * 8 + 2 * x + 1] };
				uint32_t want = 0;

				for (int s = 0; s < 24; s += 8) {
					uint32_t sum = 2;

					for (int k = 0; k < 4; k++) sum += q[k] >> s & 0xff;
					want |= (sum >> 2 & 0xff) << s;
				}
				ok &= px[y * w + x] == want;
			}
		check(px && ok, "each half pixel the rounded mean of its four");
	}

	/* A framebuffer on its side (720x1280) comes out 1280x720, upright. The
	 * Smart Pro's fb0 is 1280x720, turned onto its panel by TrimUI's kernel
	 * (src/device/smartpro_profile.c), so there nothing turns; this is for
	 * a panel whose framebuffer is not turned for it */
	{
		fbread_geom g = { .xres = 720, .yres = 1280, .bpp = 32, .red = 16, .green = 8, .blue = 0, .line = 720 * 4,
		                  .len = (size_t)720 * 4 * 1280 * 2 };
		uint8_t *m = made(&g, 2, 1280, 0);
		uint32_t *panel = malloc((size_t)1280 * 720 * 4), *up = malloc((size_t)1280 * 720 * 4);
		int ok = 1;

		g.yoffset = 1280;
		check(fbread_size(&g, false, &w, &h, &turn) && w == 1280 && h == 720 && turn,
		      "a 720x1280 framebuffer: a 1280x720 picture, turned");
		px = fbread_copy(m, &g, false, panel, up, a, b);
		/* Upright by a rule of its own: the picture's row r, column c is
		 * the panel's column r, row 1279 - c */
		for (uint32_t r = 0; px && r < h; r += 7)
			for (uint32_t c = 0; c < w; c += 5) ok &= px[(size_t)r * w + c] == mark(r, 1279 - c, 1);
		check(px && ok, "upright: each pixel where the panel's turn puts it, from the page shown");
		check(fbread_size(&g, true, &w, &h, &turn) && w == 640 && h == 360, "halved: 640x360");
		free(m);
		free(panel);
		free(up);
	}

	/* NV12, by Share Screen's to_i420 numbers: white, black, and a picture of
	 * colours checked against a sum of its own */
	{
		uint32_t px[4 * 2];
		uint8_t out[4 * 2 * 3 / 2];
		int ok = 1;

		for (int i = 0; i < 8; i++) px[i] = 0xffffffu;
		fbread_nv12(px, 4, 2, out);
		for (int i = 0; i < 8; i++) ok &= out[i] == 235;
		for (int i = 8; i < 12; i++) ok &= out[i] == 128;
		check(ok, "NV12: white is Y 235, U and V 128");
		for (int i = 0; i < 8; i++) px[i] = 0;
		fbread_nv12(px, 4, 2, out);
		ok = 1;
		for (int i = 0; i < 8; i++) ok &= out[i] == 16;
		for (int i = 8; i < 12; i++) ok &= out[i] == 128;
		check(ok, "NV12: black is Y 16, U and V 128");
		for (int i = 0; i < 8; i++) px[i] = (uint32_t)(i * 31 % 256) << 16 | (uint32_t)(i * 67 % 256) << 8 | (uint32_t)(i * 113 % 256);
		fbread_nv12(px, 4, 2, out);
		ok = 1;
		for (int i = 0; i < 8; i++) {
			const int R = (int)(px[i] >> 16 & 255), G = (int)(px[i] >> 8 & 255), B = (int)(px[i] & 255);

			ok &= out[i] == (uint8_t)((66 * R + 129 * G + 25 * B + 128 + 16 * 256) >> 8);
		}
		for (int c = 0; c < 4; c += 2) {
			const int R = (int)(px[c] >> 16 & 255), G = (int)(px[c] >> 8 & 255), B = (int)(px[c] & 255);

			ok &= out[8 + c] == (uint8_t)((-38 * R - 74 * G + 112 * B + 128 + 128 * 256) >> 8);
			ok &= out[8 + c + 1] == (uint8_t)((112 * R - 94 * G - 18 * B + 128 + 128 * 256) >> 8);
		}
		check(ok, "NV12: each Y its pixel's, each U and V by turns its block's top-left pixel's");
	}

	/* What is not read */
	{
		const fbread_geom ok = { .xres = 64, .yres = 48, .bpp = 32, .red = 16, .green = 8, .blue = 0, .line = 64 * 4,
		                         .len = (size_t)64 * 4 * 48 };
		fbread_geom g;

		g = ok; g.bpp = 16;
		check(!fbread_ok(&g), "16 bits a pixel: not read");
		g = ok; g.line = 63 * 4;
		check(!fbread_ok(&g), "rows shorter than the picture: not read");
		g = ok; g.red = 8; g.green = 16;
		check(!fbread_ok(&g), "another colour order: not read");
		g = ok; g.xres = 4097; g.line = 4097 * 4; g.len = (size_t)4097 * 4 * 48;
		check(!fbread_ok(&g), "a side over 4096: not read");
		g = ok; g.xres = 0;
		check(!fbread_ok(&g) && !fbread_size(&g, false, &w, &h, &turn), "no picture: nothing");
		g = ok; g.len -= 1;
		check(!fbread_ok(&g), "a mapping one byte short of the page: not read");
	}

	/* fbdev.c: it reads fb0, and of the display engine only what its layer has */
	{
		char *s = text_of(argv[1]);

		check(s != NULL, "fbdev.c read");
		if (s) {
			check(strstr(s, "O_RDONLY") && !strstr(s, "O_RDWR") && !strstr(s, "O_WRONLY"), "fb0 opened to read alone");
			check(strstr(s, "PROT_READ") && !strstr(s, "PROT_WRITE"), "fb0 mapped to read alone");
			check(strstr(s, "FBIOGET_VSCREENINFO") && strstr(s, "FBIOGET_FSCREENINFO") && !strstr(s, "FBIOPUT") &&
			      !strstr(s, "FBIOPAN") && !strstr(s, "FBIOBLANK") && !strstr(s, "FBIO_WAITFORVSYNC"),
			      "the two GET ioctls, and no setting, pan, blank or wait asked of fb0");
			check(strstr(s, "sunxi_layer_get(") && !strstr(s, "sunxi_layer_set(") && !strstr(s, "sunxi_layer_clear(") &&
			      !strstr(s, "LAYER_SET"), "the display engine asked, and never told");
			check(!strstr(s, "return g_map") && !strstr(s, "return (const uint8_t *)g_map"),
			      "the look gives its own copy, never the mapping");
			free(s);
		}
	}

	if (fails) {
		printf("zycap-fbdev-check: %d failed\n", fails);
		return 1;
	}
	printf("zycap-fbdev-check: the shown page, each pixel its own, upright and halved as cpuread.c; fb0 only read\n");
	return 0;
}
