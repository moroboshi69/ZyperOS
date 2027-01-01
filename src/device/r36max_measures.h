/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_R36MAX_MEASURES_H
#define ZYPEROS_R36MAX_MEASURES_H

/* The R36Max's measures, in millimetres from the body's middle (x right,
 * z up; a depth from the middle of its thickness, the front negative): the
 * one place its drawing (r36max_model.c) and its art (src/tourdevice.c,
 * SLAB_R36MAX) read them from.
 *
 * Most places were checked against photos and shop pictures by the
 * maintainer (all six sides, a straight front, a unit in the hand) on
 * 2027-01-01: the body's height and corners, the glass, the d-pad, A B X Y,
 * FN, SELECT and START, the light, the sticks, the side keys and the back's
 * depth, ledge and shoulders. The front is good to about 1 mm sideways and
 * 2 mm up and down. What is left a GUESS is marked so, and no unit has been
 * measured with calipers: the thin part, the ball's size, the sticks' sizes,
 * the grille's rows and the shoulders' horizontal places. */
#define R36MX_BODY_W     83.0f
#define R36MX_BODY_H    149.0f      /* the straight pictures', not the box's 153 */
#define R36MX_CORNER_BOT 10.0f
#define R36MX_CORNER_TOP  1.0f
#define R36MX_THIN       15.0f      /* GUESSED: the thin front part, of the 32 */
#define R36MX_DEPTH      32.0f      /* the back grips' depth, from the six sides */

/* ---- The glass (front picture) ------------------------------------------ */
#define R36MX_GLASS_W    79.0f
#define R36MX_GLASS_H    79.0f
#define R36MX_GLASS_Z    32.4f
#define R36MX_SCREEN     71.8f      /* the 4.0 in square panel by its diagonal */

/* ---- The face (front picture, except where marked) ---------------------- */
/* The d-pad left and A B X Y right in a diamond (A right, B bottom, X top,
 * Y left) */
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
#define R36MX_KEY_R       3.6f      /* A B X Y's caps, the R36S's size */
/* The FN button printed like a soccer ball: its place from the front
 * picture, its radius GUESSED (larger than the R36S's FN) */
#define R36MX_FN_Z      -36.0f
#define R36MX_FN_R       5.0f
/* SELECT and START (hearts on the shell, round in the drawing), under FN;
 * the status LED between them */
#define R36MX_SEL_X       7.3f      /* GUESSED */
#define R36MX_SEL_Z     -44.2f
#define R36MX_LED_Z     -43.6f
/* The sticks in the lower corners; their sizes GUESSED, the R36S Plus's */
#define R36MX_STICK_X    26.7f
#define R36MX_STICK_Z   -53.7f
#define R36MX_STICK_WELL 11.0f
#define R36MX_STICK_CAP   7.5f
#define R36MX_STICK_RING  2.4f
/* The speaker's grille between the d-pad and A B X Y: the R36S's slot rows
 * for now, a GUESS sketching the shell's football pitch */
#define R36MX_GRILLE_Z  -23.0f
#define R36MX_GRILLE_DX   5.6f
#define R36MX_GRILLE_DZ   3.4f
#define R36MX_SLOT_LONG   5.9f
#define R36MX_SLOT_SHORT  2.4f
#define R36MX_SLOT_H      1.4f

/* ---- The sides (six sides, one picture; nothing measured) --------------- */
/* Left: POWER a pill, RESET a small key under it; right: the volume rocker,
 * VOL+ towards the top. Each side key this wide across the side (GUESSED),
 * its middle this far behind the front (GUESSED) */
#define R36MX_POWER_Z    35.9f
#define R36MX_POWER_R     3.4f      /* GUESSED */
#define R36MX_RESET_Z    24.7f
#define R36MX_RESET_R     2.1f
#define R36MX_VOL_Z      29.9f
#define R36MX_VOL_R       4.5f      /* GUESSED */
#define R36MX_SIDE_W      3.3f
#define R36MX_SIDE_IN     7.0f

/* ---- The back (six sides, one picture; nothing measured) ---------------- */
/* The two grips drawn as one back (the model has both), as deep as the
 * picture; the ledge where it starts and the shoulders' tops; L1 and R1
 * outside, L2 and R2 inside; their places across GUESSED, their widths the
 * picture's. KEY_LOW is the shoulders' bottom as a height (their low end on
 * the back), the same as the ledge */
#define R36MX_LEDGE_Z    -6.0f
#define R36MX_SHOULDER_Z 14.0f
#define R36MX_KEY_LOW    -6.0f
#define R36MX_L1_X       31.0f
#define R36MX_L1_R        6.8f
#define R36MX_L2_X       13.5f
#define R36MX_L2_R        6.6f
#define R36MX_KEY_OUT     0.0f      /* flush with the back */

#endif
