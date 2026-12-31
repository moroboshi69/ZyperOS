/* SPDX-License-Identifier: GPL-3.0-only */
/* Fetch, for the Super Nintendo: Zyper and his friend Shurastey, a golden
 * retriever, fetch the pack's toys out of bubbles, in a meadow over the
 * clouds. site/player-two.js is the same game on the website; the speeds,
 * the poses and Shurastey's way of playing by himself are its own.
 *
 * Controller 1 is Zyper. Shurastey plays by himself until a button is
 * pressed on controller 2, and by himself again once nobody has touched it
 * for half a minute. A day is a round: the sun is its clock. When all the
 * day's toys are fetched, the last of them gold and for both dogs together,
 * the next day comes. When the night comes first, the dogs sleep.
 *
 * Places are in 1/128 of a pixel: x unsigned (the meadow is 288 wide), y
 * signed. 816-tcc makes far better code of arrays of words than of structs
 * behind pointers, so each thing about a dog is an array of two. */
#include "engine.h"
#include "../art.h"
#include "../gen/sounds.h"

#define ZY 0
#define SH 1

/* ---- speeds, from the website's pixels a second at 60 steps ---- */
#define WALK 111
#define RUN 205
#define CRAWL 47
#define JUMP 352
#define GRAVITY 17
#define FLY 179
#define FLY_DIAG 127
#define GLIDE 9
#define GLIDE_MAX 224
#define RUN_AFTER 18
#define LEFT_EDGE (22 * 128)
#define RIGHT_EDGE 34048u          /* 266 * 128 */
#define FLOOR (GROUND * 128)
#define TOP (48 * 128)

enum { ON_GROUND, IN_AIR, FLYING, NAP };
enum { TITLE, DAWN, PLAY, PARTY, EVENING, NIGHT };
enum { FX_NONE, FX_POP, FX_SPARK, FX_HEART, FX_WOOF, FX_TOY };

/* ---- the dogs ---- */
u16 dog_x[2];
s16 dog_y[2], dog_vx[2], dog_vy[2];
u16 dog_mode[2], dog_left[2];      /* dog_left: he looks to the left */
u16 dog_held[2], dog_land[2], dog_bark[2], dog_hop[2], dog_barked[2];
u16 dog_lie[2], dog_up[2], dog_flew[2], dog_moved[2], dog_woke[2], dog_down[2], dog_sleep[2];
u16 dog_runs[2], dog_fast[2], dog_shown[2];
s16 dog_pitch[2];
u16 dog_gait[2], dog_step[2];      /* the way since his last step's frame, and the frame */
u16 dog_frame[2], dog_sent[2];     /* the frame he shows, and the one in VRAM */
u16 dog_px[2], dog_py[2];          /* his place in whole pixels */
u16 dog_touch[2];                  /* frames since he touched the gold bubble */

const u16 dog_nose[2] = { 14, 22 };
const u16 dog_top[2] = { 21, 30 };
const u16 dog_mid[2] = { 13, 17 };
const u16 dog_reach[2] = { 15, 17 };
const u16 dog_walks[2] = { 128, 245 };       /* the way of a twelfth of a step, and of a stride */
const u16 dog_strides[2] = { 235, 448 };
const u16 dog_quick[2] = { 153, 126 };       /* a run shows over this */

/* What a dog's player asks of him in this step */
s16 in_x, in_y;
u16 in_a, in_jump, in_bark, in_slow;

/* ---- the round ---- */
#define PLACES 10
u16 state, state_t, now, day, toys_day, toys_out, toys_got, score, best;
u16 friend_plays, friend_idle;     /* somebody holds controller 2 */
u16 sky_step, want_step;
u16 seed;
u16 bub_on[3], bub_x[3], bub_y[3], bub_toy[3], bub_slot[3], bub_t[3], bub_drift[3], bub_gold[3];
s16 bub_dx[3], bub_dy[3];          /* where it is this frame */
u16 next_bubble;
u16 cam, arch_col;
u16 dog_got[2];                    /* toys of this day */
u16 day_pos, day_part;             /* the day in 960 parts */
u16 busy;                          /* the most lines of the 262 a frame's work took */
u16 ten_now;                       /* the last step whose number ends in 0 */
u16 letters_gone;                  /* the title's bubbles that burst */

/* ---- the best score, kept behind the battery ----
 * Eight bytes at $70:0000: FTCH, the number, and the number turned over. A
 * new cartridge holds anything at all, so what does not agree is no score. */
#define KEPT ((vuint16 *)0x700000)
#define KEPT_FT 0x5446
#define KEPT_CH 0x4843
#define BEST_MOST 9999

void best_read(void) {
	u16 turned = KEPT[3];              /* by itself: inside the sum below 816-tcc takes its address for it */
	best = KEPT[2];
	turned ^= best;
	if (KEPT[0] != KEPT_FT || KEPT[1] != KEPT_CH || turned != 0xffff || best > BEST_MOST) best = 0;
}

void best_is(void) {
	if (score <= best) return;
	best = score;
	KEPT[0] = KEPT_FT;
	KEPT[1] = KEPT_CH;
	KEPT[2] = best;
	KEPT[3] = best ^ 0xffff;
}

/* ---- effects ---- */
#define FX 18                      /* engine.asm's FX_COUNT */
u16 fx_kind[FX], fx_t[FX], fx_x[FX], fx_y[FX], fx_a[FX], fx_b[FX];
s16 fx_vx[FX], fx_vy[FX];
u16 fx_next;

/* A sine of 64 steps, -16 to 16 */
const s16 sine[64] = { 0, 2, 3, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 15, 16, 16, 16, 16, 16, 15, 15, 14, 13, 12, 11, 10, 9, 8, 6, 5, 3, 2,
	0, -2, -3, -5, -6, -8, -9, -10, -11, -12, -13, -14, -15, -15, -16, -16, -16, -16, -16, -15, -15, -14, -13, -12, -11, -10, -9, -8, -6, -5, -3, -2 };
const u16 square[42] = { 0, 1, 4, 9, 16, 25, 36, 49, 64, 81, 100, 121, 144, 169, 196, 225, 256, 289, 324, 361, 400, 441, 484, 529, 576, 625, 676, 729,
	784, 841, 900, 961, 1024, 1089, 1156, 1225, 1296, 1369, 1444, 1521, 1600, 1681 };
