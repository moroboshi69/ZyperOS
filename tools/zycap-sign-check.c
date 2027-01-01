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
	v = look(b, 700);
	ck(!v.pictures && !v.loud, "the original reader also retires", "%d pictures, %d loud", v.pictures, v.loud);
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

/* Check the mapping itself. look() deliberately starts after old sound. */
static void sensitive(const char *dir)
{
	char sign[600];
	cap_welcome w;
	pid_t pid;
	int st, screen, live, other;
	const cap_head *h;
	seen v;

	snprintf(sign, sizeof sign, "%s/sign", dir);
	sign_file(sign, "share");
	setenv("ZYCAP_FAKE_SIGN", sign, 1);
	pid = start("xrgb", "0", false);
	unsetenv("ZYCAP_FAKE_SIGN");
	if (pid <= 1) { ck(false, "capture starts", "no child"); return; }
	screen = come(CAP_SCREEN, 0, 0);
	ck(says(screen, CAP_SENSITIVE), "first frame marked", "no answer");
	live = come_as(CAP_READER, 30, CAP_WHOLE, CAP_SHARE_ALL);
	h = welcomed(live, &w);
	ck(h != NULL, "confirmed reader gets a mapping", "none");
	if (h) {
		v = look(h, 700);
		ck(v.sign && v.marked && v.loud, "confirmed reader gets picture and sound", "%d marked, %d loud", v.marked, v.loud);
	}
	const cap_head *active = h;
	/* Give a card time to replace the latest picture before another reader arrives. */
	ck(says(screen, CAP_HIDE), "block overrides consent", "no answer");
	nap(100);
	other = come(CAP_READER, 30, CAP_WHOLE);
	h = welcomed(other, &w);
	ck(h != NULL, "recording gets a mapping", "none");
	if (h) {
		const uint8_t *ring = (const uint8_t *)h + CAP_SOUND_AT;
		unsigned old = 0, loud = 0;

		for (unsigned i = 0; i < CAP_SLOTS; i++) {
			bool mark = true;
			for (int j = 0; j < 64; j++) mark &= cap_pixels(h, i)[j] == FAKE_MARK(j);
			old += mark;
		}
		for (size_t i = 0; i < CAP_SIZE - CAP_SOUND_AT; i++) loud += ring[i] != 0;
		ck(!old && !loud, "no old pixels or audio at welcome", "%u slots, %u bytes", old, loud);
		ck(says(screen, CAP_SENSITIVE), "mark again beside a recorder", "no answer");
		v = look(h, 700);
		ck(v.hidden && !v.marked && !v.loud, "recorder keeps both hidden", "%d marked, %d loud", v.marked, v.loud);
		/* A closed reader keeps its mapping while the live reader resumes.
		 * Use a synthetic test pattern only. The old clock and slots stop. */
		close(other);
		other = -1;
		nap(120);
		const uint64_t frames = h->frames;
		const int64_t sound = h->sound_end;
		v = look(h, 800);
		ck(h->frames == frames && h->sound_end == sound && !v.marked && !v.loud,
		   "a retired mapping receives no later data", "%d pictures, %d loud", v.pictures, v.loud);
		munmap((void *)h, CAP_SIZE);
	}
	if (other >= 0) close(other);
	if (active) {
		v = look(active, 800);
		ck(v.sign && v.marked && v.loud, "the surviving reader resumes", "%d pictures, %d loud", v.pictures, v.loud);
		munmap((void *)active, CAP_SIZE);
	}
	close(live);
	live = come_as(CAP_READER, 30, CAP_WHOLE, CAP_SHARE);
	h = welcomed(live, &w);
	ck(h != NULL, "next share starts", "none");
	if (h) {
		v = look(h, 700);
		ck(v.hidden && !v.marked && !v.loud, "new share defaults to hidden", "%d marked, %d loud", v.marked, v.loud);
		munmap((void *)h, CAP_SIZE);
	}
	close(live);
	close(screen);
	sign_file(sign, NULL);
	kill(pid, SIGTERM);
	waitpid(pid, &st, 0);
}

