/* SPDX-License-Identifier: MIT */
/* video.h: H.264 and HEVC pictures for an app, decoded as they arrive.
 *
 * A library of its own beside libzyper, libzyvideo.so.1, so an app that
 * shows no video loads no decoder. It is the system's and part of API level
 * 1: a pack links it and carries no copy. Behind it is the system's own
 * decoder, whose names move every year and are no promise: link this and
 * never that.
 *
 *     zy_video *v = zy_video_open(app, ZY_CODEC_H264, 640, 480, ZY_VIDEO_LOW_DELAY);
 *
 *     // for each unit, on any one thread
 *     if (!zy_video_put(v, unit, bytes, pts)) ask_for_a_key_picture();
 *
 *     // each frame, on the app's thread
 *     const zy_picture *p = zy_video_take(v);
 *     if (p) newest = p->texture;
 *
 * It decodes on the CPU, in the app's own process and in its box: a broken
 * stream breaks this app and nothing else. How large and how fast a picture
 * may be is the handheld's, so ask zy_video_can before choosing one.
 *
 * Threads. What may run at the same time:
 *
 *   zy_video_put     on one thread of the app's, any one: it decodes there
 *                    and returns when it is done, a picture's time or more
 *   zy_video_take    on the app's thread (the one that called zy_open),
 *                    while that put runs. It never waits for the decoding,
 *                    but once after the stream's end (a put of NULL)
 *   the other video  whatever is done with it: two share nothing, so one
 *                    may be opened or closed while the other decodes
 *   zy_video_error   on any thread: each has its own sentence
 *
 * What may not: two puts to one video at once, and zy_video_close while a
 * put to that video runs or may still come. The app ends its thread first
 * and waits for its end (pthread_join, SDL_WaitThread), then closes.
 * zy_video_open, take and close are the app's thread's alone, with
 * zy_video_can: they use its renderer or its count of open videos.
 *
 * MENU and the lock stop the whole app, all its threads at one moment, also
 * in the middle of a put, and it goes on from there: no call here has to be
 * made for that. What changed is the other end. A sender may have closed
 * the connection by then, so at ZY_EV_RESUME look whether it is there, and
 * connect again where not: end the thread, and go on with a key picture. The
 * video may stay open. */
#ifndef ZYPER_VIDEO_H
#define ZYPER_VIDEO_H

#include <zyper/zyper.h>

#ifdef __cplusplus
extern "C" {
#endif

struct SDL_Texture;

typedef enum {
	ZY_CODEC_H264,
	ZY_CODEC_HEVC,
	ZY_CODECS          /* how many there are */
} zy_codec;

/* zy_video_open's flags, and zy_video_can's */
enum {
	/* For a stream somebody plays with. A picture is out as soon as its
	 * unit is in: none is held back, and zy_video_take gives the newest
	 * and skips the ones before it. The decoder can then share only the
	 * parts (slices) of one picture between the CPU's cores, so ask the
	 * sender for four slices a picture and for no B pictures. Without the
	 * flag the decoder works on several pictures at once, which is faster
	 * and holds a few back, and every picture is given, in its order. */
	ZY_VIDEO_LOW_DELAY = 1 << 0
};

typedef struct zy_video zy_video;

typedef struct {
	/* The picture, a texture of the app's renderer: draw it with
	 * SDL_RenderCopy. The library's own; never destroy or change it. */
	struct SDL_Texture *texture;
	int                 w, h;    /* its size in pixels, the texture's whole */
	/* How wide one pixel is for its height: 1 for nearly every stream.
	 * Draw the picture w * pixel_w by h. */
	float               pixel_w;
	long long           pts;     /* what zy_video_put was given with it */
} zy_picture;

/* Whether this handheld plays `codec` at w x h and `fps` pictures a second,
 * opened with the same `flags`. Measured on the handheld itself and never
 * guessed: one nobody has measured measures itself at an app's first question,
 * which then takes two to seven seconds, and keeps the answer in the app's
 * cache. Less than 640 x 480 at 60 it measures once more at the next start,
 * and the better answer stays. On a computer with no handheld's facts given it says yes; run as a
 * handheld with no `video` line, it says no. */
ZY_PUBLIC bool zy_video_can(zy_app *app, zy_codec codec, int w, int h, int fps, unsigned flags);

/* Open a decoder for pictures of w x h at the most. NULL where it cannot
 * (zy_video_error says why): a codec or a size this handheld plays at no
 * rate, a third one at once (two is the most), an app with ZY_OWN_GL. */
ZY_PUBLIC zy_video *zy_video_open(zy_app *app, zy_codec codec, int w, int h, unsigned flags);

/* One whole access unit: everything of one picture, each part behind its
 * start code (00 00 01), as a stream sends it. An MP4 file keeps lengths in
 * place of start codes: write the start codes first. `unit` is the app's
 * again when this returns. `pts` is any number of the app's own, given back
 * with the picture.
 *
 * False when the unit was broken, was larger than the size opened, or
 * needs one that is missing. From then on it is false, with nothing decoded,
 * until a unit with a key picture comes: ask the sender for one. The first
 * unit has to have one too, with its parameter sets before it.
 *
 * What the network lost is the app's to know, so leave a unit out that did
 * not come whole. With ZY_VIDEO_LOW_DELAY the next one then says false.
 * Damage inside a unit is not always found, and may show in the picture.
 *
 * NULL and 0 say that the stream has ended: the pictures still held back
 * are then given, one zy_video_take each. A key picture starts it anew. */
ZY_PUBLIC bool zy_video_put(zy_video *video, const void *unit, size_t bytes, long long pts);

/* The next picture, or NULL when there is none since the last call. What it
 * points to is the library's, and good until the next zy_video_take that
 * gives a picture or until zy_video_close: keep the pointer and draw it
 * again in a frame with nothing new. The struct only ever grows at its end.
 *
 * Without ZY_VIDEO_LOW_DELAY eight wait at the most, and the oldest goes
 * when a ninth comes: take before you put more. */
ZY_PUBLIC const zy_picture *zy_video_take(zy_video *video);

/* Close it, with its pictures. Before zy_close. NULL does nothing. */
ZY_PUBLIC void zy_video_close(zy_video *video);

/* Why the last call on the calling thread said no, one sentence; "" when
 * none has */
ZY_PUBLIC const char *zy_video_error(void);

#ifdef __cplusplus
}
#endif

#endif