const u16 hop_up[20] = { 0, 1, 3, 4, 5, 6, 7, 8, 8, 8, 8, 8, 7, 7, 6, 5, 4, 3, 1, 0 };
const u16 ripple[10] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5 };
const u16 breath[8] = { 0, 1, 2, 3, 4, 3, 2, 1 };
const u16 bubble_art[TOYS] = { M_BUBBLE0, M_BUBBLE1, M_BUBBLE2, M_BUBBLE3, M_BUBBLE4, M_BUBBLE5 };
const u16 toy_art[TOYS] = { M_TOY0, M_TOY1, M_TOY2, M_TOY3, M_TOY4, M_TOY5 };
const u16 shadow_art[10] = { M_SHADOW0, M_SHADOW0T, M_SHADOW1, M_SHADOW1T, M_SHADOW2, M_SHADOW2T, M_SHADOW3, M_SHADOW3T, M_SHADOW4, M_SHADOW4T };
const u16 digit_art[10] = { M_DIGIT0, M_DIGIT1, M_DIGIT2, M_DIGIT3, M_DIGIT4, M_DIGIT5, M_DIGIT6, M_DIGIT7, M_DIGIT8, M_DIGIT9 };
const u16 letter_art[5] = { M_LETTERF, M_LETTERE, M_LETTERT, M_LETTERC, M_LETTERH };
const u16 star_x[14] = { 14, 47, 71, 96, 118, 139, 163, 187, 206, 238, 31, 151, 222, 84 };
const u16 star_y[14] = { 50, 18, 74, 40, 88, 14, 61, 33, 80, 52, 92, 100, 21, 66 };

/* The first day's toys teach the pad: a walk, a jump, a flight. x, y, toy, drift */
const u16 first_x[8] = { 196, 60, 104, 236, 52, 180, 84, 144 };
const u16 first_y[8] = { 171, 171, 142, 130, 92, 60, 62, 84 };
const u16 first_toy[8] = { TOY_BONE, TOY_STICK, TOY_BALL, TOY_ROPE, TOY_BONE, TOY_FRISBEE, TOY_DUCK, TOY_BALL };
const u16 day_frames[6] = { 60, 54, 48, 43, 39, 35 };       /* frames a step of the sky: 60 steps are a day */
u16 slot_toy[PLACES], slot_x0;

/* ---- small things ---- */
u16 rnd(void) {
	seed = (seed << 2) + seed + 0x3619;
	return seed >> 8;
}

/* A piece of ROM to VRAM in the next blank. `bank` has VMAIN over it: ROWS or COLUMNS */
#define ROWS 0x8000
#define COLUMNS 0x8100
#define ADDR(a) ((u16)(u32)&(a))
void send(u16 vram, u16 from, u16 bank, u16 bytes) {
	u16 q;
	q = nmi_len >> 1;
	nmi_queue[q] = vram;
	nmi_queue[q + 1] = from;
	nmi_queue[q + 2] = bank;
	nmi_queue[q + 3] = bytes;
	nmi_len += 8;
}

u16 fx_new(u16 kind, u16 x, u16 y) {
	u16 i;
	/* The oldest one's place; never a toy's, which has yet to reach the row */
	do {
		i = fx_next;
		fx_next++;
		if (fx_next == FX) fx_next = 0;
	} while (fx_kind[i] == FX_TOY);
	fx_kind[i] = kind;
	fx_t[i] = 0;
	fx_x[i] = x << 4;
	fx_y[i] = y << 4;
	fx_vx[i] = 0;
	fx_vy[i] = 0;
	return i;
}

/* ---- the sky ---- */
/* The palettes go a step at a time to the one that is asked for */
void sky_run(void) {
	if (sky_step == want_step) return;
	if (sky_step < want_step) sky_step++;
	else sky_step--;
	nmi_palette = sky_step << 9;
	nmi_sky = ADDR(skies) + sky_step * SKY_BYTES;
}

/* ---- the row of toys at the top ---- */
#define MAP1 0x6000
#define MAP2 0x6800
#define MAP3 0x7000
void hud_clear(void) {
	send(MAP1 + 32, ADDR(bg1_map), ROWS | bg1_map_bank, 64);       /* its first rows are empty */
	send(MAP1 + 64, ADDR(bg1_map), ROWS | bg1_map_bank, 64);
}
void hud_put(u16 slot, u16 toy, u16 got) {
	u16 from, at;
	from = toy + (toy << 1);
	from <<= 2;                    /* 3 x 2 words */
	if (got) from += TOYS * 12;
	from += ADDR(hud_map);
	at = MAP1 + 32 + slot_x0 + slot + (slot << 1);
	send(at, from, ROWS | hud_map_bank, 6);
	send(at + 32, from + 6, ROWS | hud_map_bank, 6);
}

/* The title's foot names who made the music; the grass comes back with the game */
void credit_clear(void) {
	send(MAP1 + (CREDIT_ROW << 5), ADDR(bg1_map) + (CREDIT_ROW << 6), ROWS | bg1_map_bank, CREDIT_MAP_BYTES);
}

/* ---- the dogs ---- */
void dog_new(u16 i, u16 x, u16 left) {
	dog_x[i] = x << 7;
	dog_y[i] = FLOOR;
	dog_vx[i] = dog_vy[i] = 0;
	dog_mode[i] = ON_GROUND;
	dog_left[i] = left;
	dog_held[i] = dog_land[i] = dog_bark[i] = dog_hop[i] = dog_barked[i] = 0;
	dog_lie[i] = dog_up[i] = dog_flew[i] = dog_woke[i] = dog_down[i] = dog_sleep[i] = 0;
	dog_runs[i] = dog_fast[i] = dog_shown[i] = 0;
	dog_pitch[i] = 0;
	dog_touch[i] = 0;
}

u16 zyper_take;                    /* which of his two barks it is */
void bark(u16 i) {
	u16 f, x;
	if (dog_bark[i] || dog_mode[i] == NAP) return;
	dog_bark[i] = 13;
	dog_barked[i] = 1;
	x = dog_px[i];
	if (dog_left[i]) x -= dog_nose[i] + 9;
	else x += dog_nose[i] + 9;
	f = fx_new(FX_WOOF, x, dog_py[i] - dog_top[i] + 2);
	fx_a[f] = dog_left[i];
	if (i) SOUND(SND_BARK_FRIEND, dog_px[i] - cam, now & 3)
	else {
		zyper_take ^= 1;
		SOUND(SND_BARK_ZYPER + zyper_take, dog_px[i] - cam, now & 1)
	}
}

