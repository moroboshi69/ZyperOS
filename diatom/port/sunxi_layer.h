/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* Vendored from ZyperOS src/sunxi_layer.h, which is where it is changed. Copy it
 * back here whole, below this note, when it changes there: make check fails
 * while the two differ (tools/check-copies.py). */
/* The A133's display engine's layer of ZyperOS's own: what portkeys shows
 * over a port (the volume bar, "Getting hot", over your PICO-8 the disc and
 * On-Screen Stats) on the Brick, the Brick Pro and the Smart Pro, whose panel
 * is no DRM display with a cursor window to borrow (tools/pklayer.h); and the
 * sign of a recording or of a share at the home and in a game, the launcher's
 * and Diatom's (src/sunxisign.h). One layer for the three, as they share the
 * Pixel 2's cursor window: one of them has the display at a time, and each
 * takes its picture down before it lets go of it.
 *
 * The engine, Allwinner's disp2 (the kernel's drivers/video/fbdev/sunxi/disp2),
 * blends four channels of four layers each onto the panel. fb0 is channel 1,
 * layer 0, at zorder 0 (dev_fb.c), and every program's flip pans that layer
 * alone (sunxi_fb_pan_display reads its config back and sets it again); no
 * other program of ours sets a layer, and the GPU's display half (dc_sunxi)
 * only pans fb0. TrimUI's own system shows its volume,
 * brightness and battery notices the same way: its trimui_osdd sets channel 2
 * and channel 3, layer 0, at zorder 8 and 12, above fb0's, with the engine's
 * layer commands on /dev/disp. So channel 2, layer 0, at zorder 8 is the
 * overlay's here, as it is stock's: nothing else may take it.
 *
 * Its pixels are a dma-buf, given by its fd with DISP_LAYER_SET_CONFIG2: the
 * driver maps it through the engine's IOMMU (de/disp_manager.c's
 * disp_mgr_set_layer_config2, disp_dma_map), as it maps fb0's own ION memory
 * (dev_disp.c's __disp_ion_alloc_coherent). Never fb0's memory: its size and
 * its pages are what every program reads and flips (yres_virtual, smem_len),
 * and the splash and usbdrive draw on its last page.
 *
 * A layer's change is written at the next vertical blank (the vsync
 * interrupt's disp_sync_all), never in the middle of a frame.
 *
 * A SHARE'S SIGN SAYS THAT IT IS ONE. A layer's config has a number, `id`, that
 * the driver keeps, gives back (DISP_LAYER_GET_CONFIG2) and does nothing with;
 * a layer turned off has none. A share's sign has sunxi_sign_id's there: that
 * it is one, and the program that put it up. The capture reads it for each
 * picture (src/zycap/fb/fbdev.c, sunxi_sign_up), and gives a share none
 * without it, as src/recplane.h's mark on a DRM display.
 *
 * ONE LOCK. The driver copies a config through one buffer for every program and
 * takes no lock for SET_CONFIG2 or GET_CONFIG2, so a question asked while
 * another program sets its layer could change what that one sets. All of ours
 * ask and set under one lock file, held around the ioctl alone. Whoever sets
 * waits a moment for it and then sets all the same: a program stopped in
 * between must not take the bar away. Whoever asks and does not get it has no
 * answer, which is no sign.
 *
 * Header only, so a build for a handheld with no such engine links none of it:
 * the launcher's Brick file turns the layer off as it starts
 * (src/device/brick.c), portkeys's backend shows and hides it
 * (tools/pklayer_sunxi.c), and so does src/sunxisign.c.
 * tools/pklayer-check.c and tools/sunxisign-check.c hold it.
 *
 * Under either license above, as src/recplane.h: Diatom carries a copy. */
#ifndef ZYPEROS_SUNXI_LAYER_H
#define ZYPEROS_SUNXI_LAYER_H

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/file.h>
#include <sys/types.h>
#include <unistd.h>

/* /dev/disp's commands (include/video/sunxi_display2.h): a plain number,
 * and four unsigned longs, the screen first. The screen's size is the ioctl's
 * return value; a layer's config is the second word, their count the third. */
#define SUNXI_DISP_GET_SCN_WIDTH     0x07
#define SUNXI_DISP_GET_SCN_HEIGHT    0x08
#define SUNXI_DISP_LAYER_SET_CONFIG2 0x49
#define SUNXI_DISP_LAYER_GET_CONFIG2 0x4a

/* The overlay's layer, and its place among the engine's: above fb0's (0) */
#define SUNXI_OVERLAY_CHANNEL 2
#define SUNXI_OVERLAY_LAYER   0
#define SUNXI_OVERLAY_ZORDER  8

/* The values the driver gives fb0's own layer (dev_fb.c; the v1 config's
 * eotf as disp_manager.c makes it): ARGB8888 (MSB A, R, G, B), BT.601, no
 * transfer function */
