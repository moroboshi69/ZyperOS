/* SPDX-License-Identifier: GPL-3.0-only */
/* The sign on the display's cursor window (src/recplane.c) against a display
 * made here: what the kernel is asked, and what the window then reads. */
#include "../src/recplane.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* drm_mode.h's three, as the kernel reads them */
typedef struct { uint32_t flags, crtc; int32_t x, y; uint32_t w, h, handle; } cursor;
typedef struct { uint32_t h, w, bpp, flags, handle, pitch; uint64_t size; } dumb;
typedef struct { uint32_t handle, pad; uint64_t at; } mapped;

typedef struct { uint64_t fbs, crtcs, conns, encs; uint32_t n[4], size[4]; } card;
typedef struct { uint64_t ids; uint32_t n, pad; } planes;
typedef struct { uint32_t id, crtc, fb, possible, gamma, n; uint64_t formats; } plane;
typedef struct { uint32_t id, crtc, fb, flags; int32_t x, y; uint32_t w, h, sx, sy, sh, sw; } set;
typedef struct { uint64_t ids, values; uint32_t n, id, type, pad; } props;
typedef struct { uint64_t values, enums; uint32_t id, flags; char name[32]; uint32_t n[2]; } prop;
typedef struct { uint32_t id, w, h, format, flags, handle[4], pitch[4], offset[4], pad; uint64_t mod[4]; } frame;

enum { BO = 1, MOVE = 2, MOST = 16 };

static int fails;
static int refuse_plane;               /* the plane's, the same */
static int refuse;                     /* the cursor's errno, 0 to take it */
static int asked, gone;                /* cursor ioctls; buffers let go of */
static cursor last;
static uint32_t *mem[MOST];
static size_t len[MOST];
static int made;
static bool room = true;

/* A display with planes and no window (Allwinner's for the Smart Pro S): the
 * frame's own, one a video has, one of the other CRTC, one with no alpha, and
 * two free ones, the last over the other */
static bool layers;
static const plane PLANES[] = {
	{ 31, 40, 900, 1u << 1, 0, 1, 0 }, { 32, 40, 901, 1u << 1, 0, 1, 0 }, { 33, 0, 0, 1u << 1, 0, 1, 0 },
	{ 34, 0, 0, 1u << 1, 0, 1, 0 }, { 35, 0, 0, 1u << 0, 0, 1, 0 }, { 36, 0, 0, 1u << 1, 0, 1, 0 },
};
static int zpos[6] = { 0, 1, 2, 3, 0, 5 };
static bool later;                     /* a program has the last plane, at the same height as ours */
static bool all;                       /* the file asked for all planes: without it the frame's own is not listed */
static bool old, blank;                /* a kernel that has no such word; a CRTC with no frame */
static bool unsaid;                    /* a display that says nothing of which is over which */
static set on;                         /* the last asked of a plane */
static frame fbs[64];
static int nfb, sets, dropped;

static void ck(bool ok, const char *what)
{
	if (ok) return;
	fprintf(stderr, "recplane-check: FAIL %s\n", what);
	fails++;
}

