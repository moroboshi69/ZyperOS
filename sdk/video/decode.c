/* SPDX-License-Identifier: MIT */
/* The decoder: the system's FFmpeg (libavcodec, and libswscale for a
 * picture that is not 8-bit 4:2:0), behind the calls of internal.h. The one
 * file of the SDK that names it, and it knows no SDL.
 *
 * The bytes are a stranger's. What is held to a limit before the decoder
 * sees them: a unit's length (ZYV_UNIT) and, by the decoder itself before it
 * takes any memory, a picture's size (max_pixels, from the size opened).
 *
 * After anything broken the decoder is emptied and nothing is decoded until
 * a key picture. FFmpeg would rather go on and paint over what is missing;
 * a player of a stream then watches the damage spread until a key picture
 * that nobody asked for. */
#include "internal.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>

/* The cores there are to share the work, on every handheld */
#define CORES 4
/* Parameter sets that came with no picture, at the most */
#define SETS (64u * 1024)
/* Pictures a decoder can hold: 16 for their order, and one a thread */
#define HELD (16 + CORES)

struct zyv_decoder {
	AVCodecContext    *cc;
	AVPacket          *pkt;
	struct SwsContext *sws;
	int                w, h;          /* the largest picture taken */
	bool               low_delay;
	bool               waiting;       /* for a key picture */
	bool               whole;         /* a picture that needs none the decoder never had came out since the last start (unready) */
	/* Units with no picture in them (parameter sets sent by themselves),
	 * for the front of the next that has one: the decoder calls a unit with
	 * no picture broken, and with a thread a picture says so units later */
	uint8_t           *sets;
	size_t             n_sets;

	/* Held through every use of what is above: by zyv__put, and by
	 * zyv__take only once the stream has ended */
	pthread_mutex_t    busy;
	/* Held for what is below, for a few instructions at a time, so a frame
	 * never waits for a picture that is being decoded */
	pthread_mutex_t    lock;
	AVFrame           *wait[ZYV_WAIT];
	int                first, n;
	bool               ended;         /* pictures may still be in the decoder */

	AVFrame           *shown;         /* the one zyv__take gave last */
	zyv_order          order;         /* H.264's pictures by their numbers; under busy */
	int                asked;         /* pictures the decoder asked room for in this unit; under busy */
};

static _Thread_local char g_error[200];

const char *zy_video_error(void) { return g_error; }

bool zyv__no(const char *format, ...)
{
	va_list ap;

	va_start(ap, format);
	vsnprintf(g_error, sizeof g_error, format, ap);
	va_end(ap);
	return false;
}

/* Room for a picture, counted. HEVC has no number that says a picture is
 * missing, and what the decoder does is not the same in every FFmpeg: one that
 * another needs and that never came is made up, in 6.1 with no word of it. It
 * takes room as any picture does, so a unit that asks twice says it. */
static int room(AVCodecContext *cc, AVFrame *f, int flags)
{
	((zyv_decoder *)cc->opaque)->asked++;
	return avcodec_default_get_buffer2(cc, f, flags);
}

static int64_t blocks(int side) { return ((int64_t)side + 63) / 64 * 64; }