/* Force the initial read past its deadline and close its only reader
 * before the capture checks the door again. No live display or codec. */
static void first_disconnect(const char *dir)
{
	char gate[180], entered[190];
	int screen, reader, status;
	pid_t pid;
	cap_welcome w;

	snprintf(gate, sizeof gate, "%s/first", dir);
	snprintf(entered, sizeof entered, "%s.in", gate);
	unlink(entered);
	sign_file(gate, "wait");
	setenv("ZYCAP_FAKE_HANG", gate, 1);
	pid = start("nv12", "0", false);
	unsetenv("ZYCAP_FAKE_HANG");
	if (pid <= 1) { unlink(gate); ck(false, "start capture", "no child"); return; }
	screen = come(CAP_SCREEN, 0, 0);
	ck(says(screen, CAP_CLEAR), "visible synthetic panel before first reader", "no reply");
	reader = come(CAP_READER, 60, CAP_WHOLE);
	for (int i = 0; i < 1000 && access(entered, F_OK); i++) nap(2);
	ck(reader >= 0 && !access(entered, F_OK), "first acquisition started", "never entered");
	nap(60);
	close(reader);
	unlink(gate);
	nap(100);
	/* The second connection cannot race the first retirement. */
	const bool idle = says(screen, CAP_HIDE);
	ck(idle, "capture still answers after last reader left during first acquisition", "no reply");
	if (idle) {
		reader = come(CAP_READER, 20, CAP_HALF);
		const cap_head *h = welcomed(reader, &w);

		ck(h && w.fps == 20 && w.size == CAP_HALF && h->frames && (h->slot[h->latest].flags & CAP_HIDDEN),
		   "next reader starts at its own rate with a private card", "wrong welcome");
		if (h) munmap((void *)h, CAP_SIZE);
		close(reader);
	}
	close(screen);
	unlink(entered);
	kill(pid, SIGTERM);
	if (waitpid(pid, &status, 0) == pid)
		ck(WIFEXITED(status) && !WEXITSTATUS(status), "capture exits cleanly", "child status %d", status);
}

/* Wait for the next submission. The previous release, if any, has now
 * gone through the same publish checks as a completed hardware frame. */
static bool next_job(int fd, bool release)
{
	struct pollfd p = { fd, POLLIN, 0 };
	char c;

	return (!release || send(fd, "R", 1, 0) == 1) && poll(&p, 1, 2000) == 1 &&
	       recv(fd, &c, 1, 0) == 1 && c == 'S';
}

