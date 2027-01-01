/* SPDX-License-Identifier: GPL-3.0-only */
/* See capjoin.h. */
#include "capjoin.h"

#include "app.h"
#include "capsay.h"
#include "capshare.h"
#include "platform.h"
#include "private.h"
#include "shareview_screen.h"
#include "sysrec.h"

#include <stdio.h>

#define ASK_MS 250u
#define ASK_HELD_MS 20u         /* a page waits for one that took nobody in */
#define ASK_AGAIN_MS 2000u      /* one that hangs: each asking waits for it a moment */

static char   g_sock[108];
static bool   g_on;
static Uint32 g_asked;

/* True as it joined */
static bool look(void)
{
	const Uint32 now = plat_now_ms();
	const bool was = g_on;

	g_on = private_on();
	/* Taken up here whoever saw it happen: a frame's own look at the
	 * connection may have (private_shown) */
	if (private_gave_up_take()) {
		if (sysrec_heard()) {
			fprintf(stderr, "sysrec: its capture hangs: it ends\n");
			sysrec_stop();
		}
		/* A share the same, told to end and not waited for. This is not
		 * what keeps the page from who watches: a frame's own look can
		 * have given up (private_shown), and that page is on the panel
		 * before anything here runs. The capture's own order keeps it.
		 * This program's hide, or its hello where it was never met, is
		 * in the socket since before the page went up, and the end of
		 * the connection behind it. The capture hears all of that
		 * before its next look (door_turn, src/zycap/zycap.c), and
		 * again after a look that hung, whose picture it then gives to
		 * nobody; and it stays hidden until a screen says anew that it
		 * may be seen (`held`, src/zycap/serve.c). Only where the
		 * capture's door had no room for this program is there no word
		 * of it there, and the end here is all there is. The sound is
		 * made by a thread that goes on: a sender sends none that the
		 * capture's last picture is too old for (SOUND_VOUCHED,
		 * src/zystream/source.c). */
		screenshare_leave(SCREENSHARE_WAY_NO_ANSWER);
		redraw_now();
		return false;
	}
	if (was && !g_on) redraw_now();         /* a frame that waited for an answer need not */
	if (was || g_on) return false;
	if (g_asked && now - g_asked < (private_gave_up() ? ASK_AGAIN_MS : private_held() ? ASK_HELD_MS : ASK_MS)) return false;
	g_asked = now ? now : 1;
	if (!g_sock[0]) {
		snprintf(g_sock, sizeof g_sock, "%s", plat_flag(CAP_SOCK));
		capsay_at(g_sock);
	}
	g_on = private_begin("launcher");
	return g_on;
}

void capjoin_poll(void)
{
	/* Its first frames are what tells the capture it may look */
	if (look()) redraw_now();
}

bool capjoin_behind(void)
{
	const bool joined = look();

	if (plat_resident_shown()) private_covered();
	if (g_on) private_away();
	return joined;
}
