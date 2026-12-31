/* Save That: what is on a rewind's tape, as a video. The last seconds'
 * pictures as the tape has them (packed, every second one) and their sound
 * are copied, which takes a moment while the game stands still, and handed to
 * the encoder on rec.c's thread as fast as it takes them, while the game goes
 * on. Nothing of the tape's look is in it. */
#ifndef DIATOM_CLIP_H
#define DIATOM_CLIP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct { long at; int w, h, bpp, z; uint8_t *data; } clip_pic;

typedef struct {
	clip_pic *pic;                     /* `at`: frames since the clip's start */
	int       pics;
	int16_t (*sound)[2];               /* the frames' samples, one after another */
	uint32_t *len;                     /* and how many each has */
	long      frames;
	double    rate, fps;
} clip;

void clip_free(clip *c);
/* rec.h's rec_feed: the clip to the encoder at `fd`, its length in samples in
 * `end`; false with the encoder gone */
bool clip_feed(void *c, int fd, int64_t *end);
void clip_drop(void *c);

#endif
