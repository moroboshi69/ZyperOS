/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_VIDEO_H
#define ZYPERNET_VIDEO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "codec.h"
#include "gameshare.h"

/* One job, no queue. Only the worker reads the picture and runs the
 * encoder. The loop leaves the encoder and output storage alone until
 * video_take returns the job, even if the guest leaves in the meantime. */
typedef struct {
	zn_pic_enc *enc;
	uint8_t *out;
	size_t   cap;
	bool     reset, stream;
	uint32_t frame;                /* zero when no whole picture was ready */
	uint32_t cost_us;
	long     bytes;                /* zn_pic_encode's result */
} video_job;

bool video_open(zn_share_head *share);
int  video_fd(void);                   /* poll for completion */
bool video_post(video_job job);
int  video_take(video_job *job);       /* 0 pending, 1 done, -1 worker failure */
void video_close(void);

#endif
