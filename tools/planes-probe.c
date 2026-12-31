/* SPDX-License-Identifier: GPL-3.0-only */
/* The display's planes as the kernel has them now, a line each: what the
 * capture finds a share's sign by (src/zycap/panel.c, src/zycap/sign.h). It
 * only reads: it puts nothing on a plane, and gives up at once the master its
 * open may have been handed.
 *
 *     planes-probe [CARD]            /dev/dri/card0 to card3, the first with planes
 *
 *     plane 35 crtc 39 fb 46 640x480 AR24 at 640x480+0+0 linear
 *     plane 37 crtc 39 fb 47 48x30 AR24 at 48x30+578+14 linear, a share's sign of pid 812
 *     plane 40 empty
 *
 * The place needs a kernel whose driver is atomic, and is "at ?" elsewhere. A
 * framebuffer's buffer, and so the mark, is root's to read.
 *
 * On a handheld: with somebody watching a share, on the home and in a game, the
 * sign has to be a second plane on the frame's CRTC. In the simulator's
 * machine it proves the list alone: with no screen that works, its display
 * takes no frame of the launcher's and so no sign either. There, from a Linux
 * build of it (make build-native/planes-probe, on Linux):
 *
 *     ~/Documents/ZyperOS/tools/vm/vm-turn.sh "WHO" "the planes' list, 5 min" COMMAND
 *
 * where COMMAND starts the machine, copies the program in and runs it. */
#include "../src/recplane.h"

#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define P(x) ((uint64_t)(uintptr_t)(x))

/* A plane's property by its name; false where the kernel gives none */
static bool prop(int fd, uint32_t plane, const char *name, uint64_t *is)
{
	uint32_t id[64];
	uint64_t val[64];
	struct drm_mode_obj_get_properties o = { .props_ptr = P(id), .prop_values_ptr = P(val), .count_props = 64,
	                                         .obj_id = plane, .obj_type = DRM_MODE_OBJECT_PLANE };

	if (ioctl(fd, DRM_IOCTL_MODE_OBJ_GETPROPERTIES, &o) < 0) return false;
	for (uint32_t i = 0; i < o.count_props && i < 64; i++) {
		struct drm_mode_get_property q = { .prop_id = id[i] };

		if (ioctl(fd, DRM_IOCTL_MODE_GETPROPERTY, &q) < 0 || strcmp(q.name, name)) continue;
		*is = val[i];
		return true;
	}
	return false;
}

static void mark(int fd, const struct drm_mode_fb_cmd2 *b)
{
	const size_t at = (size_t)b->offsets[0] + (size_t)b->pitches[0] * b->height, end = at + sizeof(recplane_mark);
	struct drm_prime_handle h = { .handle = b->handles[0], .flags = DRM_CLOEXEC };
	recplane_mark m = { 0 };
	void *p = MAP_FAILED;

	if (!b->handles[0]) { printf(", its buffer not given (root?)"); return; }
	if (ioctl(fd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &h) < 0) { printf(", its buffer not shared"); return; }
	if (lseek(h.fd, 0, SEEK_END) >= (off_t)end) p = mmap(NULL, end, PROT_READ, MAP_SHARED, h.fd, 0);
	if (p != MAP_FAILED) {
		memcpy(&m, (const uint8_t *)p + at, sizeof m);
		munmap(p, end);
	}
	close(h.fd);
	if (m.magic == RECPLANE_SHARE) printf(", a share's sign of pid %u%s", m.pid, m.w == b->width && m.h == b->height ? "" : ", of another size");
}

static void plane(int fd, uint32_t id)
{
	struct drm_mode_get_plane p = { .plane_id = id };
	struct drm_mode_fb_cmd2 b = { 0 };
	uint64_t x, y, w, h;

	if (ioctl(fd, DRM_IOCTL_MODE_GETPLANE, &p) < 0) { printf("plane %u refused\n", id); return; }
	if (!p.crtc_id || !p.fb_id) { printf("plane %u empty\n", id); return; }
	printf("plane %u crtc %u fb %u", id, p.crtc_id, p.fb_id);
	b.fb_id = p.fb_id;
	if (ioctl(fd, DRM_IOCTL_MODE_GETFB2, &b) < 0) { printf(" not read\n"); return; }
	printf(" %ux%u %.4s at ", b.width, b.height, (const char *)&b.pixel_format);
	if (prop(fd, id, "CRTC_X", &x) && prop(fd, id, "CRTC_Y", &y) && prop(fd, id, "CRTC_W", &w) && prop(fd, id, "CRTC_H", &h))
		printf("%ux%u%+d%+d", (unsigned)w, (unsigned)h, (int)(int64_t)x, (int)(int64_t)y);
	else printf("?");
	if ((b.flags & DRM_MODE_FB_MODIFIERS) && b.modifier[0]) printf(" modifier %llx", (unsigned long long)b.modifier[0]);
	else printf(" linear");
	mark(fd, &b);
	printf("\n");
	for (int i = 0; i < 4; i++) {
		bool had = !b.handles[i];

		for (int k = 0; k < i; k++) had |= b.handles[k] == b.handles[i];
		if (!had) ioctl(fd, DRM_IOCTL_GEM_CLOSE, &(struct drm_gem_close){ .handle = b.handles[i] });
	}
}

int main(int argc, char **argv)
{
	for (int i = 0; i < (argc > 1 ? 1 : 4); i++) {
		struct drm_set_client_cap all = { DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1 }, atomic = { DRM_CLIENT_CAP_ATOMIC, 1 };
		uint32_t ids[64];
		struct drm_mode_get_plane_res r = { .plane_id_ptr = P(ids), .count_planes = 64 };
		char name[32];
		const char *card = argv[1];
		int fd;

		if (argc < 2) {
			snprintf(name, sizeof name, "/dev/dri/card%d", i);
			card = name;
		}
		if ((fd = open(card, O_RDWR | O_CLOEXEC)) < 0) continue;
		ioctl(fd, DRM_IOCTL_DROP_MASTER, 0);
		if (ioctl(fd, DRM_IOCTL_SET_CLIENT_CAP, &all) < 0 || ioctl(fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &r) < 0 || !r.count_planes) {
			close(fd);
			continue;
		}
		/* For the place alone: with it the kernel tells the planes' CRTC_X and the rest */
		ioctl(fd, DRM_IOCTL_SET_CLIENT_CAP, &atomic);
		printf("%s: %u planes\n", card, r.count_planes);
		for (uint32_t k = 0; k < r.count_planes && k < 64; k++) plane(fd, ids[k]);
		close(fd);
		return 0;
	}
	fprintf(stderr, "planes-probe: no display with planes\n");
	return 1;
}