static int fake_ioctl(int fd, unsigned long req, void *arg)
{
	(void)fd;
	switch (req & 0xff) {
	case 0xB2: {
		dumb *d = arg;

		if (!room || made == MOST - 1) { errno = ENOMEM; return -1; }
		d->handle = (uint32_t)++made;
		/* Rows wider than were asked for, as a driver may make them */
		d->pitch = (d->w * 4 + 255) / 256 * 256;
		d->size = (uint64_t)d->pitch * d->h;
		len[made] = (size_t)d->size;
		mem[made] = malloc(len[made]);
		memset(mem[made], 0x5a, len[made]);
		return 0;
	}
	case 0xB3: ((mapped *)arg)->at = ((mapped *)arg)->handle; return 0;
	case 0xB4: gone++; return 0;
	case 0xA3:
		asked++;
		if (refuse) { errno = refuse; return -1; }
		last = *(cursor *)arg;
		return 0;
	}
	if (layers) switch (req & 0xff) {
	case 0xA0: {
		card *c = arg;

		((uint32_t *)(uintptr_t)c->crtcs)[0] = 39;
		((uint32_t *)(uintptr_t)c->crtcs)[1] = 40;
		c->n[1] = 2;
		return 0;
	}
	case 0xB5: {
		planes *p = arg;

		p->n = 0;
		for (int i = all ? 0 : 1; i < 6; i++) ((uint32_t *)(uintptr_t)p->ids)[p->n++] = PLANES[i].id;
		return 0;
	}
	case 0xB6: {
		plane *p = arg;
		const uint64_t to = p->formats;

		*p = PLANES[p->id - 31];
		p->formats = to;
		if (blank) p->crtc = p->fb = 0;
		if (later && p->id == 36) { p->crtc = 40; p->fb = 902; }
		if (to) *(uint32_t *)(uintptr_t)to = p->id == 36 ? 0x34325258u : 0x34325241u;
		return 0;
	}
	case 0x0D:
		if (old || ((uint64_t *)arg)[0] != 2 || ((uint64_t *)arg)[1] != 1) { errno = EINVAL; return -1; }
		all = true;
		return 0;
	case 0xB9: {
		props *p = arg;
		uint32_t *ids = (uint32_t *)(uintptr_t)p->ids;
		uint64_t *is = (uint64_t *)(uintptr_t)p->values;

		ck(p->type == 0xeeeeeeeeu && p->n >= 3, "a plane's properties, with room for them");
		ids[0] = 7; is[0] = 9999;
		ids[1] = 8; is[1] = (uint64_t)zpos[p->id - 31];
		ids[2] = 9; is[2] = 0;
		p->n = 3;
		return 0;
	}
	case 0xAA: {
		prop *p = arg;

		snprintf(p->name, sizeof p->name, "%s", p->id == 8 && !unsaid ? "zpos" : p->id == 7 ? "alpha" : "zpos2");
		return 0;
	}
	case 0xB7:
		sets++;
		if (refuse_plane) { errno = refuse_plane; return -1; }
		on = *(set *)arg;
		return 0;
	case 0xB8:
		fbs[nfb] = *(frame *)arg;
		((frame *)arg)->id = (uint32_t)(500 + nfb++);
		return 0;
	case 0xAF:
		ck(!on.fb || *(uint32_t *)arg != on.fb, "the framebuffer that shows is not taken away");
		dropped++;
		return 0;
	}
	errno = EINVAL;
	return -1;
}

static void *fake_map(int fd, size_t n, uint64_t at)
{
	(void)fd;
	return at && at < MOST && n == len[at] ? mem[at] : NULL;
}

static void fake_unmap(void *p, size_t n) { (void)p; (void)n; }

static const recplane_sys FAKE = { fake_ioctl, fake_map, fake_unmap };

/* What the window reads at (x, y) of the panel: rows of exactly its width */
static uint32_t window(int x, int y)
{
	const int i = x - last.x, j = y - last.y;

	if (i < 0 || j < 0 || i >= (int)last.w || j >= (int)last.h) return 0;
	return mem[last.handle][(size_t)j * last.w + (size_t)i];
}

