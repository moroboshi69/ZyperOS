/* SPDX-License-Identifier: GPL-3.0-only */
/* See encoder.h. */
#include <string.h>
#include <time.h>

#include <opus.h>
#include <x264.h>

#include "encoder.h"

typedef struct {
	x264_t *x;
	int     w, h, fmt, fps, kbps;
	bool    half;
	int64_t n;
} video_encoder;

static struct {
	video_encoder full, slow;
	OpusEncoder *opus;
	int64_t      start_us;
	enc_stat     stat;
	int          win_late, win_pictures;
} E;

static int64_t mono_us(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

int enc_kbps(int w, int h, int fps)
{
	/* 2500 for 640x480 at 30, by the pixels a second, between 600 and 6000 */
	const int64_t k = 800 + (int64_t)w * h * fps * 1700 / (640 * 480 * 30);

	return k < 600 ? 600 : k > 6000 ? 6000 : (int)k;
}

/* The quality is fixed and the bits are capped: a quarter of a second of them
 * is the most a cut may put ahead of the viewer. For a link with less room it
 * is an eighth, as a whole picture has to fit into what such a link keeps
 * waiting, behind the ones before it. x264 counts pictures, not time: where
 * only every second one comes, each may have twice as much. */
static void video_bits(x264_param_t *q, const video_encoder *v, int kbps, bool half)
{
	q->rc.i_vbv_max_bitrate = kbps * (half ? 2 : 1);
	q->rc.i_vbv_buffer_size = kbps / (v == &E.slow ? 8 : 4);
}

static bool video_open(video_encoder *v, const src_picture *p, int fps, int kbps, bool half)
{
	x264_param_t q;

	if (v->x) x264_encoder_close(v->x);
	v->x = NULL;
	if (x264_param_default_preset(&q, "ultrafast", "zerolatency") < 0) return false;
	q.i_log_level = X264_LOG_ERROR;
	q.i_width = p->w;
	q.i_height = p->h;
	q.i_csp = p->fmt == SRC_NV12 ? X264_CSP_NV12 : X264_CSP_I420;
	q.i_fps_num = (uint32_t)fps;
	q.i_fps_den = 1;
	q.vui.b_fullrange = 0;
	q.vui.i_colmatrix = 6;                  /* BT.601, as the capture makes it */
	/* A picture in is a packet out: one thread, nothing held back */
	q.i_threads = 1;
	q.b_sliced_threads = 0;
	q.i_bframe = 0;
	q.rc.i_lookahead = 0;
	q.i_sync_lookahead = 0;
	q.rc.b_mb_tree = 0;
	q.i_scenecut_threshold = 0;
	/* A whole picture when a viewer comes or asks, and seldom by itself */
	q.i_keyint_max = fps * 10;
	q.rc.i_rc_method = X264_RC_CRF;
	q.rc.f_rf_constant = 23;
	video_bits(&q, v, kbps, half);
	q.b_repeat_headers = 1;                 /* each whole picture says its size: a viewer may come at any one */
	q.b_annexb = 0;
	/* What every browser must take (RFC 7742), and the answer says (sdp.c) */
	if (x264_param_apply_profile(&q, "baseline") < 0 || !(v->x = x264_encoder_open(&q))) return false;
	v->w = p->w;
	v->h = p->h;
	v->fmt = p->fmt;
	v->fps = fps;
	v->kbps = kbps;
	v->half = half;
	return true;
}

static bool picture(video_encoder *v, const src_picture *p, int fps, bool half, int kbps, bool key, const uint8_t **au, size_t *n)
{
	x264_picture_t in, got;
	x264_nal_t *nal = NULL;
	int count = 0, size;
	int64_t us;

	if (p->w < 16 || p->h < 16 || ((p->w | p->h) & 1) || fps < 1) return false;
	if (!v->x || p->w != v->w || p->h != v->h || p->fmt != v->fmt || fps != v->fps) {
		if (!video_open(v, p, fps, kbps, half)) return false;
		key = true;
	} else if (kbps != v->kbps || half != v->half) {
		x264_param_t q;

		x264_encoder_parameters(v->x, &q);
		video_bits(&q, v, kbps, half);
		if (x264_encoder_reconfig(v->x, &q) < 0) return false;
		v->kbps = kbps;
		v->half = half;
	}
	if (!E.start_us) E.start_us = mono_us();
	x264_picture_init(&in);
	in.img.i_csp = p->fmt == SRC_NV12 ? X264_CSP_NV12 : X264_CSP_I420;
	in.img.i_plane = p->fmt == SRC_NV12 ? 2 : 3;
	for (int i = 0; i < in.img.i_plane; i++) {
		in.img.plane[i] = (uint8_t *)(uintptr_t)p->plane[i];
		in.img.i_stride[i] = p->stride[i];
	}
	in.i_pts = v->n++;
	in.i_type = key ? X264_TYPE_IDR : X264_TYPE_AUTO;
	us = mono_us();
	size = x264_encoder_encode(v->x, &nal, &count, &in, &got);
	us = mono_us() - us;
	if (size <= 0 || !count) return false;
	E.stat.pictures++;
	E.stat.bytes += size;
	E.stat.keys += got.b_keyframe;
	E.stat.us += us;
	if (us > E.stat.us_max) E.stat.us_max = us;
	E.win_pictures++;
	/* The quality settings still use the advertised rate. Judge CPU
	 * overruns against the time this group has for each picture. */
	const int cadence = half ? (fps + 1) / 2 : fps;
	if (us > 1000000 / cadence) { E.stat.late++; E.win_late++; }
	*au = nal[0].p_payload;                 /* the picture's parts are one after the other */
	*n = (size_t)size;
	return true;
}

bool enc_picture(const src_picture *p, int fps, bool key, const uint8_t **au, size_t *n)
{
	return picture(&E.full, p, fps, false, enc_kbps(p->w, p->h, fps), key, au, n);
}

bool enc_slow_picture(const src_picture *p, int fps, bool half, int kbps, bool key, const uint8_t **au, size_t *n)
{
	return picture(&E.slow, p, fps, half, kbps, key, au, n);
}

void enc_video_close(bool slow)
{
	video_encoder *v = slow ? &E.slow : &E.full;
	if (v->x) x264_encoder_close(v->x);
	*v = (video_encoder){0};
}

int enc_sound(const int16_t *pcm, uint8_t *out, int cap)
{
	int err = 0, n;

	if (!E.opus) {
		E.opus = opus_encoder_create(SRC_RATE, 2, OPUS_APPLICATION_RESTRICTED_LOWDELAY, &err);
		if (!E.opus) return 0;
		opus_encoder_ctl(E.opus, OPUS_SET_BITRATE(96000));
	}
	n = opus_encode(E.opus, pcm, ENC_SOUND, out, cap);
	return n > 0 ? n : 0;
}

bool enc_is_open(void) { return E.full.x != NULL || E.slow.x != NULL; }

void enc_stats(enc_stat *s)
{
	*s = E.stat;
	s->seconds = E.start_us ? (mono_us() - E.start_us) / 1e6 : 0;
}

int enc_late_since(int *pictures)
{
	const int late = E.win_late;

	*pictures = E.win_pictures;
	E.win_late = E.win_pictures = 0;
	return late;
}

void enc_close(void)
{
	enc_video_close(false);
	enc_video_close(true);
	if (E.opus) opus_encoder_destroy(E.opus);
	memset(&E, 0, sizeof E);
}
