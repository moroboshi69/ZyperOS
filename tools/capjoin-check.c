/* SPDX-License-Identifier: GPL-3.0-only */
/* The launcher's place at the capture (src/capjoin.c) as the capture hangs: a
 * page with a secret waits for it, and then goes up without its answer, and
 * what reads the capture ends there. make check-capjoin. */
#include "app.h"
#include "capjoin.h"
#include "platform.h"
#include "shareview_screen.h"
#include "sysrec.h"

#define GATE_CHECK "capjoin"
#include "private-capture.h"

#include <signal.h>
#include <unistd.h>

/* ---- the launcher's look at it (src/capjoin.c), and what ends there ------- */

Uint32 g_moved_at, g_redraw_at;
static int g_shares_ended, g_recordings_ended;

unsigned plat_now_ms(void) { return (unsigned)ms_now(); }
const char *plat_flag(const char *path) { (void)path; return "/nowhere/capture.sock"; }
bool plat_resident_shown(void) { return false; }
bool sysrec_heard(void) { return true; }
void sysrec_stop(void) { g_recordings_ended++; }
void screenshare_leave(screenshare_way way) { g_shares_ended += way == SCREENSHARE_WAY_NO_ANSWER; }

/* A page waits for a capture that hangs, and its time is over as a frame looks
 * at the connection (`by_frame`), or as the launcher's own look does: a
 * recording and a share end at that look, or at the next, and once */
static void given_up(bool by_frame)
{
	int i;

	CHECK(start(), "given up %d: the capture did not take it", by_frame);
	for (i = 0; i < 5; i++) frame(false, "given up");
	settle();
	private_on();
	private_gave_up_take();              /* of the ones before */
	g_shares_ended = g_recordings_ended = 0;
	g_answers = 0;
	CHECK(!frame(true, "given up"), "given up %d: a secret goes up", by_frame);
	nanosleep(&(struct timespec){ 1, 100 * 1000000L }, NULL);
	CHECK(!private_gave_up() && !g_shares_ended, "given up %d: before anybody looked", by_frame);
	if (by_frame) {
		private_shown(landed);
		CHECK(private_gave_up(), "given up %d: the frame did not see it", by_frame);
	}
	for (i = 0; i < 5; i++) {
		capjoin_poll();
		CHECK(g_shares_ended == 1 && g_recordings_ended == 1, "given up %d: after look %d a share ended %d times, a recording %d",
		      by_frame, i + 1, g_shares_ended, g_recordings_ended);
	}
	g_answers = 1;
	pthread_join(g_th, NULL);
	close(g_end);
	private_end();
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	/* The capture may still be answering as the launcher's end closes: its
	 * send fails and it leaves */
	signal(SIGPIPE, SIG_IGN);
	given_up(false);
	given_up(true);
	if (bad) return 1;
	printf("  ok capjoin: a capture given up ends a recording and a share once, whoever was looking as its time was over\n");
	return 0;
}