/* One step of a dog at what his player asks: site/player-two.js's move() */
void move(u16 i) {
	s16 want, v, vy;
	u16 mode, quick, way, x;
	dog_barked[i] = 0;
	if (dog_bark[i]) dog_bark[i]--;
	if (dog_land[i]) dog_land[i]--;
	if (dog_hop[i]) dog_hop[i]--;
	if (dog_touch[i]) dog_touch[i]--;
	mode = dog_mode[i];
	if (mode == NAP) return;
	if (in_x) { dog_left[i] = in_x < 0; dog_moved[i] = 1; }
	if (in_bark) { bark(i); dog_moved[i] = 1; }
	v = dog_vx[i];
	vy = dog_vy[i];
	if (mode == ON_GROUND) {
		if (in_x) { if (dog_held[i] < 255) dog_held[i]++; }
		else dog_held[i] = 0;
		dog_lie[i] = in_y > 0;
		want = 0;
		if (in_x) {
			if (dog_lie[i]) want = CRAWL;
			else if (dog_held[i] > RUN_AFTER) want = in_slow ? 168 : RUN;
			else want = in_slow ? 91 : WALK;
			if (in_x < 0) want = -want;
		}
		want -= v;
		if (want > -4 && want < 4) v += want;
		else v += want >> 2;
		dog_up[i] = in_y < 0 && !in_x;
		if (in_jump) {
			mode = IN_AIR;
			vy = -JUMP;
			dog_lie[i] = dog_up[i] = 0;
			dog_moved[i] = 1;
			SOUND(SND_JUMP, dog_px[i] - cam, i ? 0 : 4)
		}
	} else if (mode == IN_AIR) {
		/* Held past the top of the jump, or pressed again in the air: the cape */
		if (in_jump || (in_a && vy >= 0)) mode = FLYING;
		else {
			if (dog_flew[i]) { vy += GLIDE; if (vy > GLIDE_MAX) vy = GLIDE_MAX; }
			else { vy += GRAVITY; if (vy > 853) vy = 853; }
			want = 0;
			if (in_x > 0) want = in_slow ? 109 : 133;
			if (in_x < 0) want = in_slow ? -109 : -133;
			want -= v;
			v += want >> 3;
		}
	}
	if (mode == FLYING) {
		if (!dog_flew[i]) SOUND(SND_JUMP, dog_px[i] - cam, i ? 5 : 9)
		dog_flew[i] = 1;
		if (!in_a) mode = IN_AIR;
		else {
			way = in_x && in_y ? FLY_DIAG : FLY;
			if (in_slow) way -= way >> 3;
			want = 0;
			if (in_x > 0) want = way;
			if (in_x < 0) want = -(s16)way;
			want -= v;
			if (want > -8 && want < 8) v += want;
			else v += want >> 3;
			want = 0;
			if (in_y > 0) want = way;
			if (in_y < 0) want = -(s16)way;
			want -= vy;
			if (want > -8 && want < 8) vy += want;
			else vy += want >> 3;
		}
	}
	x = dog_x[i] + v;
	if (x < LEFT_EDGE) x = LEFT_EDGE;
	if (x > RIGHT_EDGE) x = RIGHT_EDGE;
	dog_x[i] = x;
	if (mode != ON_GROUND) {
		want = dog_y[i] + vy;
		if (want < TOP) { want = TOP; if (vy < 0) vy = 0; }
		if (want >= FLOOR) {
			want = FLOOR;
			if (vy > 200) SOUND(SND_LAND, dog_px[i] - cam, i ? 0 : 5)
			vy = 0;
			mode = ON_GROUND;
			dog_flew[i] = 0;
			dog_land[i] = 6;
			dog_held[i] = RUN_AFTER;
		}
		dog_y[i] = want;
	}
	dog_vx[i] = v;
	dog_vy[i] = vy;
	dog_mode[i] = mode;
	way = v < 0 ? -v : v;
	/* His gait, and his nose's pitch off the ground, are kept from step to
	 * step, so neither is ever two or three frames of one pose in another */
	quick = mode == ON_GROUND && way > dog_quick[i];
	if (quick) { if (dog_fast[i] < 255) dog_fast[i]++; }
	else dog_fast[i] = 0;
	if (dog_shown[i] < 255) dog_shown[i]++;
	if (dog_runs[i]) { if (!quick && dog_shown[i] >= 9) { dog_runs[i] = 0; dog_shown[i] = 0; } }
	else if (dog_fast[i] > 6) { dog_runs[i] = 1; dog_shown[i] = 0; }
	if (mode == ON_GROUND) {
		dog_pitch[i] = 0;
		dog_gait[i] += way;
		x = dog_runs[i] ? dog_strides[i] : dog_walks[i];
		if (dog_lie[i]) x = 96;
		while (dog_gait[i] >= x) {
			dog_gait[i] -= x;
			dog_step[i]++;
			if (dog_step[i] == 12) dog_step[i] = 0;
		}
	} else {
		if (vy > 77) dog_pitch[i] = 1;
		else if (vy < -77) dog_pitch[i] = -1;
		else if (vy < 51 && vy > -51) dog_pitch[i] = 0;
	}
	dog_px[i] = dog_x[i] >> 7;
	dog_py[i] = (u16)dog_y[i] >> 7;
}

/* The frame he shows. Both dogs' moves are in one order up to the bow (art.h) */
u16 pose(u16 i) {
	u16 t;
	s16 v;
	if (dog_mode[i] == NAP) {
		t = dog_sleep[i];
		if (i == SH) return t < 36 ? SH_LIE : t < 66 ? SH_DOZE : SH_SLEEP + ((now >> 6) & 1);
		if (t < 22) return ZY_DOZE + (t < 14 ? t >> 1 : 7);
		if (t < 36) return ZY_DOZESHUT;
		return ZY_NAP + breath[(now >> 5) & 7];
	}
	if (dog_woke[i]) {
		if (i == SH) return SH_BOW;
		t = (60 - dog_woke[i]) / 5;
		return ZY_STRETCH + t;
	}
	if (dog_mode[i] == FLYING || (dog_mode[i] == IN_AIR && dog_flew[i] && dog_vy[i] < 85)) {
		t = ripple[now - ten_now];
		if (dog_pitch[i] < 0) return ZY_FLYU + t;
		if (dog_pitch[i] > 0 && dog_mode[i] == FLYING) return ZY_FLYD + t;
		return ZY_FLY + t;
	}
	if (dog_mode[i] == IN_AIR) return dog_vy[i] < -149 ? ZY_JUMP : dog_vy[i] < 149 ? ZY_JUMP + 1 : ZY_JUMP + 2;
	if (dog_land[i]) return ZY_SQUASH;
	if (dog_bark[i]) return ZY_BARK;
	v = dog_vx[i];
	if (v < 0) v = -v;
	if (dog_lie[i]) {
		if (i == ZY && v > 6) return ZY_CRAWL + dog_step[i];
		return ZY_LIE;
	}
	if (v > 10) return (dog_runs[i] ? ZY_RUN : ZY_WALK) + dog_step[i];
	if (dog_up[i]) return ZY_UP;
	return ZY_STAND + (((now << 4) - now) >> 5 & 7);
}

const u16 *frames_of(u16 i) {
	return i ? sh_frames : zy_frames;
}

/* His frame's cells to VRAM, when it is another than the one there */
void dog_send(u16 i) {
	const u16 *f;
	u16 vram, from, bank, n, k;
	if (dog_frame[i] == dog_sent[i]) return;
	dog_sent[i] = dog_frame[i];
	f = frames_of(i) + (dog_frame[i] << 3);
	from = f[0];
	bank = ROWS | f[1];
	n = f[2];
	vram = i ? 0x400 : 0;
	k = n > 8 ? 8 : n;
	if (k == 8) send(vram, from, bank, 1024);
	else {
		k <<= 6;
		send(vram, from, bank, k);
		send(vram + 0x100, from + k, bank, k);
	}
	if (n > 8) {
		k = (n - 8) << 6;
		from += 1024;
		send(vram + 0x200, from, bank, k);
		send(vram + 0x300, from + k, bank, k);
	}
}