zyv_decoder *zyv__open(zy_codec codec, int w, int h, bool low_delay)
{
	const AVCodec *av = avcodec_find_decoder(codec == ZY_CODEC_HEVC ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264);
	const char *debug = getenv("ZY_DEBUG");
	static bool quiet;
	const long cores = sysconf(_SC_NPROCESSORS_ONLN);
	zyv_decoder *d;

	/* What it says of a broken stream is a line a slice. Set once, before
	 * there is a decoder whose threads read it (open is one thread's). */
	if (!quiet && (!debug || !*debug || strcmp(debug, "0") == 0)) av_log_set_level(AV_LOG_QUIET);
	quiet = true;
	if (!av) {
		zyv__no("the system's decoder has not this codec");
		return NULL;
	}
	if (!(d = calloc(1, sizeof *d))) goto memory;
	pthread_mutex_init(&d->busy, NULL);
	pthread_mutex_init(&d->lock, NULL);
	d->w = w;
	d->h = h;
	d->low_delay = low_delay;
	d->waiting = true;
	if (!(d->cc = avcodec_alloc_context3(av)) || !(d->pkt = av_packet_alloc())) goto memory;
	/* A picture is coded in whole blocks, 64 pixels a side at the most, and
	 * cut to its size after */
	d->cc->max_pixels = blocks(w) * blocks(h);
	d->cc->thread_count = cores < 1 ? 1 : cores > CORES ? CORES : (int)cores;
	if (low_delay) {
		/* One picture at a time, its slices side by side: a thread a
		 * picture would hold back as many pictures as there are threads */
		d->cc->thread_type = FF_THREAD_SLICE;
		d->cc->flags |= AV_CODEC_FLAG_LOW_DELAY;
		/* Any fault is said at once: the sender is asked for a key
		 * picture, and until then there is none to show */
		d->cc->err_recognition = AV_EF_EXPLODE;
		d->cc->opaque = d;
		d->cc->get_buffer2 = room;
	} else {
		d->cc->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
		/* A picture of H.264 that needs one the decoder never had is
		 * passed over here (unready), not in there: at the end FFmpeg 6.1
		 * stops at the first of them, and a good one behind it, which
		 * came after damage, was never given */
		if (codec == ZY_CODEC_H264) d->cc->flags |= AV_CODEC_FLAG_OUTPUT_CORRUPT;
	}
	if (avcodec_open2(d->cc, av, NULL) < 0) {
		zyv__no("the system's decoder does not open");
		zyv__close(d);
		return NULL;
	}
	return d;
memory:
	zyv__no("no memory for a decoder");
	zyv__close(d);
	return NULL;
}

void zyv__close(zyv_decoder *d)
{
	int i;

	if (!d) return;
	for (i = 0; i < d->n; i++) av_frame_free(&d->wait[(d->first + i) % ZYV_WAIT]);
	av_frame_free(&d->shown);
	free(d->sets);
	av_packet_free(&d->pkt);
	avcodec_free_context(&d->cc);
	sws_freeContext(d->sws);
	pthread_mutex_destroy(&d->lock);
	pthread_mutex_destroy(&d->busy);
	free(d);
}

static bool is_full(const AVFrame *f)
{
	return f->color_range == AVCOL_RANGE_JPEG || f->format == AV_PIX_FMT_YUVJ420P;
}

/* Where the stream does not say, its size does, as every player has it */
static bool is_709(const AVFrame *f)
{
	if (f->colorspace == AVCOL_SPC_UNSPECIFIED) return f->height >= 720;
	return f->colorspace != AVCOL_SPC_BT470BG && f->colorspace != AVCOL_SPC_SMPTE170M && f->colorspace != AVCOL_SPC_FCC;
}

/* `f` as it is, or a copy of it in 8-bit 4:2:0, 16 to 235, where it is
 * anything SDL's renderer has no shader for: ten bits, 4:4:4, the full
 * range with bt709's colors. NULL with no memory. */
static AVFrame *plain(zyv_decoder *d, AVFrame *f)
{
	const bool planes = f->format == AV_PIX_FMT_YUV420P || f->format == AV_PIX_FMT_YUVJ420P;
	const int *rule = sws_getCoefficients(is_709(f) ? SWS_CS_ITU709 : SWS_CS_ITU601);
	AVFrame *to;

	if (planes && !(is_full(f) && is_709(f))) return f;
	if (!(to = av_frame_alloc())) return NULL;
	av_frame_copy_props(to, f);
	to->format = AV_PIX_FMT_YUV420P;
	to->color_range = AVCOL_RANGE_MPEG;
	to->width = f->width;
	to->height = f->height;
	d->sws = sws_getCachedContext(d->sws, f->width, f->height, (enum AVPixelFormat)f->format, f->width, f->height,
	                              AV_PIX_FMT_YUV420P, SWS_BILINEAR, NULL, NULL, NULL);
	if (!d->sws || av_frame_get_buffer(to, 0) < 0 ||
	    (sws_setColorspaceDetails(d->sws, rule, is_full(f), rule, 0, 0, 1 << 16, 1 << 16),
	     sws_scale(d->sws, (const uint8_t *const *)f->data, f->linesize, 0, f->height, to->data, to->linesize)) != f->height) {
		av_frame_free(&to);
		return NULL;
	}
	av_frame_free(&f);
	return to;
}

