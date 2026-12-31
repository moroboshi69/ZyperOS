/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* Vendored from ZyperOS src/recplane.c, which is where it is changed. Copy it
 * back here whole, below this note, when it changes there: make check fails
 * while the two differ (tools/check-copies.py). */
/* See recplane.h. */
#include "recplane.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <unistd.h>

/* Linux's _IOWR('d', nr, type), written out: a Mac's macros pack them
 * differently. The structures are the kernel's drm_mode.h, field for field. */
#define RP_IOWR(nr, size) ((unsigned long)(3u << 30 | (unsigned)(size) << 16 | 'd' << 8 | (nr)))
#define RP_IOW(nr, size)  ((unsigned long)(1u << 30 | (unsigned)(size) << 16 | 'd' << 8 | (nr)))

struct rp_cursor {                     /* DRM_IOCTL_MODE_CURSOR */
	uint32_t flags, crtc_id;
	int32_t  x, y;
	uint32_t width, height, handle;
};
struct rp_create_dumb {                /* DRM_IOCTL_MODE_CREATE_DUMB */
	uint32_t height, width, bpp, flags, handle, pitch;
	uint64_t size;
};
struct rp_map_dumb {                   /* DRM_IOCTL_MODE_MAP_DUMB */
	uint32_t handle, pad;
	uint64_t offset;
};
struct rp_card_res {                   /* DRM_IOCTL_MODE_GETRESOURCES */
	uint64_t fbs, crtcs, connectors, encoders;
	uint32_t n_fbs, n_crtcs, n_connectors, n_encoders, min_w, max_w, min_h, max_h;
};
struct rp_plane_res {                  /* DRM_IOCTL_MODE_GETPLANERESOURCES */
	uint64_t planes;
	uint32_t n, pad;
};
struct rp_plane {                      /* DRM_IOCTL_MODE_GETPLANE */
	uint32_t plane, crtc, fb, possible_crtcs, gamma, n_formats;
	uint64_t formats;
};
struct rp_set_plane {                  /* DRM_IOCTL_MODE_SETPLANE */
	uint32_t plane, crtc, fb, flags;
	int32_t  x, y;
	uint32_t w, h, src_x, src_y, src_h, src_w;
};
struct rp_fb {                         /* DRM_IOCTL_MODE_ADDFB2 */
	uint32_t fb, w, h, format, flags, handles[4], pitches[4], offsets[4], pad;
	uint64_t modifier[4];
};
struct rp_props {                      /* DRM_IOCTL_MODE_OBJ_GETPROPERTIES */
	uint64_t ids, values;
	uint32_t n, id, type, pad;
};
struct rp_prop {                       /* DRM_IOCTL_MODE_GETPROPERTY */
	uint64_t values, enums;
	uint32_t id, flags;
	char     name[32];
	uint32_t n_values, n_enums;
};
struct rp_cap { uint64_t cap, value; };  /* DRM_IOCTL_SET_CLIENT_CAP */
_Static_assert(sizeof(struct rp_props) == 32, "drm_mode_obj_get_properties");
_Static_assert(sizeof(struct rp_prop) == 64, "drm_mode_get_property");
_Static_assert(sizeof(struct rp_card_res) == 64, "drm_mode_card_res");
_Static_assert(sizeof(struct rp_plane_res) == 16, "drm_mode_get_plane_res");
_Static_assert(sizeof(struct rp_plane) == 32, "drm_mode_get_plane");
_Static_assert(sizeof(struct rp_set_plane) == 48, "drm_mode_set_plane");
_Static_assert(sizeof(struct rp_fb) == 104, "drm_mode_fb_cmd2");
_Static_assert(sizeof(struct rp_cursor) == 28, "drm_mode_cursor");
_Static_assert(sizeof(struct rp_create_dumb) == 32, "drm_mode_create_dumb");
_Static_assert(sizeof(struct rp_map_dumb) == 16, "drm_mode_map_dumb");

