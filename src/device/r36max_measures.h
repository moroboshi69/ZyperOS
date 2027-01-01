/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_R36MAX_MEASURES_H
#define ZYPEROS_R36MAX_MEASURES_H

/* The R36Max's measures, in millimetres from the body's middle (x right,
 * z up; a depth from the middle of its thickness, the front negative; one
 * "behind the face" from the front): the one place its drawing
 * (r36max_model.c) and its art (src/tourdevice.c, SLAB_R36MAX) read them
 * from.
 *
 * All of them come from public photos and shop pictures: all six sides, a
 * straight front and a unit in the hand. The front is good to about 1 mm
 * sideways and 2 mm up and down, the sides and the back to about 1 mm. What
 * is left a GUESS is marked so, and no unit has been measured with calipers:
 * an owner with calipers replaces a number here and says so beside it. */
#define R36MX_BODY_W     83.0f
#define R36MX_BODY_H    149.0f      /* the straight pictures', not the box's 153 */
#define R36MX_CORNER_BOT 10.0f
#define R36MX_CORNER_TOP  1.0f
#define R36MX_THIN       14.0f      /* the thin part over the shoulders, of the 32 */
#define R36MX_DEPTH      32.0f      /* the back grips' depth, from the six sides */

/* ---- The glass (front picture) ------------------------------------------ */
#define R36MX_GLASS_W    79.0f
#define R36MX_GLASS_H    79.0f
#define R36MX_GLASS_Z    32.4f
#define R36MX_SCREEN     71.8f      /* the 4.0 in square panel by its diagonal */

/* ---- The face (front picture, except where marked) ---------------------- */
/* The d-pad left and A B X Y right in a diamond (A right, B bottom, X top,
 * Y left): square caps with round corners */
#define R36MX_DPAD_X    -26.5f
#define R36MX_DPAD_Z    -27.2f
#define R36MX_A_X        34.9f
#define R36MX_A_Z       -27.2f
#define R36MX_B_X        26.9f
#define R36MX_B_Z       -35.2f
#define R36MX_X_X        26.9f
#define R36MX_X_Z       -19.0f
#define R36MX_Y_X        18.9f
#define R36MX_Y_Z       -27.2f
#define R36MX_KEY_R       3.6f      /* half a cap with its opening */
#define R36MX_CAP_ROUND   2.0f      /* a cap's corners */
/* The FN button, a football */
#define R36MX_FN_Z      -36.0f
#define R36MX_FN_R        4.5f
/* SELECT and START, hearts under FN; the status LED between them */
#define R36MX_SEL_X       7.3f
#define R36MX_SEL_Z     -44.2f
#define R36MX_LED_Z     -43.6f
/* The sticks in the lower corners: the round well in the face, the cap */
#define R36MX_STICK_X    26.7f
#define R36MX_STICK_Z   -53.7f
#define R36MX_STICK_WELL 11.0f
#define R36MX_STICK_CAP   7.5f
/* The speaker between the d-pad and A B X Y, a football pitch: half its
 * width and half its height */
#define R36MX_GRILLE_Z  -21.0f
#define R36MX_PITCH_W    10.1f
#define R36MX_PITCH_H     6.1f

/* ---- The sides ---------------------------------------------------------- */
/* Left: POWER, and RESET, a shorter key under it; right: the two volume
 * keys end to end in one opening, VOL+ towards the top. Half their lengths;
 * each this wide across the side with its opening, its middle this far
 * behind the face, its corners this round */
#define R36MX_POWER_Z    35.9f
#define R36MX_POWER_R     4.2f
#define R36MX_RESET_Z    24.7f
#define R36MX_RESET_R     3.0f
#define R36MX_VOL_Z      29.9f
#define R36MX_VOL_R       4.5f
#define R36MX_SIDE_W      4.3f
#define R36MX_SIDE_IN     7.8f
#define R36MX_SIDE_ROUND  0.9f
/* A card slot near half the height of each side: its middle, left and
 * right, its depth behind the face, its length */
#define R36MX_CARD_L_Z    1.1f
#define R36MX_CARD_R_Z    0.5f
#define R36MX_CARD_IN     6.1f
#define R36MX_CARD_L     11.0f

/* ---- The bottom edge ---------------------------------------------------- */
/* A USB-C port either side of the headphones' jack, then a dot and two
 * short slots on each side: { x, behind the face, along the edge, across
 * it, the ring round it } */
#define R36MX_HOLES { \
	{ -10.9f, 5.6f, 8.8f, 3.1f, 0.4f }, { 10.9f, 5.6f, 8.8f, 3.1f, 0.4f }, \
	{ 0.0f, 6.1f, 3.8f, 3.8f, 0.8f }, \
	{ -18.4f, 6.1f, 1.1f, 1.1f, 0.0f }, { 18.4f, 6.1f, 1.1f, 1.1f, 0.0f }, \
	{ -22.0f, 6.1f, 4.2f, 1.1f, 0.0f }, { 22.0f, 6.1f, 4.2f, 1.1f, 0.0f }, \
	{ -27.4f, 6.1f, 4.2f, 1.1f, 0.0f }, { 27.4f, 6.1f, 4.2f, 1.1f, 0.0f } }

