/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PKDRM_H
#define ZYPEROS_PKDRM_H

/* On a split DRM device the display primary carries KMS, even when the GPU
 * registers its own primary first. Follow a live connector, its encoder
 * and its active CRTC; a render node or a possible CRTC is not a display.
 * The syscalls are arguments so the full selection runs with doubles. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#if __has_include(<drm/drm.h>)
#include <drm/drm.h>
#include <drm/drm_mode.h>
#else
#include <drm.h>
#include <drm_mode.h>
#endif

typedef struct {
	uint32_t connector, crtc;
	int index, width, height;
} pkdrm_route;

typedef int (*pkdrm_call)(int, unsigned long, void *);

static inline bool pkdrm_primary(const char *path)
{
	static const char prefix[] = "/dev/dri/card";

	if (strncmp(path, prefix, sizeof prefix - 1)) return false;
	path += sizeof prefix - 1;
	if (*path < '0' || *path > '9') return false;
	do path++; while (*path >= '0' && *path <= '9');
	return *path == '\0';
}

enum pkdrm_choice { PK_NONE, PK_ONE, PK_AMBIGUOUS };

static inline enum pkdrm_choice pkdrm_probe(int fd, pkdrm_call call, pkdrm_route *route)
{
	uint32_t crtcs[8], conns[8];
	struct drm_mode_card_res r = {
		.crtc_id_ptr = (uintptr_t)crtcs, .count_crtcs = 8,
		.connector_id_ptr = (uintptr_t)conns, .count_connectors = 8,
	};

	pkdrm_route found = { 0 };

	*route = (pkdrm_route){ 0 };
	/* The kernel need not fill a short resource array. Never use a partial list. */
	if (call(fd, DRM_IOCTL_MODE_GETRESOURCES, &r) != 0 ||
	    r.count_crtcs > 8 || r.count_connectors > 8) return PK_NONE;
	for (unsigned i = 0; i < r.count_connectors; i++) {
		/* A nonzero mode count requests a cached query, not a forced
		 * reprobe on the port's master. The one-element buffer is only
		 * there for a connector with exactly one mode. */
		struct drm_mode_modeinfo mode;
		struct drm_mode_get_connector c = {
			.connector_id = conns[i], .count_modes = 1, .modes_ptr = (uintptr_t)&mode,
		};
		struct drm_mode_get_encoder e = { 0 };

		/* 1 is the connected state (see src/displayback.c). */
		if (call(fd, DRM_IOCTL_MODE_GETCONNECTOR, &c) != 0 ||
		    c.connection != 1 || !c.count_modes || !c.encoder_id) continue;
#ifdef DRM_MODE_CONNECTOR_WRITEBACK
		if (c.connector_type == DRM_MODE_CONNECTOR_WRITEBACK) continue;
#endif
		e.encoder_id = c.encoder_id;
		if (call(fd, DRM_IOCTL_MODE_GETENCODER, &e) != 0 || !e.crtc_id) continue;
		for (unsigned j = 0; j < r.count_crtcs; j++) {
			struct drm_mode_crtc cr = { .crtc_id = e.crtc_id };

			if (crtcs[j] != e.crtc_id) continue;
			if (call(fd, DRM_IOCTL_MODE_GETCRTC, &cr) == 0 && cr.mode_valid && cr.fb_id &&
			    cr.mode.hdisplay && cr.mode.vdisplay) {
				/* Two connected outputs carry active frames: the port has not
				 * identified which frame it wants. Do not guess or change either. */
				if (found.connector) return PK_AMBIGUOUS;
				found = (pkdrm_route){ conns[i], crtcs[j], (int)j,
				                       cr.mode.hdisplay, cr.mode.vdisplay };
			}
			break;
		}
	}
	*route = found;
	return found.connector ? PK_ONE : PK_NONE;
}

static inline bool pkdrm_active(int fd, pkdrm_call call, pkdrm_route *route)
{
	return pkdrm_probe(fd, call, route) == PK_ONE;
}

/* The loading screen's node, as opposed to borrowing a running port's
 * own master. open_node has already let go of any master it received. */
static inline int pkdrm_pick(char *const *nodes, size_t n, int (*open_node)(const char *),
                             pkdrm_call call, int (*close_node)(int))
{
	int selected = -1;

	for (size_t i = 0; i < n; i++) {
		pkdrm_route route;
		int fd;

		if (!pkdrm_primary(nodes[i]) || (fd = open_node(nodes[i])) < 0) continue;
		enum pkdrm_choice picked = pkdrm_probe(fd, call, &route);
		if (picked == PK_NONE) {
			close_node(fd);
			continue;
		}
		if (picked == PK_AMBIGUOUS || selected >= 0) {  /* no unique target */
			close_node(fd);
			if (selected >= 0) close_node(selected);
			return -1;
		}
		selected = fd;
	}
	return selected;
}

#endif
