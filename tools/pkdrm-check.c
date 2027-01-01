/* SPDX-License-Identifier: GPL-3.0-only */
/* Host, only kernel DRM headers, no libdrm link or device access:
 * cc -std=gnu11 -Wall -Wextra -Werror tools/pkdrm-check.c -o /tmp/pkdrm-check
 * /tmp/pkdrm-check */
#include <assert.h>
#include <stdio.h>
#include "pkdrm.h"

static int display, opens, closed;
static bool tv, has_mode, active, blank, oversized, two_outputs, two_cards;
static int multi_fd = -1;

static int fake_open(const char *path)
{
	assert(pkdrm_primary(path));
	opens++;
	return path[strlen(path) - 1] == '1' ? 11 : 10;
}

static int fake_close(int fd)
{
	assert(fd == 10 || fd == 11);
	closed++;
	return 0;
}

static int fake_ioctl(int fd, unsigned long request, void *arg)
{
	if (request == DRM_IOCTL_MODE_GETRESOURCES) {
		struct drm_mode_card_res *r = arg;

		if (!two_cards && fd != display) {
			r->count_crtcs = r->count_connectors = 0;  /* Panfrost primary */
			return 0;
		}
		assert(r->count_crtcs >= 2 && r->count_connectors >= 2);
		if (oversized) {
			r->count_crtcs = 9;  /* kernel does not copy a short list */
			return 0;
		}
		r->count_crtcs = r->count_connectors = 2;
		uint32_t *crtcs = (void *)(uintptr_t)r->crtc_id_ptr;
		uint32_t *conns = (void *)(uintptr_t)r->connector_id_ptr;

		crtcs[0] = 49; crtcs[1] = 69;
		conns[0] = 51; conns[1] = 71;
		return 0;
	}
	assert(two_cards || fd == display);
	if (request == DRM_IOCTL_MODE_GETCONNECTOR) {
		struct drm_mode_get_connector *c = arg;
		const bool hdmi = c->connector_id == 71;

		assert(c->count_modes == 1 && c->modes_ptr);  /* no forced probe */
		c->connection = two_outputs || fd == multi_fd || tv == hdmi ? 1 : 2;
		c->count_modes = has_mode ? (hdmi ? 12 : 1) : 0;
		c->encoder_id = hdmi ? 72 : 52;
		return 0;
	}
	if (request == DRM_IOCTL_MODE_GETENCODER) {
		struct drm_mode_get_encoder *e = arg;

		e->crtc_id = e->encoder_id == 72 ? 69 : 49;
		return 0;
	}
	if (request == DRM_IOCTL_MODE_GETCRTC) {
		struct drm_mode_crtc *c = arg;

		assert(two_outputs || fd == multi_fd || c->crtc_id == (tv ? 69 : 49));
		c->mode_valid = active;
		c->fb_id = blank ? 0 : 81;
		c->mode.hdisplay = tv ? 1920 : 640;
		c->mode.vdisplay = tv ? 1080 : 480;
		return 0;
	}
	assert(!"unexpected ioctl");
	return -1;
}

int main(void)
{
	char *normal[] = { "/dev/dri/renderD128", "/dev/dri/card0", "/dev/dri/card1" };
	char *reverse[] = { "/dev/dri/card1", "/dev/dri/card0" };
	pkdrm_route r;

	assert(pkdrm_primary("/dev/dri/card12"));
	assert(!pkdrm_primary("/dev/dri/card1-HDMI-A-1"));
	assert(!pkdrm_primary("/dev/dri/card1 (deleted)"));
	assert(!pkdrm_primary("/dev/dri/renderD128"));
	assert(!pkdrm_primary("/dev/dri/card"));
	has_mode = active = true;
	display = 11;
	assert(pkdrm_pick(normal, 3, fake_open, fake_ioctl, fake_close) == 11);
	assert(opens == 2 && closed == 1);
	assert(pkdrm_active(11, fake_ioctl, &r));
	assert(r.connector == 51 && r.crtc == 49 && !r.index && r.width == 640 && r.height == 480);
	opens = closed = 0;
	display = 10;
	assert(pkdrm_pick(reverse, 2, fake_open, fake_ioctl, fake_close) == 10);
	assert(opens == 2 && closed == 1);

	tv = true;  /* TV connected; kernel marked DSI disconnected */
	assert(pkdrm_active(10, fake_ioctl, &r));
	assert(r.connector == 71 && r.crtc == 69 && r.index == 1 && r.width == 1920 && r.height == 1080);
	assert(pkdrm_pick(reverse, 2, fake_open, fake_ioctl, fake_close) == 10);
	opens = closed = 0;
	has_mode = false;
	assert(pkdrm_pick(reverse, 2, fake_open, fake_ioctl, fake_close) == -1);
	assert(opens == closed);
	has_mode = true;
	active = false;
	assert(pkdrm_pick(normal, 3, fake_open, fake_ioctl, fake_close) == -1);
	active = true;
	blank = true;
	assert(pkdrm_pick(normal, 3, fake_open, fake_ioctl, fake_close) == -1);
	blank = false;
	oversized = true;
	assert(pkdrm_pick(normal, 3, fake_open, fake_ioctl, fake_close) == -1);
	oversized = false;
	display = -1;
	assert(pkdrm_pick(normal, 3, fake_open, fake_ioctl, fake_close) == -1);
	display = 11;
	two_outputs = true;
	assert(!pkdrm_active(11, fake_ioctl, &r) && !r.connector && !r.crtc);
	two_outputs = false;
	two_cards = true;
	opens = closed = 0;
	assert(pkdrm_pick(normal, 3, fake_open, fake_ioctl, fake_close) == -1);
	assert(opens == 2 && closed == 2);
	multi_fd = 11; /* one selected card followed by another with two live outputs */
	opens = closed = 0;
	assert(pkdrm_pick(normal, 3, fake_open, fake_ioctl, fake_close) == -1);
	assert(opens == 2 && closed == 2);
	puts("pkdrm: both numbering orders, LCD and TV; unavailable and ambiguous routes refused");
	return 0;
}
