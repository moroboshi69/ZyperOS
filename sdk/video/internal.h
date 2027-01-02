/* SPDX-License-Identifier: MIT */
/* libzyvideo's own parts. unit.c, order.c, facts.c and measure.c are plain C and link nothing;
 * decode.c is the one file that knows FFmpeg; video.c is the one that knows
 * SDL. So the decoder is tested on broken streams with no SDL in the build. */
#ifndef ZYVIDEO_INTERNAL_H
#define ZYVIDEO_INTERNAL_H

#include <zyper/video.h>

#include <stdint.h>

/* The longest side a picture may have, and the largest unit taken. A key
 * picture of the largest size any handheld plays is under 1 MB. */
#define ZYV_SIDE 4096
#define ZYV_UNIT (16u * 1024 * 1024)
/* Pictures that wait for zy_video_take, without ZY_VIDEO_LOW_DELAY */
#define ZYV_WAIT 8

/* ---- What a unit is (unit.c) ---- */

enum {
	ZYV_PICTURE = 1 << 0,   /* it has a part of a picture */
	ZYV_KEY     = 1 << 1,   /* ...of one that needs none before it */
	ZYV_PARTS   = 1 << 2    /* it has a start code at all */
};

/* The next start code's place from `at` on, or `end` */
const uint8_t *zyv__part(const uint8_t *at, const uint8_t *end);

/* What is in `unit`, read from its parts' headers up to the first picture's:
 * a few bytes of a unit, however long it is */
unsigned zyv__unit(zy_codec codec, const uint8_t *unit, size_t bytes);

/* ---- Whether a unit is missing (order.c) ---- */

#define ZYV_SPS 32
#define ZYV_PPS 256

typedef struct {
	struct {
		uint8_t length;    /* bits of a picture's number; 0 for a set not seen */
		bool    planes;    /* three planes coded apart */
		bool    thinned;   /* numbers may be left out */
	}        sps[ZYV_SPS];
	uint8_t  sps_of[ZYV_PPS];
	unsigned last;             /* the last reference picture's number */
} zyv_order;

/* Whether the H.264 `unit` follows the one before it: false when a picture
 * between them never came. Reads its parameter sets into `o`. */
bool zyv__follows(zyv_order *o, const uint8_t *unit, size_t bytes, bool key);

/* ---- What this handheld plays (facts.c) ---- */

/* Whether the facts file at `path` has a line that covers this. `fps` 0:
 * at any rate.
 *
 *   video h264|hevc W H FPS [low-delay]
 *
 * A line is one measured size at one rate. It covers a picture of no more
 * pixels at no higher a rate, opened the same way. */
bool zyv__facts_can(const char *path, zy_codec codec, int w, int h, int fps, bool low_delay);
/* Whether the file has a `video` line at all: with none, nobody measured
 * that handheld, or it is a board that differs from the measured one */
bool zyv__facts_measured(const char *path);

/* ---- The decoder (decode.c) ---- */

typedef struct zyv_decoder zyv_decoder;

/* A picture in memory: three planes, 4:2:0, 8 bits */
typedef struct {
	const uint8_t *plane[3];
	int            pitch[3];
	int            w, h;
	float          pixel_w;
	bool           bt709;       /* which of the two color rules */
	bool           full;        /* 0 to 255, and not 16 to 235: with bt601 alone */
	long long      pts;
} zyv_frame;

zyv_decoder *zyv__open(zy_codec codec, int w, int h, bool low_delay);
bool zyv__put(zyv_decoder *d, const uint8_t *unit, size_t bytes, long long pts);
/* The next picture into `f`, good until the next call here or zyv__close */
bool zyv__take(zyv_decoder *d, zyv_frame *f);
void zyv__close(zyv_decoder *d);

/* ---- A handheld that measures itself (measure.c) ---- */

/* The clock in ms, and a wait until it says so. NULL is the real one. */
typedef struct zyv_clock {
	double (*now)(void);
	void (*until)(double ms);
} zyv_clock;
/* Decode `film` as a stream comes, each picture given to `show` as an app
 * would have it. How many of its pictures a second this handheld keeps up
 * with: 60, 30 or 0, and -1 where there is no film to say it. */
int zyv__measure(const char *film, const zyv_clock *clock, bool (*show)(void *with, const zyv_frame *f), void *with);
/* What such an answer covers: as a `video` line for low delay does, a picture
 * of no more pixels at no higher a rate */
bool zyv__measured_can(int measured, zy_codec codec, int w, int h, int fps, bool low_delay);
/* The clocks that the kernel's devfreq folder `dir` has, the memory's among
 * them: each name with its steps, and where there is one step, where it is */
void zyv__clocks(const char *dir, char *out, size_t n);
/* The answer kept in `path` for this system and the facts `facts`, or -1.
 * `sure`: it need not be measured again. */
int zyv__kept(const char *path, const char *facts, bool *sure);
bool zyv__keep(const char *path, const char *facts, int fps, bool sure);

/* zy_video_error's sentence, printf's way; always false */
bool zyv__no(const char *format, ...)
#if defined(__GNUC__) || defined(__clang__)
	__attribute__((format(printf, 1, 2)))
#endif
	;

#endif