/* ---- drawing ---- */
void draw_halo(u16 i) {
	u16 x, y, dx, dy, f;
	f = dog_frame[i];
	dx = i ? 17 : 12;
	dy = i ? 43 : 34;
	if (dog_mode[i] == NAP || f == ZY_LIE || f == ZY_BOW || (i == ZY && f >= ZY_CRAWL && f < ZY_NAP) || (i == ZY && f >= ZY_STRETCH && f < ZY_STRETCH + 4)) {
		dx = i ? 16 : 12;
		dy = 19;
		if (dog_mode[i] == NAP && dog_sleep[i] >= 36) dy = 15;
	}
	x = dog_px[i];
	if (dog_left[i]) x -= dx;
	else x += dx;
	y = dog_py[i] - dy - hop_up[dog_hop[i]];
	if (sine[(now + (i << 4)) & 63] > 0) y++;
	draw(M_HALO, x, y, PRIO(2));
}

void draw_dog(u16 i) {
	const u16 *f;
	f = frames_of(i) + (dog_frame[i] << 3);
	draw((dog_left[i] ? f[4] : f[3]), dog_px[i], dog_py[i] - hop_up[dog_hop[i]], PRIO(2));
}

/* His shadow stays on the meadow, smaller the higher he is, thin off the ground */
void draw_shadow(u16 i) {
	u16 high, n;
	high = GROUND - dog_py[i] + hop_up[dog_hop[i]];
	n = (high + 20) >> 5;
	if (i == ZY) n += 2;
	if (n > 4) n = 4;
	n <<= 1;
	if (high > 3) n++;
	draw(shadow_art[n], dog_px[i], GROUND, PRIO(2));
}

void draw_zees(u16 i) {
	u16 z, t, x;
	if (dog_mode[i] != NAP || dog_sleep[i] < 84) return;
	for (z = 0; z < 3; z++) {
		t = (now + (z << 5) + (z << 4) + (i << 4)) & 127;
		if (t < 12 || t > 114) continue;
		x = 12 + (t >> 4) + (z << 1);
		if (i) x += 4;
		x = dog_left[i] ? dog_px[i] - x : dog_px[i] + x;
		draw(z == 0 ? M_ZEE0 : z == 1 ? M_ZEE1 : M_ZEE2, x, GROUND - 28 - (t >> 3) - (z << 1), PRIO(2));
	}
}

const u16 tens[3] = { 1000, 100, 10 };
void draw_number(u16 n, u16 x, u16 y) {
	u16 k, d, on;
	if (n > BEST_MOST) n = BEST_MOST;
	on = 0;
	for (k = 0; k < 3; k++) {
		d = 0;
		while (n >= tens[k]) { n -= tens[k]; d++; }
		if (d) on = 1;
		if (on) { draw(digit_art[d], x, y, PRIO(3)); x += 6; }
	}
	draw(digit_art[n], x, y, PRIO(3));
}

/* ---- effects ---- */
/* The music's own scale, from D: a toy at home rings higher than the one before */
const u16 scale[10] = { 0, 3, 5, 7, 10, 12, 15, 17, 19, 22 };
void fx_run(void) {
	u16 i, k, t, x, y;
	fx_move();
	for (i = 0; i < FX; i++) {
		k = fx_kind[i];
		if (!k) continue;
		t = fx_t[i];
		if (k == FX_TOY) {
			/* To its place at the top: quick, then slower, in a bow */
			if (t >= 32) { fx_kind[i] = FX_NONE; hud_put(fx_b[i], fx_a[i], 1); SOUND(SND_HOME, 128, scale[fx_b[i]]) continue; }
			fx_vx[i] -= fx_vx[i] >> 4;
			fx_vy[i] -= fx_vy[i] >> 4;
			ms_attr = PRIO(3);
			ms_p = toy_art[fx_a[i]];
			ms_x = fx_x[i] >> 4;
			ms_y = (fx_y[i] >> 4) - hop_up[(t >> 1) + 1];
			ms_draw();
			continue;
		}
		x = fx_x[i] >> 4;
		y = fx_y[i] >> 4;
		if (k == FX_POP) {
			if (t >= 15) { fx_kind[i] = FX_NONE; continue; }
			draw(t < 5 ? M_POP0 : t < 10 ? M_POP1 : M_POP2, x, y, PRIO(3) + fx_a[i]);
		} else if (k == FX_SPARK) {
			if (t >= 30) { fx_kind[i] = FX_NONE; continue; }
			/* All six start in one place, under the bubble's burst */
			if (t > 2) draw(t < 10 ? M_SPARK0 : t < 20 ? M_SPARK1 : M_SPARK2, x, y, PRIO(3));
		} else if (k == FX_HEART) {
			if (t >= 90) { fx_kind[i] = FX_NONE; continue; }
			if (t < 76 || t & 2) draw(M_HEART, x, y, PRIO(3));
		} else if (k == FX_WOOF) {
			if (t >= 20) { fx_kind[i] = FX_NONE; continue; }
			if (fx_a[i]) {
				draw(M_WOOF0_F, x - (t >> 3), y, PRIO(3));
				if (t > 6) draw(M_WOOF1_F, x - 5 - (t >> 2), y, PRIO(3));
			} else {
				draw(M_WOOF0, x + (t >> 3), y, PRIO(3));
				if (t > 6) draw(M_WOOF1, x + 5 + (t >> 2), y, PRIO(3));
			}
		}
	}
}

/* ---- the toys ---- */
void bubble_new(void) {
	u16 b, x, y, d, e;
	for (b = 0; b < 3; b++) if (!bub_on[b]) break;
	if (b == 3) return;
	if (day == 1) { x = first_x[toys_out]; y = first_y[toys_out]; }
	else {
		x = rnd();
		x = 36 + x - (x >> 3) - (x >> 5);
		y = 58 + (rnd() >> 1);
		if (y > 171) y = 171;
		/* Each at a height of its own: a line of the screen has room for 34 tiles */
		for (d = 0; d < 3; d++) {
			e = y - bub_y[d] + 28;
			if (bub_on[d] && e < 56) { y += 57; if (y > 171) y -= 113; }
		}
		for (d = 0; d < 2; d++) {              /* never on a dog */
			e = x - dog_px[d] + 44;
			if (e < 88) { x = WORLD_W - x; break; }
		}
	}
	bub_on[b] = 1;
	bub_x[b] = x;
	bub_y[b] = y;
	bub_t[b] = 0;
	bub_slot[b] = toys_out;
	bub_toy[b] = slot_toy[toys_out];
	bub_drift[b] = day > 2 && y < 130 && (toys_out & 1);
	toys_out++;
	bub_gold[b] = toys_out == toys_day;
	if (bub_gold[b]) SOUND(SND_GOLD, x - cam, 0)
	next_bubble = 40;
}

