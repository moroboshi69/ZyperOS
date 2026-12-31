/* SPDX-License-Identifier: GPL-3.0-only */
/* A share's sign as the capture sees it (src/zycap/sign.h): its rule alone,
 * then zycap itself over a source made here (tools/zycap-fake.c), with a
 * recording and a share at its door. make check-zycap-sign.
 *
 *     zycap-sign-check ZYCAP FOLDER */
#include "../src/zycap/sign.h"
#include "zycap-door.h"

#include <sys/wait.h>

static void signs(void)
{
	/* An R36S: its frame on the first plane, and a share's pill as src/recplane.c puts it up */
	const sign_plane frame = { .crtc = 39, .fb = 46, .w = 640, .h = 480, .fmt = SIGN_FMT };
	const sign_plane pill = { .crtc = 39, .fb = 47, .w = 48, .h = 30, .fmt = SIGN_FMT, .mark = { RECPLANE_SHARE, 812, 48, 30 }, .lives = true };
	sign_plane p[3] = { frame, pill };
	sign_seen s = { 0 };

	printf("whose sign is up\n");
	ck(sign_up(p, 2), "a share's pill over the frame", "not");
	p[0] = pill, p[1] = frame;
	ck(sign_up(p, 2), "whichever plane is listed first", "not");
	p[0] = frame, p[1] = pill;
	ck(!sign_up(p, 1) && !sign_up(p, 0) && !sign_up(p + 1, 1), "no other plane, none at all, or a sign with no frame", "up");
	/* The level bar over a port, at the right edge: its size, and no mark */
	p[1] = (sign_plane){ .crtc = 39, .fb = 47, .w = 64, .h = 272, .fmt = SIGN_FMT };
	ck(!sign_up(p, 2), "the level bar is not it", "up");
	p[1] = pill;
	p[1].mark = (recplane_mark){ 0 };
	p[1].lives = false;
	ck(!sign_up(p, 2), "nor a recording's pill, of a share's own size", "up");
	p[1] = pill;
	p[1].crtc = 40;
	ck(!sign_up(p, 2), "nor one on another CRTC", "up");
	p[1] = pill;
	p[1].fb = 0;
	ck(!sign_up(p, 2), "nor a plane with no framebuffer", "up");
	p[1] = pill;
	p[1].lives = false;
	ck(!sign_up(p, 2), "nor one that a program left as it crashed", "up");
	p[1] = pill;
	p[1].w = 80;
	ck(!sign_up(p, 2), "nor another sign in a buffer that was a share's", "up");
	p[1] = pill;
	p[1].fmt = 0x34325258u;
	ck(!sign_up(p, 2), "nor a plane of another format", "up");
	p[2] = pill;
	ck(sign_up(p, 3), "and beside one of those it still is", "not");

	/* First the sign, then the picture */
	ck(!sign_look(&s, false, 0) && !sign_look(&s, true, 100 * MS), "the look that finds it does not count", "it does");
	ck(!sign_look(&s, true, 104 * MS), "nor one so soon that the panel may not have it yet", "it does");
	ck(sign_look(&s, true, 133 * MS), "the one after does", "not");
	ck(!sign_look(&s, false, 166 * MS) && !sign_look(&s, true, 200 * MS), "one look without it, and it begins anew", "not");
}

static void sign_file(const char *path, const char *what)
{
	FILE *f;

	if (!what) { unlink(path); return; }
	if ((f = fopen(path, "w"))) { fputs(what, f); fclose(f); }
}

