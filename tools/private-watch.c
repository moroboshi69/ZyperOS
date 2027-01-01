/* SPDX-License-Identifier: GPL-3.0-only */
/* Which frames hold a secret, told by what SDL drew and by nothing the
 * launcher says of itself: the pictures' half of make check-private.
 *
 * A library loaded before the launcher (tools/private-pictures.py) that sees
 * its calls to SDL. A surface made from a text with a secret in it is marked,
 * and so is the texture made from it, whatever that is drawn into, a copy read
 * back from it (a panel leaving, src/main.c's menu_snap) and at last the frame.
 * So is a smaller picture made of such a copy, as the lock's blurred still is.
 * A number drawn a digit at a time is put together again. A QR code is known by
 * its three corners and read (tools/qrread.h): a page on the web with no secret
 * in its address is one that anybody may open, and any other code, or one that
 * cannot be read, is a secret. Nothing here knows src/private.h, so a frame
 * with a secret that the launcher did not mark is found.
 *
 *     PRIVATE_WATCH_WORDS=FILE   the secrets, one a line, 30 at most
 *     PRIVATE_WATCH_ADDRESSES=1  and each address, by its form: four numbers with
 *                                a point between, but for those the handheld
 *                                gives itself on a cable or its own Wi-Fi
 *     PRIVATE_WATCH_LOG=FILE     a line a frame: its number, the capture's
 *                                last word (PRIVATE_WATCH_STATE's byte) and
 *                                the secrets on it, a bit each
 *     PRIVATE_WATCH_PANEL=FILE   the frame itself, for tools/private-panel.c */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <SDL.h>
#include <SDL_ttf.h>

#include "private-panel.h"
#include "qrread.h"