u16 near(u16 d, s16 x, s16 y, u16 bx, u16 by) {
	s16 dx, dy;
	u16 r;
	dx = bx - x;
	dy = by - y;
	if (dx < 0) dx = -dx;
	if (dy < 0) dy = -dy;
	r = d;
	if (dx > r || dy > r) return 0;
	return square[dx] + square[dy] < square[r];
}

/* Anywhere along him, from his middle to his nose; a bark reaches further */
u16 reaches(u16 i, u16 bx, u16 by) {
	u16 x, y, r, half;
	x = dog_px[i];
	y = dog_py[i] - dog_mid[i];
	/* Far from him, as most are most of the time (a bark reaches 40 past his nose) */
	if (bx - x + 64 > 128 || by - y + 64 > 128) return 0;
	r = dog_reach[i];
	if (near(r, x, y, bx, by)) return 1;
	half = dog_nose[i] >> 1;
	x = dog_left[i] ? x - half : x + half;
	y = dog_py[i] - ((dog_mid[i] + dog_top[i]) >> 1);
	if (near(r, x, y, bx, by)) return 1;
	x = dog_left[i] ? x - half : x + half;
	y = dog_py[i] - dog_top[i];
	if (near(r, x, y, bx, by)) return 1;
	return dog_barked[i] && near(40, x, y, bx, by);
}

u16 sun_h, sun_w;                  /* where the sun or the moon is */

void fetched(u16 b, u16 i) {
	u16 x, y, f, k, slot;
	x = bub_dx[b];
	y = bub_dy[b];
	bub_on[b] = 0;
	f = fx_new(FX_POP, x, y);
	SOUND(SND_POP, x - cam, now & 3)
	fx_a[f] = bub_gold[b] ? RECOLOR(2) : i ? RECOLOR(1) : 0;
	/* A low sun takes tiles of the lines the dogs are on: a spark fewer */
	for (k = sun_h > 80 && sun_h < 122; k < 6; k++) {
		f = fx_new(FX_SPARK, x, y);
		fx_vx[f] = sine[(k * 11 + 20) & 63];
		fx_vy[f] = sine[(k * 11 + 4) & 63] - 3;
	}
	/* It flies to its place: fx_x here is on the screen, as the row is. The
	 * way of 32 steps that each lose a sixteenth is about 14 first steps */
	slot = bub_slot[b];
	f = fx_new(FX_TOY, x - cam, y);
	fx_a[f] = bub_toy[b];
	fx_b[f] = slot;
	k = ((slot_x0 + slot + (slot << 1)) << 3) + 12;
	fx_vx[f] = (s16)(k - (x - cam)) + ((s16)(k - (x - cam)) >> 3);
	fx_vy[f] = (s16)(16 - y) + ((s16)(16 - y) >> 3);
	dog_got[i]++;
	toys_got++;
	score++;
	if (dog_mode[i] == ON_GROUND) dog_hop[i] = 19;
}

void bubbles_run(void) {
	u16 b, x, y, both;
	if (next_bubble) next_bubble--;
	else if (toys_out < toys_day) {
		b = toys_out - toys_got;
		/* The last waits for all the others: it is gold, and for both dogs */
		if (toys_out + 1 == toys_day ? b == 0 : b < (day == 1 ? 2 : 3)) bubble_new();
	}
	for (b = 0; b < 3; b++) {
		if (!bub_on[b]) continue;
		bub_t[b]++;
		x = bub_x[b];
		if (bub_drift[b]) x += sine[(bub_t[b] >> 1) & 63];
		y = bub_y[b] + (sine[(now + (b << 4)) & 63] >> 3);
		bub_dx[b] = x;
		bub_dy[b] = y;
		if (bub_t[b] < 15) continue;
		if (bub_gold[b]) {
			both = 0;
			if (dog_mode[ZY] != NAP && reaches(ZY, x, y)) dog_touch[ZY] = 30;
			if (dog_mode[SH] != NAP && reaches(SH, x, y)) dog_touch[SH] = 30;
			if (dog_touch[ZY] && dog_touch[SH]) { fetched(b, ZY); dog_hop[SH] = dog_mode[SH] == ON_GROUND ? 19 : 0; }
			continue;
		}
		if (dog_mode[ZY] != NAP && reaches(ZY, x, y)) fetched(b, ZY);
		else if (dog_mode[SH] != NAP && reaches(SH, x, y)) fetched(b, SH);
	}
}

void bubbles_draw(void) {
	u16 b, x, a;
	for (b = 0; b < 3; b++) {
		if (!bub_on[b]) continue;
		x = bub_dx[b];
		a = PRIO(2);
		if (bub_gold[b]) {
			a += RECOLOR(2);
			/* One dog has it: it shakes, for the other to come */
			if ((dog_touch[ZY] || dog_touch[SH]) && now & 2) x++;
		}
		if (bub_t[b] < 7) draw(M_POP1, x, bub_dy[b], a);
		else draw(bubble_art[bub_toy[b]], x, bub_dy[b], a);
	}
}