#define SUNXI_FORMAT_ARGB8888 0x000
#define SUNXI_COLOR_BT601     0x104
#define SUNXI_EOTF_UNDEF      0x002

/* The kernel's disp_layer_config2, written out: its rect64s are 32.32 fixed
 * point, its bools a byte, its enums four bytes */
typedef struct { int32_t x, y; uint32_t w, h; } sunxi_rect;
typedef struct { uint32_t w, h; } sunxi_rectsz;
typedef struct { int64_t x, y, w, h; } sunxi_rect64;

typedef struct {
	int32_t      fd;               /* the dma-buf */
	sunxi_rectsz size[3];          /* the buffer, in pixels */
	uint32_t     align[3];         /* a row's alignment in bytes, 0 none */
	uint32_t     format;
	uint32_t     color_space;
	int32_t      trd_right_fd;
	bool         pre_multiply;
	sunxi_rect64 crop;             /* the part of the buffer shown */
	uint32_t     flags, scan, eotf;
	int32_t      depth;
	uint32_t     fbd_en;
	int32_t      metadata_fd;
	uint32_t     metadata_size, metadata_flag;
} sunxi_fb_info2;

typedef struct {
	uint32_t   mode;               /* 0 a buffer, 1 a color */
	uint8_t    zorder;
	uint8_t    alpha_mode;         /* 0 the pixels', 1 global, 2 both */
	uint8_t    alpha_value;
	sunxi_rect screen_win;         /* where on the panel */
	bool       b_trd_out;
	uint32_t   out_trd_mode;
	union {
		uint32_t       color;
		sunxi_fb_info2 fb;
	};
	uint32_t   id;
	struct { bool used; uint32_t mode, b_row, b_col; int32_t cof_fd; } atw;
	uint32_t   transform;
	struct {
		uint8_t en, demo_en;
		sunxi_rect demo_win;
		uint8_t y_strength, u_strength, v_strength, th_ver_line, th_hor_line;
	} snr;
} sunxi_layer_info2;

typedef struct {
	sunxi_layer_info2 info;
	bool     enable;
	uint32_t channel, layer_id;
} sunxi_layer_config2;

/* The kernel's own layout on arm64, as gcc lays out the pinned tree's
 * header (and the stock trimui_osdd's v1 config agrees where the two meet) */
_Static_assert(sizeof(sunxi_layer_config2) == 0xe0, "disp_layer_config2 is 0xe0 bytes");
_Static_assert(offsetof(sunxi_layer_config2, info.zorder) == 0x04 &&
               offsetof(sunxi_layer_config2, info.alpha_mode) == 0x05 &&
               offsetof(sunxi_layer_config2, info.screen_win) == 0x08 &&
               offsetof(sunxi_layer_config2, info.fb.fd) == 0x20 &&
               offsetof(sunxi_layer_config2, info.fb.size) == 0x24 &&
               offsetof(sunxi_layer_config2, info.fb.align) == 0x3c &&
               offsetof(sunxi_layer_config2, info.fb.format) == 0x48 &&
               offsetof(sunxi_layer_config2, info.fb.color_space) == 0x4c &&
               offsetof(sunxi_layer_config2, info.fb.trd_right_fd) == 0x50 &&
               offsetof(sunxi_layer_config2, info.fb.pre_multiply) == 0x54 &&
               offsetof(sunxi_layer_config2, info.fb.crop) == 0x58 &&
               offsetof(sunxi_layer_config2, info.fb.flags) == 0x78 &&
               offsetof(sunxi_layer_config2, info.fb.eotf) == 0x80 &&
               offsetof(sunxi_layer_config2, info.fb.metadata_fd) == 0x8c &&
               offsetof(sunxi_layer_config2, info.fb.metadata_flag) == 0x94 &&
               offsetof(sunxi_layer_config2, info.id) == 0x98 &&
               offsetof(sunxi_layer_config2, info.atw) == 0x9c &&
               offsetof(sunxi_layer_config2, info.atw.cof_fd) == 0xac &&
               offsetof(sunxi_layer_config2, info.transform) == 0xb0 &&
               offsetof(sunxi_layer_config2, info.snr) == 0xb4 &&
               offsetof(sunxi_layer_config2, enable) == 0xd0 &&
               offsetof(sunxi_layer_config2, channel) == 0xd4 &&
               offsetof(sunxi_layer_config2, layer_id) == 0xd8,
               "disp_layer_config2's members where the kernel has them");

/* The overlay's layer off. The driver clears the rest of an off layer's
 * config itself (dev_disp.c), and maps nothing for it. */
static inline void sunxi_layer_off(sunxi_layer_config2 *c)
{
	memset(c, 0, sizeof *c);
	c->channel = SUNXI_OVERLAY_CHANNEL;
	c->layer_id = SUNXI_OVERLAY_LAYER;
}

