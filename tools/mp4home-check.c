/* SPDX-License-Identifier: GPL-3.0-only */
#include "../src/mp4home.h"
#include "../src/mp4queue.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
	const mh_item all[] = { MH_FEATURE, MH_MUSIC, MH_VIDEO, MH_BOOKS, MH_SEARCH };
	const mh_item only[] = { MH_FEATURE, MH_VIDEO, MH_SHOWS, MH_FILMS, MH_SEARCH };
	const mh_item video[] = { MH_MIX, MH_CONTINUE, MH_CLIPS, MH_SHOWS, MH_FILMS, MH_FOLDERS };
	const mh_item sparse[] = { MH_CONTINUE, MH_SHOWS, MH_FOLDERS };
	const mh_item home[] = { MH_FEATURE, MH_MUSIC, MH_VIDEO, MH_BOOKS, MH_CAPTURES, MH_PHOTOS, MH_SEARCH };
	const mh_item bare[] = { MH_CAPTURES, MH_PHOTOS, MH_SEARCH };
	muq q = { 0 };
	int i, j;
	int widths[6];
	const int short_labels[] = { 142, 91, 83, 96, 117, 100 };
	const int long_labels[] = { 155, 78, 74, 96, 180, 103 };
	mh_widths(widths, short_labels, 6, 856);
	for (i = 0; i < 6; i++) assert(widths[i] == 142 || widths[i] == 143);
	mh_widths(widths, long_labels, 6, 856);
	int sum = 0;
	for (i = 0; i < 6; i++) { assert(widths[i] >= long_labels[i]); sum += widths[i]; }
	assert(sum == 856 && widths[0] == 155 && widths[4] == 180);
	tween slide = { 0 };

	/* A move can reverse before it lands. A wrap never crosses the
	 * middle tiles. An idle page finishes without another redraw. */
	mh_slide(&slide, 1, 2, 120, 10);
	assert(tween_at(&slide, 10) == 1 && tween_moving(&slide, 11));
	const float middle = tween_at(&slide, 40);
	assert(middle > 1 && middle < 2);
	mh_slide(&slide, 2, 1, 120, 40);
	assert(tween_at(&slide, 40) == middle && tween_at(&slide, 160) == 1);
	assert(!tween_moving(&slide, 160));
	mh_slide(&slide, 1, 6, 120, 170);
	assert(tween_at(&slide, 170) == 6 && !tween_moving(&slide, 170));

	assert(mh_step(all, 5, 0, 0, 1, false, MH_VIDEO) == 2);
	assert(mh_step(all, 5, 2, 0, -1, false, MH_VIDEO) == 0);
	assert(mh_step(all, 5, 4, 1, 0, true, MH_VIDEO) == 4);
	assert(mh_step(all, 5, 4, 1, 0, false, MH_VIDEO) == 1);
	assert(mh_step(only, 5, 0, 0, 1, false, MH_VIDEO) == 1);
	assert(mh_step(video, 6, 0, 0, 1, false, MH_VIDEO) == 2);
	assert(mh_step(video, 6, 1, 0, 1, false, MH_VIDEO) == 3);
	assert(mh_step(video, 6, 3, 0, -1, false, MH_VIDEO) == 1);
	assert(mh_step(video, 6, 2, -1, 0, false, MH_VIDEO) == 5);
	assert(mh_step(sparse, 3, 0, 0, 1, false, MH_VIDEO) == 1);
	assert(mh_step(sparse, 3, 2, 0, -1, false, MH_VIDEO) == 0);
	assert(mh_step(sparse, 1, 0, 1, 0, false, MH_VIDEO) == 0);
	/* Down goes to the section of what is on top, a capture's too */
	assert(mh_step(home, 7, 0, 0, 1, false, MH_CAPTURES) == 4);
	assert(mh_step(home, 7, 6, 1, 0, false, MH_CAPTURES) == 1);
	/* Nothing used yet: the sections alone, all the way round */
	assert(mh_first_row(bare, 3) == 0);
	assert(mh_step(bare, 3, 0, 1, 0, false, MH_VIDEO) == 1 && mh_step(bare, 3, 2, 1, 0, false, MH_VIDEO) == 0);
	assert(mh_step(bare, 3, 1, 0, -1, false, MH_VIDEO) == 1 && mh_step(bare, 3, 1, 0, 1, false, MH_VIDEO) == 1);
	assert(mh_step(NULL, 0, 0, 0, 1, false, MH_VIDEO) == 0);
	assert(muq_init(&q, 17, 8, MUQ_SHUFFLE, 42));
	for (i = 0; i < 17; ++i) {
		assert(q.order[i] >= 0 && q.order[i] < 17);
		for (j = 0; j < i; ++j) assert(q.order[j] != q.order[i]);
	}
	assert(q.order[0] == 8);
	muq_free(&q);
	puts("mp4home: category focus, held edges, two shortcuts, sparse rows and shuffled permutation passed");
	return 0;
}