/* ---- Shurastey, when nobody plays him: site/player-two.js's playerOne() ---- */
u16 ai_idle, ai_called, ai_answer, ai_going, ai_wake;
s16 ai_aim(u16 bx) {
	s16 ahead;
	ahead = bx - dog_px[SH];
	if (dog_left[SH]) ahead = -ahead;
	if (ahead < -6) { ai_going = 1; return dog_left[SH] ? 1 : -1; }
	if (ai_going) ai_going = ahead > 13;
	else ai_going = ahead > 25;
	if (!ai_going) return 0;
	return dog_left[SH] ? -1 : 1;
}
void face(u16 i, u16 other) {
	s16 d;
	d = dog_px[other] - dog_px[i];
	if (d > 6) dog_left[i] = 0;
	if (d < -6) dog_left[i] = 1;
}
void friend_ai(void) {
	u16 b, target, far, d, high;
	s16 dx, way;
	in_x = in_y = 0;
	in_a = in_jump = in_bark = 0;
	in_slow = 1;
	/* The toy that is furthest from Zyper; none while he is ahead of him */
	target = 3;
	far = 0;
	for (b = 0; b < 3; b++) {
		if (!bub_on[b] || bub_t[b] < 42) continue;
		if (!bub_gold[b] && dog_got[SH] > dog_got[ZY] - (toys_out - toys_got == 1)) continue;
		dx = bub_x[b] - dog_px[ZY];
		d = dx < 0 ? -dx : dx;
		d++;
		if (d > far) { far = d; target = b; }
	}
	if (dog_mode[SH] == NAP) {
		dog_sleep[SH]++;
		if (state == PLAY && (target != 3 || dog_barked[ZY])) { dog_mode[SH] = ON_GROUND; dog_woke[SH] = 33; ai_idle = 0; ai_answer = 45; }
		return;
	}
	if (dog_woke[SH]) { dog_woke[SH]--; return; }
	if (ai_answer) { ai_answer--; if (!ai_answer) in_bark = 1; }
	else if (dog_barked[ZY]) ai_answer = 25;
	if (state == PARTY) {
		if (dog_mode[SH] != ON_GROUND) return;
		dx = dog_px[ZY] - dog_px[SH];
		if (dx > 58) in_x = 1;
		else if (dx < -58) in_x = -1;
		else if (dx >= 0 && dx < 34 && dog_x[SH] > LEFT_EDGE + 640) in_x = -1;      /* beside him, not in front of him */
		else if (dx < 0 && dx > -34 && dog_x[SH] < RIGHT_EDGE - 640) in_x = 1;
		else {
			face(SH, ZY);
			if ((now & 63) == 0) dog_hop[SH] = 19;
			if ((now & 127) == 32) in_bark = 1;
		}
		return;
	}
	if (target == 3) {
		if (dog_mode[SH] != ON_GROUND) return;
		if (ai_idle < 60000u) ai_idle++;
		face(SH, ZY);
		if (dog_py[ZY] < GROUND - 50) in_y = -1;
		if (state != PLAY) return;
		if (ai_idle > 780) { dog_mode[SH] = NAP; dog_sleep[SH] = 0; dog_vx[SH] = 0; }
		else if (ai_idle > 240 && (ai_idle & 255) == 0) in_bark = 1;
		return;
	}
	ai_idle = 0;
	way = ai_aim(bub_dx[target]);
	high = GROUND - bub_dy[target];
	dx = bub_dx[target] - dog_px[SH];
	if (dx < 0) dx = -dx;
	if (high < 38) in_x = way;
	else if (high < 64) {
		if (dog_mode[SH] == ON_GROUND && !way) in_jump = 1;
		else in_x = way;
	} else if (dog_mode[SH] == ON_GROUND) {
		if (dx > 34) in_x = bub_dx[target] > dog_px[SH] ? 1 : -1;
		else { in_jump = 1; in_a = 1; }
	} else {
		in_a = 1;
		in_x = way;
		dx = bub_dy[target] - (dog_py[SH] - dog_top[SH]);
		if (dx > 4) in_y = 1;
		if (dx < -4) in_y = -1;
	}
}

/* ---- the players' hands ---- */
#define ANY (KEY_A | KEY_B | KEY_X | KEY_Y | KEY_START | KEY_SELECT | KEY_L | KEY_R)
#define WAYS (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)
void hands(u16 i, u16 pad, u16 down) {
	in_x = in_y = 0;
	in_slow = 0;
	if (pad & KEY_RIGHT) in_x = 1;
	if (pad & KEY_LEFT) in_x = -1;
	if (pad & KEY_DOWN) in_y = 1;
	if (pad & KEY_UP) in_y = -1;
	in_a = pad & (KEY_A | KEY_B);
	in_jump = down & (KEY_A | KEY_B);
	in_bark = down & (KEY_X | KEY_Y);
	if (dog_mode[i] == NAP) {
		dog_sleep[i]++;
		if (state == PLAY && down) { dog_mode[i] = ON_GROUND; dog_woke[i] = 59; dog_down[i] = 0; }
	} else if (state == PLAY && dog_mode[i] == ON_GROUND && in_y > 0) {
		dog_down[i]++;                         /* Down held for five seconds: he falls asleep, as in Try It */
		if (dog_down[i] > 300) { dog_mode[i] = NAP; dog_sleep[i] = 0; dog_vx[i] = 0; dog_down[i] = 0; }
	} else dog_down[i] = 0;
	if (dog_woke[i] || state == DAWN) {
		if (dog_woke[i]) dog_woke[i]--;
		in_x = in_y = 0;
		in_a = in_jump = in_bark = 0;
	}
}

/* ---- the days ---- */
void day_new(void) {
	u16 i;
	day++;
	toys_day = day == 1 ? 8 : 10;
	slot_x0 = day == 1 ? 4 : 1;
	toys_out = toys_got = 0;
	dog_got[ZY] = dog_got[SH] = 0;
	for (i = 0; i < PLACES; i++) {
		if (day == 1 && i < 8) slot_toy[i] = first_toy[i];
		else { slot_toy[i] = rnd() & 7; if (slot_toy[i] >= TOYS) slot_toy[i] -= TOYS; }
	}
	for (i = 0; i < 3; i++) bub_on[i] = 0;
	next_bubble = 20;
	day_pos = day_part = 0;
	hud_clear();
	state = DAWN;
	state_t = 0;
	want_step = 0;
	ai_idle = ai_answer = 0;
}

void sleep_all(void) {
	u16 i;
	for (i = 0; i < 2; i++) {
		dog_mode[i] = NAP;
		dog_sleep[i] = 0;
		dog_vx[i] = 0;
		dog_woke[i] = 0;
		dog_hop[i] = 0;
	}
}

const u16 sun_y[62] = { 136, 131, 126, 121, 116, 111, 106, 101, 96, 92, 87, 83, 78, 74, 70, 67, 63, 60, 57, 54, 51, 49, 46, 45, 43, 41, 40, 39, 39, 38, 38, 38, 39, 39, 40, 41, 43, 45, 46, 49, 51, 54, 57, 60, 63, 67, 70, 74, 78, 83, 87, 92, 96, 101, 106, 111, 116, 121, 126, 131, 136, 137 };

void sun_run(void) {
	u16 s;
	s16 rise;
	if (state == PLAY || (state == DAWN && sky_step < 40) || state == PARTY) {
		/* A pixel at a time both ways: across in one product, as parts that
		 * are each rounded move together, and by three. The table is read
		 * once a line, as 816-opt takes two reads in one for the same */
		s = day_pos >> 4;
		sun_w = 22 + ((day_pos * 55) >> 8);
		sun_h = sun_y[s];
		s++;
		rise = sun_y[s];
		rise -= sun_h;
		rise *= day_pos & 15;
		sun_h += rise >> 4;
		return;
	}
	/* The moon: up when it is dark, down again in the morning */
	if (state == DAWN) { if (sun_h < 140) sun_h += 4; return; }
	if (sky_step > 44) {
		if (sun_w != 216) { sun_w = 216; sun_h = 140; }
		if (sun_h > 28) sun_h--;
	} else if (sun_h < 140) sun_h += 2;
}