/* The overlay's layer showing the dma-buf `fd`: rows of `bw` pixels,
 * premultiplied ARGB8888, `bh` of them, of which the w x h at the top left
 * goes on the pw x ph panel with its top left at (x, y), pixel for pixel.
 * What falls off the panel is cut away, the crop moved with the window. Over
 * the program's layer with each pixel's own alpha. False, with the layer
 * off in `c`, when no part of it is on the panel or it is no such picture. */
static inline bool sunxi_layer_show(sunxi_layer_config2 *c, int fd, int bw, int bh, int x, int y,
                                    int w, int h, int pw, int ph)
{
	int cx = 0, cy = 0, i;

	sunxi_layer_off(c);
	if (fd < 0 || w <= 0 || h <= 0 || w > bw || h > bh) return false;
	if (x < 0) {
		cx = -x;
		w += x;
		x = 0;
	}
	if (y < 0) {
		cy = -y;
		h += y;
		y = 0;
	}
	if (x + w > pw) w = pw - x;
	if (y + h > ph) h = ph - y;
	if (w <= 0 || h <= 0) return false;
	c->enable = true;
	c->info.mode = 0;
	c->info.zorder = SUNXI_OVERLAY_ZORDER;
	c->info.alpha_mode = 0;
	c->info.alpha_value = 0xff;
	c->info.screen_win = (sunxi_rect){ x, y, (uint32_t)w, (uint32_t)h };
	c->info.fb.fd = fd;
	for (i = 0; i < 3; i++) c->info.fb.size[i] = (sunxi_rectsz){ (uint32_t)bw, (uint32_t)bh };
	c->info.fb.format = SUNXI_FORMAT_ARGB8888;
	c->info.fb.color_space = SUNXI_COLOR_BT601;
	c->info.fb.trd_right_fd = -1;
	c->info.fb.pre_multiply = true;
	c->info.fb.crop = (sunxi_rect64){ (int64_t)cx << 32, (int64_t)cy << 32, (int64_t)w << 32, (int64_t)h << 32 };
	c->info.fb.eotf = SUNXI_EOTF_UNDEF;
	c->info.fb.metadata_fd = -1;
	c->info.atw.cof_fd = -1;
	return true;
}

/* The words DISP_LAYER_SET_CONFIG2 takes for the one config `c`: screen 0 */
static inline void sunxi_layer_args(unsigned long a[4], const sunxi_layer_config2 *c)
{
	a[0] = 0;
	a[1] = (unsigned long)(uintptr_t)c;
	a[2] = 1;
	a[3] = 0;
}

/* ION as the 4.9 kernel has it (drivers/staging/android/uapi/ion.h): a
 * handle for an allocation, a dma-buf fd shared from it, the handle let go
 * of (the dma-buf keeps the memory). The heap is the device tree's heap_cma,
 * id 4 (ION_HEAP_TYPE_DMA). */
struct sunxi_ion_alloc  { size_t len, align; unsigned int heap_id_mask, flags; int handle; };
struct sunxi_ion_fd     { int handle, fd; };
struct sunxi_ion_handle { int handle; };
#define SUNXI_ION_IOC_ALLOC 0xc0204900u
#define SUNXI_ION_IOC_FREE  0xc0044901u
#define SUNXI_ION_IOC_SHARE 0xc0084904u
#define SUNXI_ION_HEAP_CMA  (1u << 4)
_Static_assert(sizeof(struct sunxi_ion_alloc) == 32, "ion_allocation_data is 32 bytes on arm64");

/* /dev/disp's ioctl, so a check can stand in for the driver */
typedef int (*sunxi_ioctl_fn)(int fd, unsigned long request, void *arg);

/* The one lock of the layer, by its file: the number to let go of
 * (sunxi_layer_unlock), -1 where it was not to be had in SUNXI_LAYER_TRIES ms */
#ifndef SUNXI_LAYER_LOCK
#define SUNXI_LAYER_LOCK "/tmp/zyperos-layer.lock"
#endif
#define SUNXI_LAYER_TRIES 20
static inline int sunxi_layer_lock(void)
{
	static int fd = -1;
	int i;

	if (fd < 0 && (fd = open(SUNXI_LAYER_LOCK, O_RDWR | O_CREAT | O_CLOEXEC, 0600)) < 0) return -1;
	for (i = 0; flock(fd, LOCK_EX | LOCK_NB) < 0; i++) {
		if ((errno != EWOULDBLOCK && errno != EINTR) || i >= SUNXI_LAYER_TRIES) return -1;
		usleep(1000);
	}
	return fd;
}
static inline void sunxi_layer_unlock(int lock)
{
	if (lock >= 0) flock(lock, LOCK_UN);
}

