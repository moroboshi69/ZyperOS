/* SPDX-License-Identifier: GPL-3.0-only */
/* See panel.h. */
#include "panel.h"
#include "sign.h"

#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/dma-buf.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define P(x) ((uint64_t)(uintptr_t)(x))
/* A buffer not shown in this many looks is not a game's next one */
#define UNSEEN 90

static int      g_card = -1;
static panel_fb g_kept[PANEL_KEEP];
static unsigned g_made, g_looks;
static bool     g_sign_asked, g_sign;    /* a share's sign is looked for; it was there at the last look */

static void let_go(panel_fb *f)
{
	if (f->made) close(f->buf);
	memset(f, 0, sizeof *f);
}

/* The kernel gave a handle for each buffer of a framebuffer, one for two
 * planes in the same */
static void handles_gone(int fd, const struct drm_mode_fb_cmd2 *b)
{
	for (int i = 0; i < 4; i++) {
		bool had = !b->handles[i];

		for (int k = 0; k < i; k++) had |= b->handles[k] == b->handles[i];
		if (!had) ioctl(fd, DRM_IOCTL_GEM_CLOSE, &(struct drm_gem_close){ .handle = b->handles[i] });
	}
}

/* What stands behind the last row of a plane's framebuffer, where a share's
 * sign has its mark (src/recplane.h). Read only of what lies over the frame and
 * can be a sign, and only while a share is served: the frame itself is a large
 * buffer that the GPU has in hand. */
static void mark_of(int fd, const struct drm_mode_fb_cmd2 *b, sign_plane *to)
{
	const size_t at = (size_t)b->offsets[0] + (size_t)b->pitches[0] * b->height, end = at + sizeof to->mark;
	struct drm_prime_handle h = { .handle = b->handles[0], .flags = DRM_CLOEXEC };
	struct dma_buf_sync s = { DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ };
	void *m = MAP_FAILED;

	if (!b->handles[0] || b->pixel_format != SIGN_FMT ||
	    ioctl(fd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &h) < 0)
		return;
	/* The buffer is a file as long as it has memory */
	if (lseek(h.fd, 0, SEEK_END) >= (off_t)end) m = mmap(NULL, end, PROT_READ, MAP_SHARED, h.fd, 0);
	if (m != MAP_FAILED) {
		ioctl(h.fd, DMA_BUF_IOCTL_SYNC, &s);
		memcpy(&to->mark, (const uint8_t *)m + at, sizeof to->mark);
		s.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
		ioctl(h.fd, DMA_BUF_IOCTL_SYNC, &s);
		munmap(m, end);
	}
	close(h.fd);
	to->lives = to->mark.magic == RECPLANE_SHARE && to->mark.pid > 1 && to->mark.pid <= INT_MAX &&
	            (kill((pid_t)to->mark.pid, 0) == 0 || errno == EPERM);
}

/* The largest framebuffer a plane shows: what is above it is somebody's bar,
 * pointer or pill. Whether one of those is a share's sign is seen in the same
 * look, so it is said of the frame it was over. */
static uint32_t shown(int fd, struct drm_mode_fb_cmd2 *is)
{
	uint32_t ids[64], best = 0;
	struct drm_mode_get_plane_res r = { .plane_id_ptr = P(ids), .count_planes = 64 };
	uint64_t most = 0;
	static sign_plane seen[64];
	static struct drm_mode_fb_cmd2 over[64];
	int n = 0, frame = -1;

	if (ioctl(fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &r) < 0) return 0;
	for (uint32_t i = 0; i < r.count_planes && i < 64; i++) {
		struct drm_mode_get_plane p = { .plane_id = ids[i] };
		struct drm_mode_fb_cmd2 b;

		if (ioctl(fd, DRM_IOCTL_MODE_GETPLANE, &p) < 0 || !p.crtc_id || !p.fb_id) continue;
		b = (struct drm_mode_fb_cmd2){ .fb_id = p.fb_id };
		if (ioctl(fd, DRM_IOCTL_MODE_GETFB2, &b) < 0) continue;
		seen[n] = (sign_plane){ .crtc = p.crtc_id, .fb = p.fb_id, .w = b.width, .h = b.height, .fmt = b.pixel_format };
		over[n] = b;
		if ((uint64_t)b.width * b.height > most) {
			most = (uint64_t)b.width * b.height;
			best = p.fb_id;
			frame = n;
			*is = b;
		}
		n++;
	}
	for (int i = 0; i < n; i++) {
		if (i == frame) continue;
		if (g_sign_asked) mark_of(fd, &over[i], &seen[i]);
		handles_gone(fd, &over[i]);
	}
	g_sign = sign_up(seen, n);
	return best;
}