/* ---- the picture ---- */
u16 fx_end;                       /* OAM up to here is the effects' */
void draw_all(void) {
	u16 i, x, y;
	s16 c;
	/* Both dogs stay in the picture, 32 pixels narrower than the meadow */
	c = ((dog_px[ZY] + dog_px[SH]) >> 1) - 128;
	if (c < 0) c = 0;
	if (c > WORLD_W - 256) c = WORLD_W - 256;
	if (cam < c && (now & 1)) cam++;
	if (cam > c && (now & 1)) cam--;
	nmi_cam = cam;
	nmi_back = cam >> 1;
	if ((now & 15) == 0) nmi_drift[0]--;
	if ((now & 31) == 0) { nmi_drift[1]--; nmi_drift[2]--; }
	if ((now & 31) == 16) nmi_drift[1]--;
	if ((now & 31) == 8) nmi_drift[3]--;

	/* First, as a console with too much on a line leaves out the first */
	fx_run();
	fx_end = ms_o;
	if (state == TITLE) {
		for (i = 0; i < 5; i++) {
			if (i < letters_gone) continue;
			x = 42 + i * 43;
			y = (i & 1 ? 64 : 92) + (sine[(now + i * 12) & 63] >> 3);
			ms_attr = PRIO(3);
			ms_x = x; ms_y = y; ms_p = letter_art[i];
			ms_draw();
			ms_attr = PRIO(2) + (i & 1 ? RECOLOR(1) : 0);
			ms_p = M_RING;
			ms_draw();
		}
		if (!letters_gone && (now & 63) < 44) { ms_x = 128; ms_y = 130; ms_p = M_PLAY; ms_attr = PRIO(2); ms_draw(); }
	}
	if (state == NIGHT) {
		x = cam + 128;
		draw(toy_art[slot_toy[0]], x - 30, 70, PRIO(3));
		draw_number(score, x - 14, 70);
		draw(M_CROWN, x + 14, 70, PRIO(3));
		draw_number(best, x + 28, 70);
	}
	/* Whose is whose, until each has moved */
	for (i = 0; i < 2; i++)
		if (state == PLAY && !dog_moved[i] && (i == ZY || friend_plays) && now & 16)
			draw(i ? M_YOU1 : M_YOU0, dog_px[i], dog_py[i] - (i ? 60 : 50), PRIO(3));
	draw_zees(ZY);
	draw_zees(SH);
	draw_halo(ZY);
	draw_dog(ZY);
	draw_halo(SH);
	draw_dog(SH);
	bubbles_draw();
	draw_shadow(ZY);
	draw_shadow(SH);
	/* The air's small things: butterflies by day, fireflies at night */
	for (i = 0; i < 3; i++) {
		x = 60 + (i << 6) + sine[((now >> 2) + i * 21) & 63] + (i << 4);
		y = 154 - (i & 1 ? 14 : 0) + (sine[((now >> 1) + i * 9) & 63] >> 1);
		if (sky_step > 50) {
			c = (now + (i << 5)) & 127;
			if (c < 70) draw(c > 18 && c < 52 ? M_GLOW1 : M_GLOW0, x, y, PRIO(2));
		} else if (i < 2 && sky_step < 44) draw((now + i) & 4 ? M_FLY1 : M_FLY0, x, y, PRIO(2));
	}
	for (i = 0; i < 2; i++) {
		x = (now + (i << 6) + (i << 5)) & 191;
		if (x < 176) draw(x < 112 ? M_SMOKE0 : M_SMOKE1, CHIMNEY_X + (sine[(x >> 1) & 63] >> 3) + (x >> 5), CHIMNEY_Y - 2 - (x >> 3), PRIO(2));
	}
	/* From 122 down the mountains hide all of it, and a line has 34 tiles */
	if (sun_h < 122) { ms_x = sun_w; ms_y = sun_h; ms_p = M_SUN; ms_attr = PRIO(0); ms_draw(); }
	if (sky_step > 52)
		for (i = 0; i < 14; i++)
			if ((state != TITLE || star_y[i] < 56) && ((now + i * 37) & 255) > 20) { ms_x = star_x[i]; ms_y = star_y[i]; ms_p = M_STAR; ms_attr = PRIO(0); ms_draw(); }
}

/* ---- a step ---- */
void players(void) {
	hands(ZY, pad_keys[0], pad_keysdown[0]);
	move(ZY);
	/* Anything pressed on controller 2 and Shurastey is a friend's */
	if (pad_keysdown[1]) {
		if (!friend_plays) { friend_plays = 1; dog_moved[SH] = 0; }
		friend_idle = 0;
	} else if (friend_plays && !pad_keys[1]) {
		friend_idle++;
		if (friend_idle > 1800) { friend_plays = 0; ai_idle = 0; }
	}
	if (friend_plays && state != PARTY) hands(SH, pad_keys[1], pad_keysdown[1]);
	else friend_ai();
	move(SH);
}

/* The music: soft while the dogs sleep, gone while the title's letters burst,
 * and from its start with the day (step()) */
#define MUSIC_DAY 74
#define MUSIC_NIGHT 34
void sound_run(void) {
	u16 i;
	if (letters_gone) { if (mus_volume > 2) mus_volume -= 3; }
	else {
		i = state == TITLE || state == NIGHT || (state == EVENING && toys_got != toys_day) ? MUSIC_NIGHT : MUSIC_DAY;
		if (mus_volume < i) mus_volume++;
		else if (mus_volume > i && now & 1) mus_volume--;
	}
	for (i = 0; i < 2; i++)
		if (dog_mode[i] == NAP && dog_sleep[i] > 60 && (now & 255) == (i ? 160 : 32)) SOUND(SND_SNORE, dog_px[i] - cam, i ? 0 : 7)
}