#ifdef __APPLE__
#define WATCH(ret, name, args) \
	static ret w_##name args; \
	__attribute__((used, section("__DATA,__interpose"))) static const struct { const void *with, *what; } i_##name = \
		{ (const void *)w_##name, (const void *)name }; \
	static ret w_##name args
#define REAL(name) name
#else
#define WATCH(ret, name, args) __attribute__((visibility("default"))) ret name args
#define REAL(name) ((__typeof__(&name))dlsym(RTLD_NEXT, #name))
#endif

#define QR (1u << 31)
#define ADDRESS (1u << 30)

static char     g_word[30][128];
static int      g_words;
static bool     g_addresses;
static FILE    *g_log;
static const volatile uint8_t *g_state;
static panel_shared *g_panel;
static unsigned g_frame;

__attribute__((constructor)) static void start(void)
{
	const char *p;
	FILE *f;

	/* This launcher's alone: what it starts is not watched */
	unsetenv("DYLD_INSERT_LIBRARIES");
	unsetenv("LD_PRELOAD");
	if ((p = getenv("PRIVATE_WATCH_WORDS")) && (f = fopen(p, "r"))) {
		while (g_words < 30 && fgets(g_word[g_words], sizeof g_word[0], f)) {
			g_word[g_words][strcspn(g_word[g_words], "\n")] = '\0';
			if (g_word[g_words][0]) g_words++;
		}
		fclose(f);
	}
	g_addresses = getenv("PRIVATE_WATCH_ADDRESSES") != NULL;
	if ((p = getenv("PRIVATE_WATCH_LOG")) && (g_log = fopen(p, "w"))) setvbuf(g_log, NULL, _IOLBF, 0);
	if ((p = getenv("PRIVATE_WATCH_STATE"))) {
		const int fd = open(p, O_RDONLY);
		void *m = fd >= 0 ? mmap(NULL, 1, PROT_READ, MAP_SHARED, fd, 0) : MAP_FAILED;

		if (m != MAP_FAILED) g_state = m;
		if (fd >= 0) close(fd);
	}
	if ((p = getenv("PRIVATE_WATCH_PANEL"))) {
		const int fd = open(p, O_RDWR);
		void *m = fd >= 0 ? mmap(NULL, sizeof *g_panel, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;

		if (m != MAP_FAILED) g_panel = m;
		if (fd >= 0) close(fd);
	}
}

/* ---- what is marked: surfaces, their pixels, textures, renderers ---------- */

#define MARKS 8192
static struct { const void *what; uint32_t bits; char ch; } g_mark[MARKS];
static int g_marks;
static SDL_SpinLock g_lock;

static int find(const void *what)
{
	for (int i = 0; i < g_marks; i++) if (g_mark[i].what == what) return i;
	return -1;
}

static uint32_t bits_of(const void *what, char *ch)
{
	uint32_t b = 0;
	int i;

	SDL_AtomicLock(&g_lock);
	i = what ? find(what) : -1;
	if (ch) *ch = i >= 0 ? g_mark[i].ch : 0;
	if (i >= 0) b = g_mark[i].bits;
	SDL_AtomicUnlock(&g_lock);
	return b;
}

static void set_bits(const void *what, uint32_t bits, char ch)
{
	int i;

	if (!what) return;
	SDL_AtomicLock(&g_lock);
	i = find(what);
	if (!bits && !ch) {
		if (i >= 0) g_mark[i] = g_mark[--g_marks];
	} else {
		if (i < 0 && g_marks == MARKS) { fprintf(stderr, "private-watch: too much is marked\n"); abort(); }
		if (i < 0) i = g_marks++;
		g_mark[i].what = what;
		g_mark[i].bits = bits;
		g_mark[i].ch = ch;
	}
	SDL_AtomicUnlock(&g_lock);
}

static const void *target_of(SDL_Renderer *r)
{
	SDL_Texture *t = REAL(SDL_GetRenderTarget)(r);

	return t ? (const void *)t : (const void *)r;
}

static void drawn(SDL_Renderer *r, uint32_t bits)
{
	const void *t = target_of(r);

	if (bits) set_bits(t, bits | bits_of(t, NULL), 0);
}

/* "192.168.1.42", wherever in the text: not 10.42's (src/cableid.h, src/captive.h) */
static bool address_in(const char *s)
{
	for (const char *p = s; *p; p++) {
		int a, b, c, d;

		if ((p > s && (p[-1] == '.' || (p[-1] >= '0' && p[-1] <= '9'))) || *p < '0' || *p > '9') continue;
		if (sscanf(p, "%3d.%3d.%3d.%3d", &a, &b, &c, &d) == 4 && a < 256 && b < 256 && c < 256 && d < 256 &&
		    !(a == 10 && b == 42)) return true;
	}
	return false;
}

static uint32_t words_in(const char *s)
{
	uint32_t b = s && g_addresses && address_in(s) ? ADDRESS : 0;

	for (int i = 0; s && i < g_words; i++) if (strstr(s, g_word[i])) b |= 1u << i;
	return b;
}

/* A number that is drawn a digit at a time, on one line */
static void digit(SDL_Renderer *r, char c, int y)
{
	static char run[16];
	static int at;
	const size_t n = strlen(run);

	if (y != at || !c) run[0] = '\0', at = y;
	if (!c) return;
	if (strlen(run) == sizeof run - 1) memmove(run, run + 1, n);
	run[strlen(run) + 1] = '\0';
	run[strlen(run)] = c;
	drawn(r, words_in(run));
}

/* A code goes up as one rectangle for each run of dark modules, row after row
 * (src/hotpanel.c's draw_tile), with nothing else between: they are kept, and
 * looked at when the next thing is drawn. */
static struct { const void *on; SDL_Rect q[QR_SIZE_MAX * QR_SIZE_MAX]; int n; } g_run;

/* A code's corners are seven modules wide: two of them on its first row, and
 * the same two on its seventh */
static bool corners(int *x, int *y, int *size)
{
	for (int i = 0; i < g_run.n; i++) {
		const SDL_Rect a = g_run.q[i];
		int right = 0;

		if (a.w != 7 * a.h) continue;
		for (int k = i + 1; k < g_run.n && !right; k++) {
			const SDL_Rect b = g_run.q[k];

			if (b.y == a.y && b.w == a.w && b.x - a.x >= 14 * a.h && (b.x - a.x) % a.h == 0) right = b.x;
		}
		if (!right) continue;
		for (int k = i + 1, two = 0; k < g_run.n; k++) {
			const SDL_Rect b = g_run.q[k];

			if (b.y != a.y + 6 * a.h || b.w != a.w || (b.x != a.x && b.x != right)) continue;
			if (++two < 2) continue;
			*x = a.x, *y = a.y, *size = (right - a.x) / a.h + 7;
			return true;
		}
	}
	return false;
}

static void code_seen(void)
{
	static unsigned char m[QR_SIZE_MAX * QR_SIZE_MAX];
	char says[512];
	const void *on = g_run.on;
	uint32_t bits = QR;
	int x, y, size;
	bool code = corners(&x, &y, &size), whole = code && size <= QR_SIZE_MAX;

	if (whole) {
		const int h = g_run.q[0].h;

		memset(m, 0, sizeof m);
		for (int i = 0; i < g_run.n; i++) {
			const SDL_Rect q = g_run.q[i];
			const int cx = (q.x - x) / h, cy = (q.y - y) / h, w = q.w / h;

			if (q.x < x || q.y < y || (q.x - x) % h || (q.y - y) % h || cx + w > size || cy >= size) continue;
			memset(m + cy * size + cx, 1, (size_t)w);
		}
		if (qr_read(m, size, says, sizeof says)) {
			bits = words_in(says);
			if (bits || strncmp(says, "https://", 8)) bits |= QR;
		}
	}
	g_run.n = 0;
	if (code && bits) set_bits(on, bits | bits_of(on, NULL), 0);
}

/* The next thing is drawn: a code that was going up is whole */
static void next(void)
{
	if (g_run.n) code_seen();
}

static void run_add(SDL_Renderer *r, const SDL_Rect *q)
{
	const void *on = target_of(r);

	if (g_run.n) {
		const SDL_Rect l = g_run.q[g_run.n - 1];

		if (on != g_run.on || q->h != l.h || q->y < l.y || (q->y - l.y) % l.h || g_run.n == (int)(sizeof g_run.q / sizeof *g_run.q)) next();
	}
	if (q->h < 2 || q->w <= 0 || q->w % q->h) { next(); return; }
	g_run.on = on;
	g_run.q[g_run.n++] = *q;
}

static void copied(SDL_Renderer *r, SDL_Texture *t, int y)
{
	Uint8 a = 255;
	uint32_t b;
	char c;

	next();
	b = bits_of(t, &c);
	REAL(SDL_GetTextureAlphaMod)(t, &a);
	if (!a) return;
	digit(r, c, y);
	drawn(r, b);
}

/* The last picture read back in this frame. A texture filled from other memory
 * in the same frame, smaller and of the same shape, was made from it: the
 * lock's blurred still (src/menukeys_screen.c's still_blur), whose sums are
 * the launcher's own and no call of SDL's. */
static struct { const void *px; uint32_t bits; int w, h; } g_read;

static uint32_t made_smaller(SDL_Texture *t)
{
	int w = 0, h = 0;

	if (!g_read.bits || REAL(SDL_QueryTexture)(t, NULL, NULL, &w, &h) != 0) return 0;
	if (w <= 0 || w >= g_read.w || w * g_read.h != h * g_read.w) return 0;
	/* Its pixels are done with, and their memory is another's next */
	set_bits(g_read.px, 0, 0);
	return g_read.bits;
}

/* ---- text ---------------------------------------------------------------- */

static SDL_Surface *text(SDL_Surface *s, const char *t)
{
	if (s) set_bits(s, words_in(t), t && t[0] && !t[1] ? t[0] : 0);
	return s;
}

WATCH(SDL_Surface *, TTF_RenderUTF8_Blended, (TTF_Font *f, const char *t, SDL_Color c))
{
	return text(REAL(TTF_RenderUTF8_Blended)(f, t, c), t);
}

WATCH(SDL_Surface *, TTF_RenderGlyph_Blended, (TTF_Font *f, Uint16 ch, SDL_Color c))
{
	const char t[2] = { ch < 128 ? (char)ch : 0, 0 };

	return text(REAL(TTF_RenderGlyph_Blended)(f, ch, c), t);
}

/* ---- surfaces and textures ------------------------------------------------ */

static uint32_t surface_bits(const SDL_Surface *s, char *ch)
{
	uint32_t b = bits_of(s, ch);

	return b | (s ? bits_of(s->pixels, NULL) : 0);
}

WATCH(void, SDL_FreeSurface, (SDL_Surface *s))
{
	if (s && s->refcount == 1) set_bits(s, 0, 0), set_bits(s->pixels, 0, 0);
	REAL(SDL_FreeSurface)(s);
}

WATCH(SDL_Surface *, SDL_ConvertSurfaceFormat, (SDL_Surface *s, Uint32 f, Uint32 flags))
{
	SDL_Surface *to = REAL(SDL_ConvertSurfaceFormat)(s, f, flags);
	char c;
	const uint32_t b = surface_bits(s, &c);

	set_bits(to, b, c);
	return to;
}

WATCH(int, SDL_UpperBlit, (SDL_Surface *s, const SDL_Rect *sr, SDL_Surface *d, SDL_Rect *dr))
{
	const uint32_t b = surface_bits(s, NULL);

	if (b) set_bits(d, b | bits_of(d, NULL), 0);
	return REAL(SDL_UpperBlit)(s, sr, d, dr);
}

WATCH(SDL_Texture *, SDL_CreateTextureFromSurface, (SDL_Renderer *r, SDL_Surface *s))
{
	SDL_Texture *t = REAL(SDL_CreateTextureFromSurface)(r, s);
	char c;
	const uint32_t b = surface_bits(s, &c);

	set_bits(t, b, c);
	return t;
}

WATCH(int, SDL_UpdateTexture, (SDL_Texture *t, const SDL_Rect *q, const void *px, int pitch))
{
	uint32_t b = bits_of(px, NULL);

	if (!b && !q) b = made_smaller(t);
	if (b || !q) set_bits(t, b, 0);
	return REAL(SDL_UpdateTexture)(t, q, px, pitch);
}

WATCH(void, SDL_DestroyTexture, (SDL_Texture *t))
{
	next();
	set_bits(t, 0, 0);
	REAL(SDL_DestroyTexture)(t);
}

/* ---- drawing -------------------------------------------------------------- */

WATCH(int, SDL_RenderCopy, (SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *s, const SDL_Rect *d))
{
	copied(r, t, d ? d->y : 0);
	return REAL(SDL_RenderCopy)(r, t, s, d);
}

WATCH(int, SDL_RenderCopyF, (SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *s, const SDL_FRect *d))
{
	copied(r, t, d ? (int)d->y : 0);
	return REAL(SDL_RenderCopyF)(r, t, s, d);
}

WATCH(int, SDL_RenderCopyEx, (SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *s, const SDL_Rect *d, double a,
                              const SDL_Point *c, SDL_RendererFlip f))
{
	copied(r, t, d ? d->y : 0);
	return REAL(SDL_RenderCopyEx)(r, t, s, d, a, c, f);
}

WATCH(int, SDL_RenderCopyExF, (SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *s, const SDL_FRect *d, double a,
                               const SDL_FPoint *c, SDL_RendererFlip f))
{
	copied(r, t, d ? (int)d->y : 0);
	return REAL(SDL_RenderCopyExF)(r, t, s, d, a, c, f);
}

WATCH(int, SDL_RenderGeometry, (SDL_Renderer *r, SDL_Texture *t, const SDL_Vertex *v, int n, const int *i, int ni))
{
	next();
	if (t) drawn(r, bits_of(t, NULL));
	return REAL(SDL_RenderGeometry)(r, t, v, n, i, ni);
}

WATCH(int, SDL_RenderFillRect, (SDL_Renderer *r, const SDL_Rect *q))
{
	if (!q) {
		SDL_BlendMode m = SDL_BLENDMODE_BLEND;
		Uint8 c[4] = { 0 };

		next();
		REAL(SDL_GetRenderDrawBlendMode)(r, &m);
		REAL(SDL_GetRenderDrawColor)(r, c, c + 1, c + 2, c + 3);
		if (m == SDL_BLENDMODE_NONE || c[3] == 255) set_bits(target_of(r), 0, 0);
	} else {
		run_add(r, q);
	}
	return REAL(SDL_RenderFillRect)(r, q);
}

WATCH(int, SDL_RenderClear, (SDL_Renderer *r))
{
	next();
	set_bits(target_of(r), 0, 0);
	return REAL(SDL_RenderClear)(r);
}

WATCH(int, SDL_RenderReadPixels, (SDL_Renderer *r, const SDL_Rect *q, Uint32 f, void *px, int pitch))
{
	next();
	g_read.px = px;
	g_read.bits = bits_of(target_of(r), NULL);
	REAL(SDL_GetRendererOutputSize)(r, &g_read.w, &g_read.h);
	if (q) g_read.w = q->w, g_read.h = q->h;
	set_bits(px, g_read.bits, 0);
	return REAL(SDL_RenderReadPixels)(r, q, f, px, pitch);
}

/* ---- the frame ------------------------------------------------------------ */

/* On the panel as it is presented: what a capture could read from here on */
static void panel(SDL_Renderer *r, uint32_t bits)
{
	static uint32_t *px;
	static int w, h;
	int nw = 0, nh = 0;

	REAL(SDL_GetRendererOutputSize)(r, &nw, &nh);
	if (nw != w || nh != h) {
		free(px);
		w = nw, h = nh;
		px = malloc((size_t)w * (size_t)h * 4);
	}
	if (!px || REAL(SDL_RenderReadPixels)(r, NULL, SDL_PIXELFORMAT_ARGB8888, px, w * 4) != 0) return;
	__atomic_fetch_add(&g_panel->seq, 1, __ATOMIC_ACQ_REL);
	g_panel->bits = bits;
	for (int y = 0; y < PANEL_H; y++)
		for (int x = 0; x < PANEL_W; x++) g_panel->px[y * PANEL_W + x] = px[(y * h / PANEL_H) * w + x * w / PANEL_W];
	__atomic_fetch_add(&g_panel->seq, 1, __ATOMIC_ACQ_REL);
}

WATCH(void, SDL_RenderPresent, (SDL_Renderer *r))
{
	uint32_t bits;

	next();
	bits = bits_of(r, NULL);
	g_frame++;
	if (g_log) fprintf(g_log, "%u %u %x\n", g_frame, g_state ? *g_state : 0, bits);
	if (g_panel) panel(r, bits);
	REAL(SDL_RenderPresent)(r);
	set_bits(r, 0, 0);
	g_read.bits = 0;
}
