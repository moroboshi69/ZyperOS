/* SPDX-License-Identifier: GPL-3.0-only */
/* check-silentfilm: a video with no sound (src/mp4d/dec.c) is silence for as
 * long as the card gives its file. The daemon's own decoder on a real file,
 * with av_read_frame between them: whole, from a place in it, and with a card
 * that stops giving it, which is a failure and never the file's end. */
#include <libavformat/avformat.h>

static int left = -1;               /* packets the card still gives, -1 all */
static int no_times, given;         /* packets that say no time; how many were read */

static int card_read(AVFormatContext *f, AVPacket *p)
{
	if (left == 0) {
		/* What FFmpeg's demuxers say of a read that failed: the end, and
		 * the input keeps why */
		f->pb->error = AVERROR(EIO);
		return AVERROR_EOF;
	}
	if (left > 0) left--;
	const int r = av_read_frame(f, p);

	if (r >= 0) given++;
	if (r >= 0 && no_times) p->pts = p->dts = AV_NOPTS_VALUE;
	return r;
}
#define av_read_frame card_read
#include "../src/mp4d/dec.c"

static int fails;

/* The seconds the file at `path` gives from `at`; `end` what it said last */
static double plays(const char *path, double at, int packets, int *end)
{
	static int16_t buf[4800 * DEC_CHANNELS];
	char err[160] = "";
	dec *d;
	double pos;

	left = -1;
	if (!(d = dec_open(path, at, 1, -1, err, sizeof err))) { printf("  FAIL it does not open: %s\n", err); fails++; return 0; }
	if (dec_sound(d) != -1) { printf("  FAIL it has sound\n"); fails++; }
	left = packets;
	while ((*end = dec_read(d, buf, 4800)) > 0) { }
	pos = dec_pos(d);
	dec_close(d);
	return pos;
}

static void want(const char *what, double got, double from, double to, int end, int is)
{
	const int ok = got >= from && got <= to && (end < 0) == (is < 0);

	printf("  %s %s: to %.1f s, then %s\n", ok ? "ok  " : "FAIL", what, got, end < 0 ? "a failure" : "the end");
	if (!ok) fails++;
}

int main(int argc, char **argv)
{
	int end = 0;
	double got;

	if (argc < 2) return 2;
	av_log_set_level(AV_LOG_QUIET);
	got = plays(argv[1], 0, -1, &end);
	want("the whole film", got, 19.5, 20.5, end, 0);
	got = plays(argv[1], 12, -1, &end);
	want("from a place in it", got, 19.5, 20.5, end, 0);
	got = plays(argv[1], 0, 80, &end);
	want("the card out in the middle", got, 5, 12, end, -1);
	got = plays(argv[1], 12, 0, &end);
	want("the card out before it starts", got, 12, 12.5, end, -1);
	no_times = 1;
	got = plays(argv[1], 0, -1, &end);
	want("packets with no times", got, 19.5, 20.5, end, 0);
	got = plays(argv[1], 0, 80, &end);
	want("and the card out in the middle", got, 5, 12, end, -1);
	{
		static int16_t buf[4800 * DEC_CHANNELS];
		char err[160] = "";
		dec *d = dec_open(argv[1], 0, 1, -1, err, sizeof err);

		left = -1;
		given = 0;
		if (!d || dec_read(d, buf, 4800) <= 0 || given > 10) { printf("  FAIL one read took %d packets of the file\n", given); fails++; }
		if (d) dec_close(d);
	}
	if (fails) { printf("check-silentfilm: %d failed\n", fails); return 1; }
	printf("check-silentfilm: a film with no sound plays to its end, and fails where the card stops giving it\n");
	return 0;
}