/* Whether the decoder painted over something in it. H.264's flag alone says
 * something else, where it was asked for (unready). */
static bool damaged(const zyv_decoder *d, const AVFrame *f)
{
	return ((f->flags & AV_FRAME_FLAG_CORRUPT) != 0 && !(d->cc->flags & AV_CODEC_FLAG_OUTPUT_CORRUPT)) ||
	       f->decode_error_flags != 0;
}

/* Whether it is to be passed over: a picture of H.264 that may need one from
 * before the key picture the stream began at, broken by that or not. Behind
 * the first that needs none, in the order they are shown, all are good. The
 * decoder knows that rule too, but with a thread a picture FFmpeg 6.1 can
 * forget it was there, and gave nothing up to the next IDR picture. */
static bool unready(zyv_decoder *d, const AVFrame *f)
{
	if (d->low_delay || d->cc->codec_id != AV_CODEC_ID_H264) return false;
	if (!(f->flags & AV_FRAME_FLAG_CORRUPT)) d->whole = true;
	return !d->whole;
}

/* The next picture out of the decoder: 1 with `*out`, 0 for none now (or
 * none any more), -1 for a broken one, with the sentence said. Under busy. */
static int next(zyv_decoder *d, AVFrame **out)
{
	AVFrame *f = av_frame_alloc(), *p;
	int r;

	*out = NULL;
	if (!f) {
		zyv__no("no memory for a picture");
		return -1;
	}
	while ((r = avcodec_receive_frame(d->cc, f)) == 0 && unready(d, f)) av_frame_unref(f);
	if (r < 0) {
		av_frame_free(&f);
		if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return 0;
		zyv__no("a broken unit");
		return -1;
	}
	if (f->width > d->w || f->height > d->h) {
		zyv__no("a picture of %d x %d, larger than the %d x %d opened", f->width, f->height, d->w, d->h);
		av_frame_free(&f);
		return -1;
	}
	if (damaged(d, f)) {
		zyv__no("a broken unit");
		av_frame_free(&f);
		return -1;
	}
	if (!(p = plain(d, f))) {
		zyv__no("no memory for a picture");
		av_frame_free(&f);
		return -1;
	}
	*out = p;
	return 1;
}

static void keep(zyv_decoder *d, AVFrame *f)
{
	const int most = d->low_delay ? 1 : ZYV_WAIT;

	pthread_mutex_lock(&d->lock);
	if (d->n == most) {
		av_frame_free(&d->wait[d->first]);
		d->first = (d->first + 1) % ZYV_WAIT;
		d->n--;
	}
	d->wait[(d->first + d->n++) % ZYV_WAIT] = f;
	pthread_mutex_unlock(&d->lock);
}

/* What the decoder has ready, kept for zyv__take. False for a broken one. */
static bool ready(zyv_decoder *d)
{
	AVFrame *f;
	int r;

	while ((r = next(d, &f)) > 0) keep(d, f);
	return r == 0;
}

static void set_ended(zyv_decoder *d, bool ended)
{
	pthread_mutex_lock(&d->lock);
	d->ended = ended;
	pthread_mutex_unlock(&d->lock);
}

/* Empty, until a key picture. False, so a call can end with it. */
static bool broken(zyv_decoder *d)
{
	avcodec_flush_buffers(d->cc);
	d->waiting = true;
	d->whole = false;
	return false;
}

