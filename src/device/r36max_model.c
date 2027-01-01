/* SPDX-License-Identifier: GPL-3.0-only */
/* The R36Max's 3D drawing as data (src/device/td_model.h), in millimetres:
 * its measures are r36max_measures.h's, each with what it rests on, and a
 * first draft with no unit measured.
 *
 * The face, top to bottom: the 4.0 in 720x720 glass from the top edge; the
 * d-pad on the left and A B X Y on the right in a diamond (A right, B
 * bottom, X top, Y left), the speaker's grille between them; the round FN
 * button printed like a soccer ball in the middle; SELECT and START under
 * it either side, heart-shaped on the shell and drawn round here; the two
 * sticks in the lower corners, which are no keys of the launcher's (art
 * only). The left side: POWER, a pill, and the reset hole under it (art
 * only); the right side: the volume rocker, VOL+ towards the top. The body
 * is a thin part and, behind it from a ledge, one grip (its two back grips
 * drawn as one, as the R36 Ultra X's are), carrying the four tall shoulders,
 * L1 and L2 outside left, R2 and R1 outside right. Drawn by src/tourdevice.c's
 * slab art (SLAB_R36MAX). No SDL. */
#include "td_model.h"
#include "r36max_measures.h"

/* The front at half the grip's depth before the middle; a side key
 * R36MX_SIDE_IN behind it */
#define SIDE_X  (-R36MX_DEPTH / 2.0f + R36MX_SIDE_IN)

static const td_part r36max_parts[] = {
	/* The d-pad's half span 10.75, A B X Y and SELECT and START 7.2 across;
	 * FN's ball larger; the sticks' caps the GUESSED block's */
	{ TD_DPAD,   TD_FACE_FRONT, R36MX_DPAD_X, R36MX_DPAD_Z, 10.75f },
	{ TD_A,      TD_FACE_FRONT, R36MX_A_X, R36MX_A_Z, R36MX_KEY_R },
	{ TD_B,      TD_FACE_FRONT, R36MX_B_X, R36MX_B_Z, R36MX_KEY_R },
	{ TD_X,      TD_FACE_FRONT, R36MX_X_X, R36MX_X_Z, R36MX_KEY_R },
	{ TD_Y,      TD_FACE_FRONT, R36MX_Y_X, R36MX_Y_Z, R36MX_KEY_R },
	{ TD_MENU,   TD_FACE_FRONT, 0.0f, R36MX_FN_Z, R36MX_FN_R },
	{ TD_SELECT, TD_FACE_FRONT, -R36MX_SEL_X, R36MX_SEL_Z, R36MX_KEY_R },
	{ TD_START,  TD_FACE_FRONT, R36MX_SEL_X, R36MX_SEL_Z, R36MX_KEY_R },
	/* Pressed as L3 and R3 (and the left one moving as the d-pad) */
	{ TD_L3,     TD_FACE_FRONT, -R36MX_STICK_X, R36MX_STICK_Z, R36MX_STICK_CAP },
	{ TD_R3,     TD_FACE_FRONT, R36MX_STICK_X, R36MX_STICK_Z, R36MX_STICK_CAP },
	/* POWER on the left side; the volume rocker on the right, its two
	 * halves meeting at its middle */
	{ TD_POWER,  TD_FACE_LEFT,  SIDE_X, R36MX_POWER_Z, R36MX_POWER_R },
	{ TD_VOLUP,  TD_FACE_RIGHT, SIDE_X, R36MX_VOL_Z + R36MX_VOL_R, R36MX_VOL_R },
	{ TD_VOLDN,  TD_FACE_RIGHT, SIDE_X, R36MX_VOL_Z - R36MX_VOL_R, R36MX_VOL_R },
	/* Tall paddles on the back ledge, standing up to their tops: their
	 * half widths, L1 and R1 near the body's edges */
	{ TD_L1,     TD_FACE_LEDGE, -R36MX_L1_X, R36MX_SHOULDER_Z, R36MX_L1_R },
	{ TD_L2,     TD_FACE_LEDGE, -R36MX_L2_X, R36MX_SHOULDER_Z, R36MX_L2_R },
	{ TD_R2,     TD_FACE_LEDGE, R36MX_L2_X, R36MX_SHOULDER_Z, R36MX_L2_R },
	{ TD_R1,     TD_FACE_LEDGE, R36MX_L1_X, R36MX_SHOULDER_Z, R36MX_L1_R },
};

/* Drawn flat: in the R36S's colors (a light body, black keys) for now, with
 * its marks: A B X Y's letters on their caps, FN printed over its ball,
 * SELECT and START under theirs, the two sticks */