static bool card_open(void)
{
	for (int i = 0; i < 4 && g_card < 0; i++) {
		struct drm_set_client_cap all = { DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1 };
		struct drm_mode_get_plane_res r = { 0 };
		char name[32];

		snprintf(name, sizeof name, "/dev/dri/card%d", i);
		if ((g_card = open(name, O_RDWR | O_CLOEXEC)) < 0) continue;
		ioctl(g_card, DRM_IOCTL_DROP_MASTER, 0);
		if (ioctl(g_card, DRM_IOCTL_SET_CLIENT_CAP, &all) < 0 ||
		    ioctl(g_card, DRM_IOCTL_MODE_GETPLANERESOURCES, &r) < 0 || !r.count_planes) {
			close(g_card);         /* a GPU with no display of its own */
			g_card = -1;
		}
	}
	return g_card >= 0;
}

const panel_fb *panel_shows(void)
{
	struct drm_mode_fb_cmd2 b = { 0 };
	struct drm_prime_handle h = { .flags = DRM_CLOEXEC };
	panel_fb *to = NULL;
	struct stat st;
	int r;

	g_sign = false;
	if (g_card < 0 && !card_open()) return NULL;
	g_looks++;
	for (int i = 0; i < PANEL_KEEP; i++)
		if (g_kept[i].made && g_looks - g_kept[i].seen > UNSEEN) let_go(&g_kept[i]);
	if (!shown(g_card, &b)) return NULL;
	h.handle = b.handles[0];
	r = ioctl(g_card, DRM_IOCTL_PRIME_HANDLE_TO_FD, &h);
	handles_gone(g_card, &b);
	if (r < 0) return NULL;
	/* The buffer itself says which it is: a framebuffer's number is given
	 * again to another program's once its own is gone */
	if (fstat(h.fd, &st) != 0) st.st_ino = 0;
	for (int i = 0; i < PANEL_KEEP; i++) {
		panel_fb *f = &g_kept[i];

		if (f->made && st.st_ino && f->ino == st.st_ino && f->w == b.width && f->h == b.height &&
		    f->fmt == b.pixel_format && f->off == b.offsets[0] && f->pitch == b.pitches[0]) {
			close(h.fd);
			f->seen = g_looks;
			return f;
		}
		if (!to || (to->made && (!f->made || f->seen < to->seen))) to = f;
	}
	let_go(to);
	*to = (panel_fb){ ++g_made, h.fd, b.width, b.height, b.pixel_format, b.offsets[0], b.pitches[0],
	                  b.flags & DRM_MODE_FB_MODIFIERS ? b.modifier[0] : 0, st.st_ino, g_looks };
	return to;
}

void panel_sign(bool ask)
{
	g_sign_asked = ask;
	if (!ask) g_sign = false;
}

bool panel_signed(void) { return g_sign; }

/* Confirm the sign without exporting, mapping or caching a second
 * framebuffer. Release the primary handle returned by shown too. */
void panel_confirm(void)
{
	struct drm_mode_fb_cmd2 b = { 0 };

	g_sign = false;
	if (g_sign_asked && g_card >= 0 && shown(g_card, &b)) handles_gone(g_card, &b);
}

const panel_fb *panel_kept(int i) { return &g_kept[i]; }

void panel_close(void)
{
	for (int i = 0; i < PANEL_KEEP; i++) let_go(&g_kept[i]);
	if (g_card >= 0) close(g_card);
	g_card = -1;
}