#define RP_CURSOR       RP_IOWR(0xA3, sizeof(struct rp_cursor))
#define RP_CREATE_DUMB  RP_IOWR(0xB2, sizeof(struct rp_create_dumb))
#define RP_MAP_DUMB     RP_IOWR(0xB3, sizeof(struct rp_map_dumb))
#define RP_DESTROY_DUMB RP_IOWR(0xB4, sizeof(uint32_t))
#define RP_CARD_RES     RP_IOWR(0xA0, sizeof(struct rp_card_res))
#define RP_RMFB         RP_IOWR(0xAF, sizeof(uint32_t))
#define RP_PLANE_RES    RP_IOWR(0xB5, sizeof(struct rp_plane_res))
#define RP_PLANE        RP_IOWR(0xB6, sizeof(struct rp_plane))
#define RP_SET_PLANE    RP_IOWR(0xB7, sizeof(struct rp_set_plane))
#define RP_ADDFB2       RP_IOWR(0xB8, sizeof(struct rp_fb))
#define RP_PROPS        RP_IOWR(0xB9, sizeof(struct rp_props))
#define RP_PROP         RP_IOWR(0xAA, sizeof(struct rp_prop))
#define RP_SET_CAP      RP_IOW(0x0D, sizeof(struct rp_cap))
#define RP_ALL_PLANES   2u             /* DRM_CLIENT_CAP_UNIVERSAL_PLANES */
#define RP_A_PLANE      0xeeeeeeeeu
#define RP_AR24         0x34325241u
#define RP_CURSOR_BO    1u
#define RP_CURSOR_MOVE  2u

static int sys_ioctl(int fd, unsigned long request, void *arg) { return ioctl(fd, request, arg); }

static void *sys_map(int fd, size_t len, uint64_t at)
{
	void *p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)at);

	return p == MAP_FAILED ? NULL : p;
}

static void sys_unmap(void *p, size_t len) { munmap(p, len); }

static const recplane_sys SYS = { sys_ioctl, sys_map, sys_unmap };
const recplane_sys *recplane_os = &SYS;

/* Two, so the one on the panel is never written to */
static struct {
	int       fd;
	uint32_t  handle[2];
	uint32_t *map[2];
	size_t    size[2];
	int       cur;
	bool      made;
	uint32_t  plane, fb[2];        /* the overlay plane in the window's place, 0 for the window */
	uint32_t  zpos;                /* the property that says which plane lies over which */
} B = { .fd = -1 };
static bool g_none;                    /* this display has no cursor window, and no plane for one */
static int  g_refused;                 /* ...or one that took none of this many in a row */
#define REFUSED_MOST 8
static bool g_under;                   /* its plane was not over the frame, and it is said */

void recplane_forget(void)
{
	for (int i = 0; i < 2; i++) {
		if (B.fb[i]) recplane_os->ioctl(B.fd, RP_RMFB, &B.fb[i]);
		if (B.map[i]) recplane_os->unmap(B.map[i], B.size[i]);
		if (B.handle[i]) recplane_os->ioctl(B.fd, RP_DESTROY_DUMB, &B.handle[i]);
	}
	memset(&B, 0, sizeof B);
	B.fd = -1;
}

static bool buffers(int fd)
{
	if (B.made && B.fd == fd) return true;
	recplane_forget();
	B.fd = fd;
	for (int i = 0; i < 2; i++) {
		struct rp_create_dumb c = { .width = RECPLANE_H, .height = RECPLANE_W, .bpp = 32 };
		struct rp_map_dumb m = { 0 };

		if (recplane_os->ioctl(fd, RP_CREATE_DUMB, &c) < 0) break;
		B.handle[i] = m.handle = c.handle;
		B.size[i] = (size_t)c.size;
		if (c.size < (uint64_t)RECPLANE_W * RECPLANE_H * 4 || recplane_os->ioctl(fd, RP_MAP_DUMB, &m) < 0 ||
		    !(B.map[i] = recplane_os->map(fd, B.size[i], m.offset)))
			break;
	}
	B.made = B.map[0] && B.map[1];
	if (!B.made) recplane_forget();
	return B.made;
}

/* A display with no cursor window (Allwinner's driver of the TrimUI Smart
 * Pro S has none): the last plane that shows nothing, can be on the panel's
 * CRTC and takes these colors. The last, as the planes are listed from the
 * lowest up; that it lies over the frame is seen for itself (over_all). */
