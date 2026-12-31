/* SPDX-License-Identifier: GPL-3.0-only */
/* What src/zycap/fb/fbdev.c takes from <linux/fb.h>, for
 * tools/sunxisign-check.c on a computer that has no Linux headers. The names
 * and the two numbers are the kernel's; only the fields that are read are here. */
#ifndef ZYPEROS_FBSTUB_FB_H
#define ZYPEROS_FBSTUB_FB_H
#include <stdint.h>

#define FBIOGET_VSCREENINFO 0x4600
#define FBIOGET_FSCREENINFO 0x4602
struct fb_bitfield { uint32_t offset, length, msb_right; };
struct fb_var_screeninfo {
	uint32_t xres, yres, xres_virtual, yres_virtual, xoffset, yoffset, bits_per_pixel;
	struct fb_bitfield red, green, blue, transp;
};
struct fb_fix_screeninfo { uint32_t smem_len, line_length; };
#endif
