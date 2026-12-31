/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* Vendored from ZyperOS src/sunxisign.c, which is where it is changed. Copy it
 * back here whole, below this note, when it changes there: make check fails
 * while the two differ (tools/check-copies.py). */
/* See sunxisign.h. */
#include "sunxisign.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "recplane.h"        /* the largest sign there is */
#include "sunxi_layer.h"

/* fb0's turn as the kernel writes it (tools/pklayer_sunxi.c has the whole of
 * it): a landscape (x, y) at the panel's (y, W - 1 - x) */
#define FB0_ROTATE     "/sys/class/graphics/fb0/rotate"
#define FB0_ROTATE_270 0x300

static int sys_open(const char *path, int flags) { return open(path, flags); }
static int sys_close(int fd) { return close(fd); }
static int sys_ioctl(int fd, unsigned long request, void *arg) { return ioctl(fd, request, arg); }
static void *sys_map(int fd, size_t len)
{
	void *p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);

	return p == MAP_FAILED ? NULL : p;
}
static void sys_unmap(void *p, size_t len) { munmap(p, len); }
static int sys_read_int(const char *path)
{
	char buf[16];
	const int fd = open(path, O_RDONLY | O_CLOEXEC);
	ssize_t n;

	if (fd < 0) return -1;
	n = read(fd, buf, sizeof buf - 1);
	close(fd);
	if (n <= 0) return -1;
	buf[n] = '\0';
	return atoi(buf);
}

static const sunxisign_sys SYS = { sys_open, sys_close, sys_ioctl, sys_map, sys_unmap, sys_read_int };
const sunxisign_sys *sunxisign_os = &SYS;

/* Three, as tools/pklayer_sunxi.c has them: nothing says when the engine took
 * a switch, so the one switched away from last is not written to either */
#define BUFS 3
#define SIDE(n) (((n) + 15) / 16 * 16)
#define ROOM ((size_t)SIDE(RECPLANE_W) * SIDE(RECPLANE_H) * 4)
static struct {
	int       fd[BUFS];
	uint32_t *map[BUFS];
	int       cur, prev;
	bool      made, none;            /* there are no buffers to be had: said once */
} B = { .fd = { -1, -1, -1 }, .cur = -1, .prev = -1 };

bool sunxisign_panel_of(int disp, sunxisign_panel *p)
{
	unsigned long a[4] = { 0, 0, 0, 0 };
	int rot;

	*p = (sunxisign_panel){ .disp = disp };
	if (disp < 0) return false;
	p->pw = sunxisign_os->ioctl(disp, SUNXI_DISP_GET_SCN_WIDTH, a);
	p->ph = sunxisign_os->ioctl(disp, SUNXI_DISP_GET_SCN_HEIGHT, a);
	/* No file: no turn, as with a kernel that turns nothing */
	if ((rot = sunxisign_os->read_int(FB0_ROTATE)) < 0) rot = 0;
	return p->pw > 0 && p->ph > 0 && rot == (p->ph > p->pw ? FB0_ROTATE_270 : 0);
}

void sunxisign_forget(void)
{
	for (int i = 0; i < BUFS; i++) {
		if (B.map[i]) sunxisign_os->unmap(B.map[i], (ROOM + 4095) & ~(size_t)4095);
		if (B.fd[i] >= 0) sunxisign_os->close(B.fd[i]);
		B.map[i] = NULL;
		B.fd[i] = -1;
	}
	B.made = false;
	B.cur = B.prev = -1;
}

static bool buffers(void)
{
	const size_t len = (ROOM + 4095) & ~(size_t)4095;
	int ion, i;

	if (B.made) return true;
	if (B.none) return false;
	if ((ion = sunxisign_os->open("/dev/ion", O_RDWR | O_CLOEXEC)) >= 0) {
		for (i = 0; i < BUFS; i++)
			if ((B.fd[i] = sunxi_ion_buffer(ion, sunxisign_os->ioctl, len)) < 0 ||
			    !(B.map[i] = sunxisign_os->map(B.fd[i], len)))
				break;
		sunxisign_os->close(ion);
		B.made = i == BUFS;
	}
	if (B.made) return true;
	fprintf(stderr, "sunxisign: no memory for the pill over the screen (%s)\n", strerror(errno));
	sunxisign_forget();
	B.none = true;
	return false;
}

/* The layer takes its colors multiplied by their alpha */
static uint32_t premul(uint32_t v)
{
	const uint32_t a = v >> 24;
	uint32_t out = a << 24;

	if (a == 255) return v;
	for (int c = 0; c < 24; c += 8) out |= (((v >> c & 255) * a + 127) / 255) << c;
	return out;
}

bool sunxisign_show(const sunxisign_panel *p, const uint32_t *px, int w, int h, int x, int y, bool share)
{
	const bool turned = p->ph > p->pw;
	const int ww = turned ? h : w, wh = turned ? w : h, bw = SIDE(ww);
	sunxi_layer_config2 c;
	uint32_t *to;
	int k;

	if (p->disp < 0 || w < 1 || h < 1 || w > RECPLANE_W || h > RECPLANE_H || !buffers()) return false;
	for (k = 0; k == B.cur || k == B.prev; k++) {}
	if (!sunxi_layer_show(&c, B.fd[k], bw, wh, turned ? y : x, turned ? p->ph - x - w : y, ww, wh, p->pw, p->ph))
		return false;
	to = B.map[k];
	for (int j = 0; j < h; j++)
		for (int i = 0; i < w; i++) {
			const uint32_t v = premul(px[(size_t)j * (size_t)w + (size_t)i]);

			if (turned) to[(size_t)(w - 1 - i) * (size_t)bw + (size_t)j] = v;
			else        to[(size_t)j * (size_t)bw + (size_t)i] = v;
		}
	c.info.id = sunxi_sign_id(share, (long)getpid());
	if (sunxi_layer_set(p->disp, sunxisign_os->ioctl, &c) < 0) return false;
	B.prev = B.cur;
	B.cur = k;
	return true;
}

void sunxisign_hide(const sunxisign_panel *p)
{
	if (p->disp >= 0 && sunxi_layer_clear(p->disp, sunxisign_os->ioctl) < 0)
		fprintf(stderr, "sunxisign: the layer cannot be turned off (%s)\n", strerror(errno));
}