static bool put(zyv_decoder *d, const uint8_t *unit, size_t bytes, long long pts)
{
	unsigned what;
	int r;

	if (!unit || !bytes) {
		/* The end: what is held back comes out in zyv__take, a picture
		 * a call, so none is dropped for want of a place to wait */
		if (!d->waiting && avcodec_send_packet(d->cc, NULL) == 0) set_ended(d, true);
		d->waiting = true;
		return true;
	}
	if (bytes > ZYV_UNIT) {
		zyv__no("a unit of %zu bytes: %u is the most", bytes, ZYV_UNIT);
		return broken(d);
	}
	what = zyv__unit(d->cc->codec_id == AV_CODEC_ID_HEVC ? ZY_CODEC_HEVC : ZY_CODEC_H264, unit, bytes);
	if (!(what & ZYV_PARTS)) {
		zyv__no("a unit with no start code (00 00 01) in it");
		return broken(d);
	}
	if (!(what & ZYV_PICTURE)) {
		if (bytes > SETS - d->n_sets || (!d->sets && !(d->sets = malloc(SETS)))) {
			d->n_sets = 0;
			zyv__no("units with no picture, and over %u bytes of them", SETS);
			return broken(d);
		}
		memcpy(d->sets + d->n_sets, unit, bytes);
		d->n_sets += bytes;
		return true;
	}
	if (d->waiting) {
		if (!(what & ZYV_KEY)) return zyv__no("waiting for a key picture");
		/* After an end the decoder takes nothing until it is emptied */
		avcodec_flush_buffers(d->cc);
		d->whole = false;
		set_ended(d, false);
		d->waiting = false;
	}
	/* A copy with the decoder's room behind it, which its threads keep */
	if (av_new_packet(d->pkt, (int)(d->n_sets + bytes)) < 0) {
		zyv__no("no memory for a unit");
		return broken(d);
	}
	if (d->n_sets) memcpy(d->pkt->data, d->sets, d->n_sets);
	memcpy(d->pkt->data + d->n_sets, unit, bytes);
	d->n_sets = 0;
	d->pkt->pts = pts;
	/* For a file nobody is there to ask, and the decoder's made-up picture
	 * is the better answer */
	if (d->low_delay && d->cc->codec_id == AV_CODEC_ID_H264 &&
	    !zyv__follows(&d->order, d->pkt->data, (size_t)d->pkt->size, (what & ZYV_KEY) != 0)) {
		av_packet_unref(d->pkt);
		zyv__no("a unit before this one is missing");
		return broken(d);
	}
	d->asked = 0;
	while ((r = avcodec_send_packet(d->cc, d->pkt)) == AVERROR(EAGAIN))
		if (!ready(d)) break;
	av_packet_unref(d->pkt);
	if (r < 0) {
		zyv__no("a broken unit");
		return broken(d);
	}
	/* With low delay the unit is decoded by now. A key picture may name
	 * pictures from before it, which nothing after it needs */
	if (d->low_delay && d->cc->codec_id == AV_CODEC_ID_HEVC && !(what & ZYV_KEY) && d->asked > 1) {
		zyv__no("a unit before this one is missing");
		return broken(d);
	}
	return ready(d) || broken(d);
}

bool zyv__put(zyv_decoder *d, const uint8_t *unit, size_t bytes, long long pts)
{
	bool good;

	pthread_mutex_lock(&d->busy);
	good = put(d, unit, bytes, pts);
	pthread_mutex_unlock(&d->busy);
	return good;
}

bool zyv__take(zyv_decoder *d, zyv_frame *out)
{
	AVFrame *f = NULL;
	bool ended;
	int i;

	pthread_mutex_lock(&d->lock);
	if (d->n) {
		f = d->wait[d->first];
		d->wait[d->first] = NULL;
		d->first = (d->first + 1) % ZYV_WAIT;
		d->n--;
	}
	ended = d->ended;
	pthread_mutex_unlock(&d->lock);
	if (!f && ended) {
		pthread_mutex_lock(&d->busy);
		/* Not begun anew meanwhile: those pictures are zyv__put's */
		pthread_mutex_lock(&d->lock);
		ended = d->ended;
		pthread_mutex_unlock(&d->lock);
		/* A broken one among the last says so and is passed over: the ones
		 * behind it are good. No decoder holds more than HELD. */
		for (i = 0; ended && !f && i < HELD; i++)
			if (next(d, &f) == 0) break;
		if (ended && !f) set_ended(d, false);
		pthread_mutex_unlock(&d->busy);
	}
	if (!f) return false;
	av_frame_free(&d->shown);
	d->shown = f;
	for (i = 0; i < 3; i++) {
		out->plane[i] = f->data[i];
		out->pitch[i] = f->linesize[i];
	}
	out->w = f->width;
	out->h = f->height;
	out->pixel_w = f->sample_aspect_ratio.num > 0 && f->sample_aspect_ratio.den > 0
	               ? (float)f->sample_aspect_ratio.num / (float)f->sample_aspect_ratio.den : 1.0f;
	out->full = is_full(f);
	out->bt709 = is_709(f);
	out->pts = f->pts;
	return true;
}