/* The program with a recording and a share at its door, over a panel whose sign comes and goes */
static void shares(const char *dir)
{
	char sign[600];
	const void *b, *b2;
	cap_welcome w;
	int r, r2, s, st;
	seen v;
	pid_t pid;

	printf("a share, and its sign\n");
	snprintf(sign, sizeof sign, "%s/sign", dir);
	sign_file(sign, NULL);
	setenv("ZYCAP_FAKE_SIGN", sign, 1);
	pid = start("xrgb", "0", false);
	unsetenv("ZYCAP_FAKE_SIGN");
	r = come(CAP_READER, 30, CAP_WHOLE);
	b = welcomed(r, &w);
	s = come(CAP_SCREEN, 0, 0);
	if (!b || !says(s, CAP_CLEAR)) {
		ck(false, "a reader is let in", "not");
		kill(pid, SIGKILL);
		waitpid(pid, NULL, 0);
		return;
	}
	/* Nobody shares: what a recording gets is the source's own, with no word on it, whatever is on the panel */
	nap(100);
	v = look(b, 1300);
	ck(v.pictures > 1 && v.marked == v.pictures && !v.flags && !v.other && v.loud > 40000, "a recording alone: each picture as it was made, no word on it",
	   "%d of %d, words %x, %d other, %d loud", v.marked, v.pictures, v.flags, v.other, v.loud);
	sign_file(sign, "share");
	v = look(b, 1300);
	ck(v.pictures > 1 && v.pictures < 12 && v.marked == v.pictures && !v.flags && !v.other, "and the same with a sign on the panel",
	   "%d of %d, words %x, %d other", v.marked, v.pictures, v.flags, v.other);
	sign_file(sign, NULL);
	/* A share beside it */
	r2 = come_as(CAP_READER, 30, CAP_WHOLE, 1);
	b2 = welcomed(r2, &w);
	ck(b2 != NULL, "a share is let in beside it", "not");
	if (!b2) b2 = b;
	v = look(b2, 1300);
	ck(v.pictures > 0 && !v.sign, "no sign: no picture says that there is one", "%d of %d", v.sign, v.pictures);
	ck(v.marked == v.pictures && !v.hidden && !v.other && v.loud > 40000, "and the recording has them all the same, with their sound", "%d of %d, %d hidden, %d loud",
	   v.marked, v.pictures, v.hidden, v.loud);
	sign_file(sign, "share");
	nap(150);
	v = look(b2, 1300);
	ck(v.pictures > 0 && v.sign == v.pictures && v.marked == v.pictures, "the sign is up: each says so", "%d of %d", v.sign, v.pictures);
	sign_file(sign, "recording");
	nap(100);
	v = look(b2, 1300);
	ck(v.pictures > 0 && !v.sign && v.marked == v.pictures, "a recording's pill in its place: none does", "%d of %d", v.sign, v.pictures);
	sign_file(sign, "share");
	nap(150);
	says(s, CAP_HIDE);
	v = look(b2, 1300);
	ck(v.pictures > 0 && !v.sign && v.hidden == v.pictures && !v.marked && !v.loud, "a private screen hides under a sign too", "%d signed, %d of %d hidden, %d loud",
	   v.sign, v.hidden, v.pictures, v.loud);
	/* A page for who watches and nobody who keeps it: hidden while a recording is there, seen once
	 * the share is alone, and a card again before the next recording has its welcome */
	ck(says(s, CAP_LIVE), "a page that is only to be seen live, and it is answered", "not");
	nap(150);
	v = look(b2, 700);
	ck(v.pictures > 0 && v.hidden == v.pictures && !v.marked && !v.loud, "a recording is there: hidden", "%d of %d hidden, %d marked", v.hidden, v.pictures, v.marked);
	close(r);
	nap(150);
	v = look(b2, 1300);
	ck(v.pictures > 0 && v.marked == v.pictures && v.sign == v.pictures && !v.hidden, "the share alone: who watches sees it", "%d of %d, %d signed, %d hidden",
	   v.marked, v.pictures, v.sign, v.hidden);
	r = come(CAP_READER, 30, CAP_WHOLE);
	b = welcomed(r, &w);
	ck(b != NULL, "a recording begins on it", "not let in");
	if (!b) b = b2;
	{
		const cap_head *h = b;

		ck((h->slot[h->latest % CAP_SLOTS].flags & CAP_HIDDEN) != 0, "and has the card with its welcome", "the page");
	}
	v = look(b, 700);
	ck(!v.marked && !v.loud, "and nothing of the page after it", "%d marked, %d loud", v.marked, v.loud);
	/* A secret comes on the page's heels, and a recording with it: the newest picture is of the page yet */
	close(r);
	nap(700);
	says(s, CAP_HIDE);
	r = come(CAP_READER, 30, CAP_WHOLE);
	b = welcomed(r, &w);
	ck(b != NULL, "a recording begins as the page was just hidden", "not let in");
	if (!b) b = b2;
	{
		const cap_head *h = b;

		ck((h->slot[h->latest % CAP_SLOTS].flags & CAP_HIDDEN) != 0, "and has the card with its welcome too", "the page");
	}
	says(s, CAP_CLEAR);
	/* The share goes with no sign up, and nothing of it stays behind */
	sign_file(sign, NULL);
	nap(100);
	close(r2);
	nap(100);
	v = look(b, 1300);
	ck(v.pictures > 1 && v.marked == v.pictures && !v.flags, "the share left with no sign: the recording goes on as before", "%d of %d, words %x", v.marked, v.pictures, v.flags);
	close(r);
	nap(100);
	r = come(CAP_READER, 30, CAP_WHOLE);
	b = welcomed(r, &w);
	if (b) nap(100);
	v = b ? look(b, 1300) : (seen){ 0 };
	ck(v.pictures > 1 && v.marked == v.pictures && !v.flags && v.loud > 40000, "and the next one is not hidden", "%d of %d, words %x, %d loud", v.marked, v.pictures, v.flags, v.loud);
	close(r);
	close(s);
	kill(pid, SIGTERM);
	waitpid(pid, &st, 0);
}

int main(int argc, char **argv)
{
	if (argc != 3) return 2;
	g_zycap = argv[1];
	snprintf(g_sock, sizeof g_sock, "%s/s", argv[2]);
	signal(SIGPIPE, SIG_IGN);
	setvbuf(stdout, NULL, _IOLBF, 0);
	signs();
	shares(argv[2]);
	printf(fails ? "%d FAILED\n" : "all ok\n", fails);
	return fails != 0;
}