static uint32_t free_plane(const recplane_panel *p)
{
	uint32_t crtcs[8] = { 0 }, ids[32] = { 0 }, found = 0, at = 32;
	struct rp_card_res card = { .crtcs = (uintptr_t)crtcs, .n_crtcs = 8 };
	struct rp_plane_res res = { .planes = (uintptr_t)ids, .n = 32 };

	if (recplane_os->ioctl(p->fd, RP_CARD_RES, &card) < 0 || recplane_os->ioctl(p->fd, RP_PLANE_RES, &res) < 0) return 0;
	/* possible_crtcs counts CRTCs by their place in the card's list */
	for (uint32_t i = 0; i < card.n_crtcs && i < 8; i++)
		if (crtcs[i] == p->crtc) at = i;
	for (uint32_t i = 0; at < 32 && i < res.n && i < 32; i++) {
		uint32_t formats[64] = { 0 };
		struct rp_plane q = { .plane = ids[i], .n_formats = 64, .formats = (uintptr_t)formats };

		if (recplane_os->ioctl(p->fd, RP_PLANE, &q) < 0 || q.fb || !(q.possible_crtcs >> at & 1)) continue;
		for (uint32_t f = 0; f < q.n_formats && f < 64; f++)
			if (formats[f] == RP_AR24) found = ids[i];
	}
	return found;
}

/* Where a plane stands among the others, its zpos, or -1 where the display does
 * not say */
static int64_t place_of(int fd, uint32_t plane)
{
	uint32_t ids[96] = { 0 };
	uint64_t values[96] = { 0 };
	struct rp_props q = { .ids = (uintptr_t)ids, .values = (uintptr_t)values, .n = 96, .id = plane, .type = RP_A_PLANE };

	if (recplane_os->ioctl(fd, RP_PROPS, &q) < 0) return -1;
	for (uint32_t i = 0; i < q.n && i < 96; i++) {
		struct rp_prop is = { .id = ids[i] };

		if (!B.zpos && recplane_os->ioctl(fd, RP_PROP, &is) == 0 && !strncmp(is.name, "zpos", sizeof is.name)) B.zpos = ids[i];
		if (B.zpos && ids[i] == B.zpos) return (int64_t)values[i];
	}
	return -1;
}

/* A sign under the frame is on a plane like any other, and the capture would
 * count it as shown (src/zycap/sign.h) while nobody sees it. So a plane is good
 * for one only while the display itself says that it lies over all that the
 * CRTC shows: by zpos, and of two the same the later one, as the kernel sorts
 * them. A display that does not say has no sign, and so no share. The frame's
 * own plane is in the list only for a file that asks for all of them; where no
 * frame is seen there, nothing was compared, and that is no yes. */
static bool over_all(const recplane_panel *p, uint32_t plane)
{
	uint32_t ids[32] = { 0 };
	struct rp_plane_res res = { .planes = (uintptr_t)ids, .n = 32 };
	const int64_t at = place_of(p->fd, plane);
	bool frame = false;

	if (at < 0 || recplane_os->ioctl(p->fd, RP_SET_CAP, &(struct rp_cap){ RP_ALL_PLANES, 1 }) < 0 ||
	    recplane_os->ioctl(p->fd, RP_PLANE_RES, &res) < 0 || res.n > 32) return false;
	for (uint32_t i = 0; i < res.n; i++) {
		struct rp_plane q = { .plane = ids[i] };
		int64_t its;

		if (ids[i] == plane) continue;
		if (recplane_os->ioctl(p->fd, RP_PLANE, &q) < 0) return false;
		if (!q.fb || q.crtc != p->crtc) continue;
		if ((its = place_of(p->fd, ids[i])) < 0 || its > at || (its == at && ids[i] > plane)) return false;
		frame = true;
	}
	return frame;
}

/* The buffer `next` on the plane, as the window would have it: a framebuffer
 * of just its size, whose rows end where the window's do, so a share's mark is
 * behind the last of them there too. The one that shows stays until this does. */
