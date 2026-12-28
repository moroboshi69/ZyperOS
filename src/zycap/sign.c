/* SPDX-License-Identifier: GPL-3.0-only */
/* See sign.h. */
#include "sign.h"

bool sign_up(const sign_plane *p, int n)
{
	const sign_plane *frame = NULL;

	/* The frame is the largest, as panel.c has it */
	for (int i = 0; i < n; i++)
		if (p[i].crtc && p[i].fb && (!frame || (uint64_t)p[i].w * p[i].h > (uint64_t)frame->w * frame->h)) frame = &p[i];
	if (!frame) return false;
	for (int i = 0; i < n; i++) {
		const sign_plane *s = &p[i];

		if (s == frame || !s->fb || s->crtc != frame->crtc || s->fmt != SIGN_FMT) continue;
		if ((uint64_t)s->w * s->h >= (uint64_t)frame->w * frame->h) continue;
		/* Only a share's has the mark. Its size is the framebuffer's, or it is
		 * an older sign's that the buffer had before; and a sign that a program
		 * left as it crashed says nothing of a share that runs now */
		if (s->mark.magic == RECPLANE_SHARE && s->mark.w == s->w && s->mark.h == s->h && s->lives) return true;
	}
	return false;
}

bool sign_look(sign_seen *s, bool up, int64_t now)
{
	if (!up || !s->was) {
		s->was = up;
		s->since = now;
		return false;
	}
	return now - s->since >= SIGN_SHOWN_NS;
}
