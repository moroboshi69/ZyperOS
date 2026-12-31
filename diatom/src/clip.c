/* See clip.h. */
#include "clip.h"

#include <stdlib.h>
#include <string.h>

#include "lz4.h"
#include "rec.h"
#include "recproto.h"

void clip_free(clip *c)
{
	int i;

	if (!c) return;
	for (i = 0; i < c->pics; i++) free(c->pic[i].data);
	free(c->pic);
	free(c->sound);
	free(c->len);
	free(c);
}

void clip_drop(void *c) { clip_free(c); }

bool clip_feed(void *ctx, int fd, int64_t *end)
{
	const clip *c = ctx;
	uint8_t *px = NULL;
	size_t cap = 0, most = 0, had = 0;
	int64_t at = 0, last = -1;
	double silent = 0;
	uint64_t all = 0;
	bool ok = true;
	long f;
	int i = 0;

	for (f = 0; f < c->frames; f++) all += c->len[f];
	for (f = 0; f < c->frames && ok; f++) {
		uint32_t n = c->len[f];

		/* A picture is of the frame before it ends: it is up from that
		 * frame's start */
		for (; i < c->pics && c->pic[i].at <= f + 1 && ok; i++) {
			const clip_pic *p = &c->pic[i];
			const size_t bytes = (size_t)p->w * (size_t)p->h * (size_t)p->bpp;
			const recp_frame v = { (uint32_t)p->w, (uint32_t)p->h, p->bpp == 2 ? RECP_RGB565 : RECP_XRGB8888, 0 };
			const recp_head h = { RECP_FRAME, (uint32_t)(sizeof v + bytes), at > last ? at : last + 1 };

			if ((unsigned)p->w > RECP_MAX_SIDE || (unsigned)p->h > RECP_MAX_SIDE) continue;
			if (bytes > cap) {
				free(px);
				if (!(px = malloc(bytes))) { cap = 0; ok = false; break; }
				cap = bytes;
			}
			if (LZ4_decompress_safe((const char *)p->data, (char *)px, p->z, (int)bytes) != (int)bytes) continue;
			last = h.at;
			ok = rec_give(fd, &h, sizeof h) && rec_give(fd, &v, sizeof v) && rec_give(fd, px, bytes);
		}
		/* No sound before the first picture: there is no file yet */
		if (!all) {
			/* A core that makes none: silence as long as the frame */
			silent += c->rate / c->fps;
			n = (uint32_t)silent;
			silent -= n;
		}
		if (ok && n && last >= 0) {
			const recp_head h = { RECP_SOUND, n * 4, at };

			if (all) {
				ok = rec_give(fd, &h, sizeof h) && rec_give(fd, c->sound + had, (size_t)n * 4);
			} else {
				static const uint8_t none[4096];

				ok = rec_give(fd, &h, sizeof h);
				for (most = (size_t)n * 4; most && ok; most -= most < sizeof none ? most : sizeof none)
					ok = rec_give(fd, none, most < sizeof none ? most : sizeof none);
			}
		}
		if (all) had += n;
		at += n;
	}
	free(px);
	*end = at;
	return ok;
}