static bool plane_show(const recplane_panel *p, const struct rp_cursor *c, int next)
{
	struct rp_fb f = { .w = c->width, .h = c->height, .format = RP_AR24, .handles = { c->handle }, .pitches = { c->width * 4 } };
	struct rp_set_plane s = { .plane = B.plane, .crtc = p->crtc, .x = c->x, .y = c->y, .w = c->width, .h = c->height,
	                          .src_w = c->width << 16, .src_h = c->height << 16 };

	if (!over_all(p, B.plane)) {
		if (!g_under) fprintf(stderr, "recplane: overlay plane %u is not over the frame: no sign on it\n", B.plane);
		g_under = true;
		/* The one before it is under the frame too, with its mark */
		recplane_os->ioctl(p->fd, RP_SET_PLANE, &(struct rp_set_plane){ .plane = B.plane });
		errno = EBUSY;
		return false;
	}
	g_under = false;
	if (B.fb[next]) recplane_os->ioctl(p->fd, RP_RMFB, &B.fb[next]);
	B.fb[next] = 0;
	if (recplane_os->ioctl(p->fd, RP_ADDFB2, &f) < 0) return false;
	B.fb[next] = s.fb = f.fb;
	return recplane_os->ioctl(p->fd, RP_SET_PLANE, &s) == 0;
}

/* The window takes its colors multiplied by their alpha */
static uint32_t premul(uint32_t v)
{
	const uint32_t a = v >> 24;
	uint32_t out = a << 24;

	if (a == 255) return v;
	for (int c = 0; c < 24; c += 8) out |= (((v >> c & 255) * a + 127) / 255) << c;
	return out;
}

bool recplane_show(const recplane_panel *p, const uint32_t *px, int w, int h, int x, int y, bool share)
{
	const bool turned = p->ph > p->pw;
	const int bw = ((turned ? h : w) + 15) / 16 * 16, bh = turned ? w : h, next = B.cur ^ 1;
	struct rp_cursor c = { .flags = RP_CURSOR_BO | RP_CURSOR_MOVE, .crtc_id = p->crtc,
	                       .x = turned ? y : x, .y = turned ? p->ph - x - w : y,
	                       .width = (uint32_t)bw, .height = (uint32_t)bh };
	uint32_t *to;

	if (g_none || p->fd < 0 || w < 1 || h < 1 || w > RECPLANE_W || h > RECPLANE_H || !buffers(p->fd)) return false;
	/* The ioctl takes a width and no pitch: the window reads rows of exactly
	 * width * 4 bytes, whatever rows the buffer was made with, and 16 pixels
	 * are the 64 bytes this display wants a row to be a multiple of */
	to = B.map[next];
	memset(to, 0, (size_t)bw * (size_t)bh * 4);
	for (int j = 0; j < h; j++)
		for (int i = 0; i < w; i++) {
			const uint32_t v = premul(px[(size_t)j * (size_t)w + (size_t)i]);

			if (turned) to[(size_t)(w - 1 - i) * (size_t)bw + (size_t)j] = v;
			else        to[(size_t)j * (size_t)bw + (size_t)i] = v;
		}
	recplane_mark_put(to, B.size[next], (size_t)bw * (size_t)bh * 4, share, bw, bh);
	c.handle = B.handle[next];
	if (!B.plane && recplane_os->ioctl(p->fd, RP_CURSOR, &c) == 0) goto up;
	if (!B.plane && errno == ENXIO) {
		if ((B.plane = free_plane(p))) fprintf(stderr, "recplane: no cursor window: the sign on overlay plane %u\n", B.plane);
		else errno = ENXIO;
	}
	if (!B.plane || !plane_show(p, &c, next)) {
		if (errno == ENXIO || (errno == EINVAL && ++g_refused >= REFUSED_MOST)) {
			fprintf(stderr, "recplane: no cursor window for the recording's pill (%s)\n", strerror(errno));
			g_none = true;
		}
		return false;
	}
up:
	B.cur = next;
	g_refused = 0;
	return true;
}

void recplane_hide(const recplane_panel *p)
{
	struct rp_cursor c = { .flags = RP_CURSOR_BO, .crtc_id = p->crtc };

	if (p->fd < 0 || !p->crtc) return;
	/* A crashed program's plane is off already: its framebuffer went with it */
	if (B.plane && B.fd == p->fd) recplane_os->ioctl(p->fd, RP_SET_PLANE, &(struct rp_set_plane){ .plane = B.plane });
	else recplane_os->ioctl(p->fd, RP_CURSOR, &c);
}