static const td_flat_key r36max_flat_keys[] = {
	{ .key = TD_X, .label = "X", .hint = TD_HINT_ABOVE },
	{ .key = TD_Y, .label = "Y", .hint = TD_HINT_LEFT },
	{ .key = TD_A, .label = "A", .hint = TD_HINT_RIGHT },
	{ .key = TD_B, .label = "B", .hint = TD_HINT_BELOW },
	{ .key = TD_MENU, .hint = TD_HINT_RIGHT },
	{ .key = TD_SELECT, .under = "SELECT", .hint = TD_HINT_LEFT },
	{ .key = TD_START, .under = "START", .hint = TD_HINT_RIGHT },
	{ .key = TD_L1, .label = "L1", .hint = TD_HINT_ON },
	{ .key = TD_L2, .label = "L2", .hint = TD_HINT_ON },
	{ .key = TD_R2, .label = "R2", .hint = TD_HINT_ON },
	{ .key = TD_R1, .label = "R1", .hint = TD_HINT_ON },
	{ .key = TD_VOLUP, .label = "+", .hint = TD_HINT_LEFT },
	{ .key = TD_VOLDN, .label = "-", .hint = TD_HINT_LEFT },
	{ .key = TD_POWER, .hint = TD_HINT_RIGHT },
};
/* FN's word over its ball, as the R36S's; POWER's and VOL's beside the
 * body, turned */
static const td_flat_label r36max_flat_labels[] = {
	{ "FN", 0.0f, R36MX_FN_Z + R36MX_FN_R + 2.6f, false },
	{ "POWER", -(R36MX_BODY_W / 2.0f + 3.6f), R36MX_POWER_Z, true },
	{ "VOL", R36MX_BODY_W / 2.0f + 3.6f, R36MX_VOL_Z, true },
};
static const td_flat_stick r36max_flat_sticks[] = {
	{ -R36MX_STICK_X, R36MX_STICK_Z, R36MX_STICK_WELL, R36MX_STICK_CAP },
	{ R36MX_STICK_X, R36MX_STICK_Z, R36MX_STICK_WELL, R36MX_STICK_CAP },
};
static const td_flat r36max_flat = {
	.corner = 6.0f,
	.margin_x = 6.0f, .margin_top = 4.0f, .margin_bottom = 2.5f,
	.glass = { 0, R36MX_GLASS_Z, R36MX_GLASS_W, R36MX_GLASS_H }, .glass_r = 2.0f,
	.screen = { 0, R36MX_GLASS_Z, R36MX_SCREEN, R36MX_SCREEN },
	.dpad_arm = 3.75f,
	.side_out = 0.8f, .side_w = R36MX_SIDE_W, .shoulder_rise = 0.65f, .shoulder_h = 3.6f,
	.body_hi = 0xF4F4F1, .body = 0xE5E5E1, .body_lo = 0xD0D0CB, .recess_c = 0xC6C6C1,
	.cap = 0x2A2B2E, .cap_down = 0x141517, .marking = 0x6A6D72, .glass_c = 0x0A0B0D, .light_off = 0xC6C6C1,
	.keys = r36max_flat_keys, .n_keys = (int)(sizeof r36max_flat_keys / sizeof r36max_flat_keys[0]),
	.labels = r36max_flat_labels, .n_labels = (int)(sizeof r36max_flat_labels / sizeof r36max_flat_labels[0]),
	.sticks = r36max_flat_sticks, .n_sticks = (int)(sizeof r36max_flat_sticks / sizeof r36max_flat_sticks[0]),
};

const td_model td_model_r36max = {
	.name = "R36Max",
	.art = TD_ART_R36MAX,
	.body_w = R36MX_BODY_W,
	.body_h = R36MX_BODY_H,
	/* FN, SELECT and START are the middle; Y, at 15.5, is the right's */
	.lean_centre = 12.0f,
	.parts = r36max_parts,
	.n_parts = (int)(sizeof r36max_parts / sizeof r36max_parts[0]),
	/* The R36S's views, smaller for its 149 mm against the R36S's 119, so
	 * it is as tall in the tutorial's column as the Pixel 2 */
	.front = { 10.0f, 1.93f, 0.0f },
	.right = { 52.0f, 2.12f, 0.0f },
	.left = { -52.0f, 2.12f, 0.0f },
	.both = { 10.0f, 1.93f, 0.0f },
	.top = { 10.0f, 1.93f, 0.0f },
	.back = { 160.0f, 1.80f, 20.0f },
	.tab = { 10.0f, 1.71f, 0.0f },
	/* The R36S Plus's boxes, checked once by the maintainer with
	 * --handheld-box on the first draft's numbers (nothing left them);
	 * the numbers have moved since, so fit them again when you can
	 * (--device r36max --handheld-box tour and tab; docs/porting.md,
	 * step 5) */
	.keep_tour = { 10, 88, 250, 348 },
	.keep_tab = { 111, 148, 224, 299 },
	.flat = &r36max_flat,
};