/* No cursor window, and a plane in its place */
static void on_a_plane(void)
{
	enum { W = 101, H = 30, X = 500, Y = 14 };
	static uint32_t px[W * H];
	const recplane_panel up = { 3, 40, 480, 640 };
	const frame *f;
	recplane_mark m;
	uint32_t was;
	int n;

	recplane_os = &FAKE;
	layers = true;
	refuse = ENXIO;
	for (int i = 0; i < W * H; i++) px[i] = 0xff000000u | (uint32_t)i;
	ck(recplane_show(&up, px, W, H, X, Y, true), "no window: it goes up on a plane");
	ck(asked == 1 && sets == 1, "the window is asked for once");
	ck(on.id == 34 && on.crtc == 40, "the last free plane of the panel's CRTC with alpha");
	f = &fbs[on.fb - 500];
	ck(on.x == Y && on.y == 640 - X - W && on.w == f->w && on.h == f->h && on.sw == f->w << 16 && on.sh == f->h << 16,
	   "where the window would be, all of its framebuffer and no larger");
	ck(f->format == 0x34325241u && f->w == 32 && f->h == W && f->pitch[0] == f->w * 4, "in rows as the window's");
	ck(mem[f->handle[0]][(size_t)(W - 1 - 7) * f->w + 3] == px[3 * W + 7], "each point where the frame has it");
	memcpy(&m, (uint8_t *)mem[f->handle[0]] + (size_t)f->pitch[0] * f->h, sizeof m);
	ck(m.magic == RECPLANE_SHARE && m.pid == (uint32_t)getpid() && m.w == f->w && m.h == f->h, "a share's mark behind its last row");
	was = on.fb;
	for (int i = 0; i < 6; i++) ck(recplane_show(&up, px, W - i, H, X, Y, false) && on.fb != was, "the next in a framebuffer of its own");
	ck(asked == 1 && nfb == 7 && dropped == 5, "the window is not asked again, and no more than two are kept");
	refuse_plane = EACCES;
	for (int i = 0; i < 20; i++) ck(!recplane_show(&up, px, W, H, X, Y, false), "another has the display");
	refuse_plane = 0;
	ck(recplane_show(&up, px, W, H, X, Y, false), "up as soon as it is ours");
	recplane_hide(&up);
	ck(on.id == 34 && !on.fb && !on.crtc, "and down: the plane shows nothing");
	recplane_forget();
	ck(dropped == nfb && gone == 2, "all let go of");
	/* Under the frame nobody sees it, and the capture would count it as shown */
	ck(recplane_show(&up, px, W, H, X, Y, true) && on.fb, "a share's sign is up");
	zpos[0] = 4;
	n = nfb;
	all = false;                       /* the frame's plane is found by asking for it */
	for (int i = 0; i < 20; i++) ck(!recplane_show(&up, px, W, H, X, Y, true), "a plane under the frame gets no sign");
	ck(nfb == n && !on.fb, "...nothing is put on it, and the sign before it goes");
	zpos[0] = 0;
	zpos[1] = 3;
	ck(recplane_show(&up, px, W, H, X, Y, true), "of two at one height the later is over the other");
	zpos[1] = 4;
	ck(!recplane_show(&up, px, W, H, X, Y, true), "one that comes over it later is seen at the next sign");
	zpos[1] = 1;
	zpos[5] = 3;
	later = true;
	ck(!recplane_show(&up, px, W, H, X, Y, true), "and a later one at our height lies over ours");
	later = false;
	zpos[5] = 5;
	recplane_hide(&up);
	recplane_forget();
	unsaid = true;
	ck(!recplane_show(&up, px, W, H, X, Y, true), "a display that does not say which is over which gets none");
	unsaid = false;
	recplane_forget();
	old = true;
	ck(!recplane_show(&up, px, W, H, X, Y, true), "nor does one that does not show the frame's plane");
	old = false;
	blank = true;
	ck(!recplane_show(&up, px, W, H, X, Y, true), "nor one with no frame to be over");
	blank = false;
	recplane_forget();
	/* The display opened again, as after a TV: found again */
	ck(recplane_show(&up, px, W, H, X, Y, false) && on.id == 34, "and up on the display's next file");
	recplane_hide(&up);
	recplane_forget();
}

