/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MP4D_FAR_H
#define MP4D_FAR_H

/* A video whose bytes the launcher brings (src/farwin.h), opened as a file of
 * the card is. Every other path is a file, and these are FFmpeg's own calls
 * then. */
#include <stdbool.h>

struct AVFormatContext;

bool far_is(const char *path);
/* As avformat_open_input. `stop` ends a read that waits for its bytes, with
 * an error; NULL for never. */
int  far_open(struct AVFormatContext **f, const char *path, bool (*stop)(void *), void *ctx);
/* Its streams are known: from here on it plays, and what it read till now is
 * kept for the next time it is opened */
void far_ready(struct AVFormatContext *f);
/* A read was ended by `stop`: the next one, or a seek, is as if it was not */
void far_again(struct AVFormatContext *f);
void far_close(struct AVFormatContext **f);
/* A read of one waits now; and how many ever did */
bool     far_waits(void);
unsigned far_waited(void);

#endif
