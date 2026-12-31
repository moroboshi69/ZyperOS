/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* Vendored from ZyperOS src/sunxisign.h, which is where it is changed. Copy it
 * back here whole, below this note, when it changes there: make check fails
 * while the two differ (tools/check-copies.py). */
/* A sign on the panel that is in no picture of it (src/recplane.h, DESIGN.md
 * 11.61), where the display is the A133's engine and no DRM one: the Brick,
 * the Brick Pro and the Smart Pro. The pill goes on the engine's layer of
 * ZyperOS's own (src/sunxi_layer.h) over fb0's, whose pages are what a
 * recording and a share read (src/zycap/fb/fbdev.c): nothing of the frame is
 * drawn again for it, and no pan waits for it.
 *
 * For whoever has the display: the launcher (src/device/brick.c) and Diatom
 * (its port/brick.c, with a copy of these two files). The engine keeps a layer
 * past its program's end, so each takes its own down before it lets go of the
 * display, and the launcher once more as it starts and as it takes the
 * display back, for a program that crashed.
 *
 * One thread at a time. Under either license above, as src/recplane.h. */
#ifndef ZYPEROS_SUNXISIGN_H
#define ZYPEROS_SUNXISIGN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* /dev/disp's file, the caller's, and the panel as the engine scans it: 720 x
 * 1280 on the Smart Pro, where the sign is turned as the kernel turns fb0 */
typedef struct {
	int disp;
	int pw, ph;
} sunxisign_panel;

/* The engine's panel through `disp`; false for none, and for one that fb0 is
 * turned onto in a way that this does not know */
bool sunxisign_panel_of(int disp, sunxisign_panel *p);

/* `px`, w x h of 0xAARRGGBB with straight alpha, its top left at (x, y) of
 * the picture as the player sees it; `share` for the sign of a share. False
 * when it did not go up; what was up before is up still. */
bool sunxisign_show(const sunxisign_panel *p, const uint32_t *px, int w, int h, int x, int y, bool share);

/* The layer off, whoever turned it on */
void sunxisign_hide(const sunxisign_panel *p);

/* The buffers let go of: the sign taken down first (sunxisign_hide) */
void sunxisign_forget(void);

/* What it asks of the system, the check's to replace */
typedef struct {
	int   (*open)(const char *path, int flags);
	int   (*close)(int fd);
	int   (*ioctl)(int fd, unsigned long request, void *arg);
	void *(*map)(int fd, size_t len);          /* NULL for refused */
	void  (*unmap)(void *p, size_t len);
	int   (*read_int)(const char *path);       /* a sysfs number, -1 for none */
} sunxisign_sys;
extern const sunxisign_sys *sunxisign_os;

#endif