static void deferred_rgb(const char *dir)
{
	char sign[600], number[32];
	cap_welcome w;
	const cap_head *h = NULL, *rec = NULL;
	int pair[2], s = -1, r = -1, other = -1, status;
	pid_t pid;

	if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) < 0) {
		ck(false, "test fence", "socketpair failed");
		return;
	}
	snprintf(sign, sizeof sign, "%s/sign", dir);
	snprintf(number, sizeof number, "%d", pair[1]);
	sign_file(sign, "share");
	setenv("ZYCAP_FAKE_FENCE", number, 1);
	setenv("ZYCAP_FAKE_SIGN", sign, 1);
	pid = start("nv12", "0", true);
	unsetenv("ZYCAP_FAKE_SIGN");
	unsetenv("ZYCAP_FAKE_FENCE");
	close(pair[1]);
	if (pid <= 1) { ck(false, "start capture", "no child"); goto done; }
	s = come(CAP_SCREEN, 0, 0);
	ck(says(s, CAP_CLEAR), "screen visible before async capture", "no reply");
	r = come_as(CAP_READER, 30, CAP_HALF, CAP_SHARE | CAP_RGB);
	h = welcomed(r, &w);
	if (!h || w.size != CAP_WHOLE || !next_job(pair[0], false)) {
		ck(false, "full-size RGB share with pending GPU work", "no job");
		goto done;
	}
	/* A rate update is independent of both GPU completion and the RGB
	 * request. An old request to halve the frame must not lose pixels. */
	const cap_want want = { 20, CAP_HALF };
	const int64_t until = now_ns() + 1000 * MS;
	struct pollfd reply = { r, POLLIN, 0 };
	cap_note note = { 0 };
	ck(send(r, &want, sizeof want, 0) == (ssize_t)sizeof want, "request a new RGB cadence", "send");
	while (now_ns() < until && poll(&reply, 1, 1000) == 1 &&
	       recv(r, &note, sizeof note, 0) == (ssize_t)sizeof note && !(note.what & CAP_CHANGED)) {}
	ck((note.what & CAP_CHANGED) && note.fps == 20 && note.size == CAP_WHOLE,
	   "a slow link changes cadence while retaining all pixels", "fps %u, size %u", note.fps, note.size);
	/* The sign needs more than one panel look to become valid. */
	if (!next_job(pair[0], true) || !next_job(pair[0], true)) {
		ck(false, "fence wakeup", "no job");
		goto done;
	}
	const cap_slot picture = h->slot[h->latest];
	uint32_t pixel;
	memcpy(&pixel, cap_pixels(h, h->latest) + 64, sizeof pixel);
	ck(picture.flags == CAP_SIGNED && picture.w == FAKE_W && picture.h == FAKE_H &&
	   picture.fmt == CAP_XRGB8888 && (pixel == 0x204060 || pixel == 0xffffff),
	   "a lossless share receives full-size original pixels", "flags %u, fmt %u, %ux%u, %x",
	   picture.flags, picture.fmt, picture.w, picture.h, pixel);
	ck(says(s, CAP_HIDE) && says(s, CAP_CLEAR), "privacy answers while the GPU is busy", "no answer");
	const uint64_t hidden = h->frames;
	ck(next_job(pair[0], true) && h->frames == hidden && (h->slot[h->latest].flags & CAP_HIDDEN),
	   "a frame from before hide and clear never returns", "old frame");
	other = come(CAP_READER, 30, CAP_WHOLE);
	rec = welcomed(other, &w);
	const uint64_t joined = rec ? rec->frames : 0;
	ck(rec && next_job(pair[0], true) && rec->frames == joined && (rec->slot[rec->latest].flags & CAP_HIDDEN),
	   "a new reader cannot inherit an in-flight frame", "old frame");
	sign_file(sign, NULL);
	ck(next_job(pair[0], true) && !h->slot[h->latest].flags,
	   "the sign vanished before completion", "frame still signed");
	close(other);
	other = -1;
	ck(says(s, CAP_SENSITIVE) && (h->slot[h->latest].flags & CAP_HIDDEN),
	   "requesting RGB grants no access to protected pages", "visible");

done:
	if (h) munmap((void *)h, CAP_SIZE);
	if (rec) munmap((void *)rec, CAP_SIZE);
	if (other >= 0) close(other);
	if (r >= 0) close(r);
	if (s >= 0) close(s);
	if (pid > 1) {
		kill(pid, SIGTERM);
		waitpid(pid, &status, 0);
	}
	close(pair[0]);
	unlink(sign);
}

int main(int argc, char **argv)
{
	if (argc != 3 && (argc != 4 || strcmp(argv[3], "--first-disconnect"))) return 2;
	g_zycap = argv[1];
	snprintf(g_sock, sizeof g_sock, "%s/s", argv[2]);
	signal(SIGPIPE, SIG_IGN);
	setvbuf(stdout, NULL, _IOLBF, 0);
	first_disconnect(argv[2]);
	if (argc == 3) {
		signs();
		deferred_rgb(argv[2]);
		shares(argv[2]);
		sensitive(argv[2]);
	}
	printf(fails ? "%d FAILED\n" : "all ok\n", fails);
	return fails != 0;
}