/* `c` on the display engine through /dev/disp `disp`: 0 taken, -1 not */
static inline int sunxi_layer_set(int disp, sunxi_ioctl_fn io, const sunxi_layer_config2 *c)
{
	unsigned long a[4];
	int lock, r, why;

	if (disp < 0) return -1;
	sunxi_layer_args(a, c);
	lock = sunxi_layer_lock();
	r = io(disp, SUNXI_DISP_LAYER_SET_CONFIG2, a) < 0 ? -1 : 0;
	why = errno;
	sunxi_layer_unlock(lock);
	errno = why;
	return r;
}

/* What the overlay's layer has now: false for no answer */
static inline bool sunxi_layer_get(int disp, sunxi_ioctl_fn io, sunxi_layer_config2 *c)
{
	unsigned long a[4];
	int lock;
	bool got;

	memset(c, 0, sizeof *c);
	c->channel = SUNXI_OVERLAY_CHANNEL;
	c->layer_id = SUNXI_OVERLAY_LAYER;
	if (disp < 0 || (lock = sunxi_layer_lock()) < 0) return false;
	/* One entry: the driver copies as many as it is told, into room for 16 */
	sunxi_layer_args(a, c);
	got = io(disp, SUNXI_DISP_LAYER_GET_CONFIG2, a) >= 0;
	sunxi_layer_unlock(lock);
	return got;
}

/* The `id` of a share's sign that this program puts up; 0 for no share's */
#define SUNXI_SIGN_SHARE 0xA5C00000u       /* ten bits, over the program's number */
#define SUNXI_SIGN_PID   0x003fffffu       /* the largest that Linux gives one */
static inline uint32_t sunxi_sign_id(bool share, long pid)
{
	return share && pid > 1 && pid <= (long)SUNXI_SIGN_PID ? SUNXI_SIGN_SHARE | (uint32_t)pid : 0;
}

/* `c`, as the engine gave it, is a share's sign that a player sees on a panel
 * of pw x ph: on, over fb0's layer, whole on the panel, and put up by a
 * program that still runs */
#define SUNXI_SIGN_LEAST 8                 /* pixels a side: no speck is a sign */
static inline bool sunxi_sign_up(const sunxi_layer_config2 *c, int pw, int ph)
{
	const sunxi_rect *w = &c->info.screen_win;
	const pid_t pid = (pid_t)(c->info.id & SUNXI_SIGN_PID);

	if (!c->enable || c->channel != SUNXI_OVERLAY_CHANNEL || c->layer_id != SUNXI_OVERLAY_LAYER) return false;
	if ((c->info.id & ~SUNXI_SIGN_PID) != SUNXI_SIGN_SHARE || pid <= 1) return false;
	if (c->info.mode != 0 || c->info.zorder == 0 || (c->info.alpha_mode != 0 && !c->info.alpha_value)) return false;
	if (pw <= 0 || ph <= 0 || w->x < 0 || w->y < 0 || w->w < SUNXI_SIGN_LEAST || w->h < SUNXI_SIGN_LEAST) return false;
	if ((int64_t)w->x + w->w > pw || (int64_t)w->y + w->h > ph) return false;
	return kill(pid, 0) == 0 || errno == EPERM;
}

/* One allocation through /dev/ion's file `ion`, on the CMA heap: its dma-buf,
 * -1 for none. The handle is let go of at once, the dma-buf keeping the
 * memory; one the kernel would not let go of goes with /dev/ion's file, which
 * the caller closes right after. */
static inline int sunxi_ion_buffer(int ion, sunxi_ioctl_fn io, size_t len)
{
	struct sunxi_ion_alloc al = { len, 0, SUNXI_ION_HEAP_CMA, 0, 0 };
	struct sunxi_ion_fd sh;
	struct sunxi_ion_handle fr;
	bool ok;

	if (io(ion, SUNXI_ION_IOC_ALLOC, &al) < 0) return -1;
	sh.handle = al.handle;
	sh.fd = -1;
	ok = io(ion, SUNXI_ION_IOC_SHARE, &sh) >= 0 && sh.fd >= 0;
	fr.handle = al.handle;
	io(ion, SUNXI_ION_IOC_FREE, &fr);
	return ok ? sh.fd : -1;
}

/* The overlay's layer off: as the launcher starts, as portkeys starts and
 * whenever the last thing up goes. A frame left on the layer by a portkeys
 * killed with it up would stay over everything after, since closing
 * /dev/disp changes nothing (the kernel's CONFIG_DISP2_SUNXI_SATA_TEST, as
 * TrimUI's) and the engine keeps a layer's config until it is set again. */
static inline int sunxi_layer_clear(int disp, sunxi_ioctl_fn io)
{
	sunxi_layer_config2 c;

	sunxi_layer_off(&c);
	return sunxi_layer_set(disp, io, &c);
}

#endif