void step(void) {
	u16 pressed, i, f;
	now++;
	ten_now += (now - ten_now == 10) ? 10 : 0;
	pressed = (pad_keysdown[0] | pad_keysdown[1]);
	state_t++;
	if (state == TITLE || state == NIGHT) {
		dog_sleep[ZY]++;
		dog_sleep[SH]++;
		if (letters_gone) {
			if ((state_t & 3) == 0) {
				if (state == TITLE && letters_gone < 5) {
					f = fx_new(FX_POP, 42 + letters_gone * 43 + cam, letters_gone & 1 ? 64 : 92);
					fx_a[f] = letters_gone & 1 ? RECOLOR(1) : 0;
					SOUND(SND_POP, 42 + letters_gone * 43, letters_gone << 1)
				}
				letters_gone++;
				if (letters_gone > 5) {
					letters_gone = 0;
					day = 0;
					score = 0;
					day_new();
					mus_again = 1;
					mus_volume = MUSIC_DAY;
					for (i = 0; i < 2; i++) { dog_mode[i] = ON_GROUND; dog_woke[i] = 59; dog_moved[i] = 0; }
				}
			}
		} else if (pressed && state_t > 30) {
			seed += now;
			friend_plays = pad_keysdown[1] != 0;
			friend_idle = 0;
			if (state == TITLE) { f = fx_new(FX_POP, 42 + cam, 92); fx_a[f] = 0; SOUND(SND_POP, 42, 0) credit_clear(); }
			letters_gone = 1;
			state_t = 0;
		}
	} else if (state == DAWN) {
		players();
		if (state_t >= 8 && state_t < 8 + toys_day) hud_put(state_t - 8, slot_toy[state_t - 8], 0);
		if (sky_step == 0 && state_t > 58) { state = PLAY; state_t = 0; }
	} else if (state == PLAY) {
		players();
		bubbles_run();
		day_part += 16;
		i = day > 6 ? 35 : day_frames[day - 1];
		while (day_part >= i) { day_part -= i; day_pos++; }
		want_step = day_pos >> 4;
		if (toys_got == toys_day) { state = PARTY; state_t = 0; arch_col = 0; SOUND(SND_DONE, 128, 0) best_is(); }
		else if (day_pos >= 960) {
			/* The night came first: the bubbles burst and the dogs sleep */
			for (i = 0; i < 3; i++) if (bub_on[i]) { f = fx_new(FX_POP, bub_dx[i], bub_dy[i]); fx_a[f] = 0; bub_on[i] = 0; }
			state = EVENING;
			state_t = 0;
			SOUND(SND_LATE, 128, 0)
			want_step = 63;
			best_is();
		}
	} else if (state == PARTY) {
		players();
		want_step = 0;
		if (arch_col < 36 && (state_t & 1)) {
			i = arch_col < 32 ? MAP2 + arch_col : MAP2 + 0x400 - 32 + arch_col;
			send(i, ADDR(bg2_arch) + (arch_col << 6), COLUMNS | bg2_arch_bank, 64);
			arch_col++;
		}
		if ((state_t & 15) == 0) {
			i = rnd();
			f = fx_new(FX_HEART, ((dog_px[ZY] + dog_px[SH]) >> 1) + (sine[i & 63] << 1), GROUND - 34);
			fx_vy[f] = -7;
			fx_vx[f] = sine[(i >> 2) & 63] >> 3;
			f = fx_new(FX_SPARK, 30 + i, 30 + (rnd() >> 2));
		}
		if (dog_mode[ZY] == ON_GROUND && !pad_keys[0]) { face(ZY, SH); if ((now & 63) == 32) dog_hop[ZY] = 19; }
		if (state_t > 330) { state = EVENING; state_t = 0; want_step = 63; arch_col = 0; }
	} else if (state == EVENING) {
		in_x = in_y = 0;
		in_a = in_jump = in_bark = 0;
		in_slow = 1;
		/* To bed in front of his friend, nose to nose */
		i = dog_px[SH] > 96 ? dog_px[SH] - 68 : dog_px[SH] + 68;
		f = toys_got != toys_day && state_t > 30 && state_t < 500 && (u16)(dog_px[ZY] - i + 2) > 4;
		if (f && dog_py[ZY] == GROUND) in_x = dog_px[ZY] < i ? 1 : -1;
		move(ZY);
		in_x = 0;
		move(SH);
		if (sky_step > 40 && arch_col < 36) {
			i = arch_col < 32 ? MAP2 + arch_col : MAP2 + 0x400 - 32 + arch_col;
			send(i, ADDR(bg2_cols) + (arch_col << 6), COLUMNS | bg2_cols_bank, 64);
			arch_col++;
		}
		if (sky_step == 63 && arch_col == 36 && state_t > 70 && !f && dog_py[ZY] == GROUND && dog_py[SH] == GROUND) {
			if (toys_got == toys_day) day_new();
			else { state = NIGHT; state_t = 0; face(ZY, SH); face(SH, ZY); sleep_all(); hud_clear(); }
		}
	}
	sky_run();
	sun_run();
	sound_run();
}

void load(void) {
	u16 i;
	setScreenOff();
	dmaCopyVram((u8 *)&obj_tiles, 128 * 16, OBJ_TILES_BYTES);
	dmaCopyVram((u8 *)&bg1_tiles, 0x2000, BG1_TILES_BYTES);
	dmaCopyVram((u8 *)&bg2_tiles, 0x3000, BG2_TILES_BYTES);
	dmaCopyVram((u8 *)&bg3_tiles, 0x5000, BG3_TILES_BYTES);
	dmaCopyVram((u8 *)&bg1_map, MAP1, BG1_MAP_BYTES);
	dmaCopyVram((u8 *)&credit_tiles, CREDIT_AT, CREDIT_TILES_BYTES);
	dmaCopyVram((u8 *)&credit_map, MAP1 + (CREDIT_ROW << 5), CREDIT_MAP_BYTES);
	dmaCopyVram((u8 *)&bg2_map, MAP2, BG2_MAP_BYTES);
	dmaCopyVram((u8 *)&bg3_map, MAP3, BG3_MAP_BYTES);
	*(vuint8 *)0x2101 = 0;                 /* sprites of 8 and 16, names at 0 */
	*(vuint8 *)0x2105 = 1;                 /* mode 1 */
	*(vuint8 *)0x2107 = (MAP1 >> 8) | 1;   /* 64 x 32 */
	*(vuint8 *)0x2108 = (MAP2 >> 8) | 1;
	*(vuint8 *)0x2109 = MAP3 >> 8;
	*(vuint8 *)0x210b = 0x32;
	*(vuint8 *)0x210c = 0x05;
	for (i = 0x210e; i < 0x2114; i += 2) { *(vuint8 *)i = 0xff; *(vuint8 *)i = 0xff; }      /* row 0 on line 1 */
	*(vuint8 *)0x212c = 0x17;              /* the three layers and the sprites */
	*(vuint8 *)0x212d = 0;
	sound_load();
	lines_init();
}

int main(void) {
	load();
	nmi_len = nmi_ready = 0;
	ms_o = 0;
	ms_last = 512;
	cam = nmi_cam = nmi_back = 16;
	sky_step = want_step = 63;
	nmi_palette = 63 * 512;
	nmi_sky = ADDR(skies) + 63 * SKY_BYTES;
	seed = 0x2B57;
	score = 0;
	best_read();
	letters_gone = 0;
	friend_plays = 0;
	dog_new(ZY, 112, 0);
	dog_new(SH, 184, 1);
	dog_px[ZY] = 112; dog_px[SH] = 184;
	dog_py[ZY] = dog_py[SH] = GROUND;
	sleep_all();
	dog_sleep[ZY] = dog_sleep[SH] = 100;
	dog_sent[ZY] = dog_sent[SH] = 0xffff;
	state = TITLE;
	sun_w = 216;
	sun_h = 28;
	nmi_bright = 0;
	nmiSet(fetch_nmi);
	WaitForVBlank();
	busy = 0;
	lag_frame_counter = 0;                 /* the load, with the screen off, is no late frame */
	while (1) {
		step();
		dog_frame[ZY] = pose(ZY);
		dog_frame[SH] = pose(SH);
		dog_send(ZY);
		dog_send(SH);
		draw_all();
		ms_end();
		if (nmi_bright < 15 && (now & 1)) nmi_bright++;
		nmi_ready = 1;
		if (busy_now > busy) busy = busy_now;
		WaitForVBlank();
	}
	return 0;
}