/* ---- The back ----------------------------------------------------------- */
/* The label's place on the thin part */
#define R36MX_LABEL_W    64.0f
#define R36MX_LABEL_H    24.8f
#define R36MX_LABEL_Z    54.6f
/* The two grips from their lip down, as deep as the crest is at each
 * height, half the hollow between them: { z, behind the face, x } */
#define R36MX_GRIP_ROWS { \
	{ -10.5f, 31.8f, 5.7f }, { -14.0f, 30.4f, 6.5f }, { -18.0f, 28.7f, 7.3f }, { -22.0f, 27.0f, 7.9f }, \
	{ -26.0f, 25.5f, 8.2f }, { -30.0f, 24.6f, 8.4f }, { -34.5f, 24.7f, 8.3f }, { -39.0f, 25.8f, 8.2f }, \
	{ -44.0f, 27.7f, 7.9f }, { -49.0f, 29.7f, 7.6f }, { -54.0f, 31.2f, 7.4f }, { -58.5f, 31.6f, 7.4f }, \
	{ -62.5f, 30.9f, 7.6f }, { -66.0f, 29.7f, 8.0f }, { -69.0f, 28.0f, 8.7f }, { -71.5f, 24.4f, 9.4f }, \
	{ -73.3f, 20.2f, 10.1f }, { -74.5f, 16.0f, 10.5f } }
/* Their upper edge, from the body's side round under the shoulders to the
 * hollow: { x, behind the face, z }. The body's side, the crest's two sides
 * and the hollow are its points R36MX_GRIP_RAIL */
#define R36MX_GRIP_RIM { \
	{ 41.5f, 14.0f, 16.0f }, { 41.5f, 15.0f, 8.0f }, { 41.5f, 17.0f, 0.0f }, { 41.0f, 20.5f, -5.0f }, \
	{ 40.0f, 25.2f, -7.6f }, { 37.0f, 30.0f, -9.0f }, { 33.0f, 32.2f, -9.6f }, { 27.0f, 32.5f, -9.4f }, \
	{ 21.0f, 32.5f, -8.6f }, { 15.0f, 32.0f, -6.8f }, { 10.0f, 30.0f, -3.9f }, { 6.0f, 24.0f, 0.0f }, \
	{ 3.5f, 20.4f, 3.7f } }
#define R36MX_GRIP_RAIL  { 0, 5, 10, 12 }
#define R36MX_GRIP_FLOOR 20.4f      /* the hollow's depth behind the face */
#define R36MX_GRIP_CREST 36.5f      /* the crest's outer side, its x */
#define R36MX_GRIP_SLOPE  4.5f      /* GUESS: from the hollow up to the crest */

/* The shoulders, four curved levers over the grips' edge, L1 and R1 outside,
 * L2 and R2 inside and higher: their middles, their half widths and their
 * tops */
#define R36MX_L1_X       31.8f
#define R36MX_L1_R        6.8f
#define R36MX_L1_Z       12.6f
#define R36MX_L2_X       13.5f
#define R36MX_L2_R        6.6f
#define R36MX_L2_Z       15.5f
/* Each from its side: { behind the face, its back and its underside under
 * its top }, its whole width down to row _SIDE, round from there to the lip;
 * and how much lower a millimetre towards the body's side is */
#define R36MX_L1_ROWS { \
	{ 15.0f, 0.0f, 4.0f }, { 16.5f, 0.5f, 6.5f }, { 18.5f, 2.6f, 10.1f }, { 19.3f, 4.9f, 11.6f }, \
	{ 20.5f, 7.6f, 13.4f }, { 22.0f, 10.1f, 15.2f }, { 24.0f, 12.3f, 17.1f }, { 26.0f, 13.4f, 18.4f }, \
	{ 28.0f, 13.9f, 19.0f }, { 31.0f, 13.9f, 19.5f } }
#define R36MX_L1_SIDE     6
#define R36MX_L1_FALL     0.185f
#define R36MX_L2_ROWS { \
	{ 15.0f, 0.0f, 4.0f }, { 17.0f, 0.7f, 6.5f }, { 20.1f, 4.1f, 11.6f }, { 20.9f, 5.9f, 12.6f }, \
	{ 22.0f, 8.1f, 14.1f }, { 23.7f, 10.2f, 16.0f }, { 26.3f, 12.1f, 18.2f }, { 28.0f, 12.9f, 18.8f }, \
	{ 29.9f, 13.3f, 19.2f } }
#define R36MX_L2_SIDE     5
#define R36MX_L2_FALL     0.085f

#endif