int main(int argc, char **argv)
{
	if (argc > 1 && !strcmp(argv[1], "plane")) {
		on_a_plane();
		if (!fails) printf("ok: the sign on an overlay plane, where the display has no window\n");
		return fails != 0;
	}
	enum { W = 101, H = 30, X = 500, Y = 14 };
	static uint32_t px[W * H];
	const recplane_panel up = { 3, 40, 480, 640 }, wide = { 3, 40, 640, 480 };
	uint32_t was;
	int n;

	recplane_os = &FAKE;
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) px[y * W + x] = 0xff000000u | (uint32_t)(x << 8 | y);
	px[0] = 0x80ff4000;            /* half there */
	px[1] = 0x00ffffff;            /* and not there at all */

	ck(recplane_show(&up, px, W, H, X, Y, false), "it goes up on a panel held on its side");
	ck(last.flags == (BO | MOVE) && last.crtc == 40, "its picture and its place in one");
	ck(last.w % 16 == 0 && last.w >= H && last.h == W, "turned, in rows the window can read");
	for (int y = 0; y < H; y++)
		for (int x = 2; x < W; x++)
			if (window(Y + y, 640 - 1 - (X + x)) != px[y * W + x]) {
				ck(false, "each of its points where the frame has it, turned");
				y = H;
				break;
			}
	ck(window(Y, 639 - X) == 0x80802000, "its colors multiplied by their alpha");
	ck(window(Y, 639 - X - 1) == 0, "and none where it is clear");
	ck(window(Y + H, 639 - X - 5) == 0, "nothing in the columns that fill the row");

	was = last.handle;
	ck(recplane_show(&up, px, W - 40, H, X + 40, Y, false) && last.handle != was, "the next is not painted into the one that shows");
	ck(last.h == W - 40 && last.y == 640 - (X + W), "and its right edge stays");
	ck(made == 2, "two buffers, however many are shown");

	ck(recplane_show(&wide, px, W, H, X, Y, false) && last.x == X && last.y == Y && window(X + 7, Y + 3) == px[3 * W + 7],
	   "as it is on a panel that is not turned");

	/* What the capture knows a share's sign by (src/zycap/sign.h): behind what the window reads */
	{
		recplane_mark m;

		ck(recplane_show(&up, px, W, H, X, Y, true), "a share's sign goes up");
		memcpy(&m, mem[last.handle] + (size_t)last.w * last.h, sizeof m);
		ck(m.magic == RECPLANE_SHARE && m.pid == (uint32_t)getpid() && m.w == last.w && m.h == last.h, "with its mark behind its last row");
		for (int y = 0; y < H; y++)
			for (int x = 2; x < W; x++)
				if (window(Y + y, 640 - 1 - (X + x)) != px[y * W + x]) {
					ck(false, "and nothing of it in the window");
					y = H;
					break;
				}
		/* Both buffers have had one by now */
		recplane_show(&up, px, W, H, X, Y, true);
		for (int i = 0; i < 2; i++) {
			ck(recplane_show(&up, px, W, H, X, Y, false), "a recording's in the same buffer");
			memcpy(&m, mem[last.handle] + (size_t)last.w * last.h, sizeof m);
			ck(!m.magic && !m.pid, "has none, and not the one before it either");
		}
	}

	recplane_hide(&up);
	ck(last.flags == BO && !last.handle && !last.w, "taken down: no picture on the window");
	recplane_forget();
	ck(gone == 2, "both buffers let go of");
	recplane_hide(&up);
	ck(!last.handle, "asked again with nothing up: another's sign goes");

	n = asked;
	ck(!recplane_show(&up, px, RECPLANE_W + 1, H, 0, 0, false) && !recplane_show(&up, px, W, RECPLANE_H + 1, 0, 0, false) &&
	   !recplane_show(&(recplane_panel){ -1, 40, 480, 640 }, px, W, H, X, Y, false) && asked == n, "too large, or no display: not asked for");
	room = false;
	ck(!recplane_show(&up, px, W, H, X, Y, false) && asked == n, "no memory for it: not up");
	room = true;

	/* Another has the display: asked again, however often */
	refuse = EACCES;
	for (int i = 0; i < 20; i++) ck(!recplane_show(&up, px, W, H, X, Y, false), "refused");
	refuse = 0;
	ck(recplane_show(&up, px, W, H, X, Y, false), "up as soon as the display is ours");
	/* One it did not take now and then is only that one */
	for (int i = 0; i < 20; i++) {
		refuse = i % 4 ? EINVAL : 0;
		recplane_show(&up, px, W, H, X, Y, false);
	}
	refuse = 0;
	ck(recplane_show(&up, px, W, H, X, Y, false), "still asked after some it did not take");
	refuse = ENXIO;
	recplane_show(&up, px, W, H, X, Y, false);
	refuse = 0;
	n = asked;
	ck(!recplane_show(&up, px, W, H, X, Y, false) && asked == n, "no such window on this display: not asked again");

	recplane_forget();
	for (int i = 1; i <= made; i++) free(mem[i]);
	if (!fails) printf("ok: the sign on the display's own window, turned, premultiplied, and down again\n");
	return fails != 0;
}
