/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_R36MAX_MEASURES_H
#define ZYPEROS_R36MAX_MEASURES_H

/* The R36Max's measures, in millimetres from the body's middle (x right,
 * z up; a depth from the middle of its thickness, the front negative): the
 * one place its drawing (r36max_model.c) and its art (src/tourdevice.c,
 * SLAB_R36MAX) read them from.
 *
 * FIRST DRAFT: no unit has been measured, and nothing was read off a photo at
 * a known scale. The body is the maker's box sheet (83 x 153 x 35 mm); the
 * lit screen is the 4.0 in square panel's 71.8 mm a side by its diagonal, as
 * on the R36S Plus and the R36 Ultra; the keys' places follow the published
 * layout: the d-pad and the diamond of A B X Y at the top of the front, the
 * speaker's grille (a football pitch on the shell) between them, the round
 * FN button printed like a soccer ball in the middle under it, heart-shaped
 * SELECT and START under that with the status LED between them, the two
 * sticks in the lower corners, POWER and RESET on the left edge and the
 * volume on the right, four triggers on the back above two grips.
 *
 * Every number here is a GUESS until a volunteer with calipers and straight
 * photos of a unit replaces it (docs/devices/r36max.md, "What to ask a
 * tester"). Each block says what it rests on. */

/* ---- The body: the maker's box sheet, 83 x 153 x 35 mm ----------------- */
#define R36MX_BODY_W     83.0f
#define R36MX_BODY_H    153.0f
#define R36MX_THIN       15.0f      /* GUESSED: the thin front part, of the 35 */
#define R36MX_DEPTH      35.0f      /* the back grips' depth, from the sheet */

/* ---- The glass: GUESSED about the 4.0 in panel's 71.8 mm --------------- */
#define R36MX_SCREEN     71.8f
#define R36MX_GLASS_W    76.0f
#define R36MX_GLASS_H    76.0f
#define R36MX_GLASS_Z    33.5f      /* its top edge 5.0 under the body's top */

/* ---- The face: GUESSED places, around the published layout ------------ */
/* The d-pad left and A B X Y right in a diamond (A right, B bottom, X top,
 * Y left), their caps the R36S's size */
#define R36MX_DPAD_X    -24.5f
#define R36MX_DPAD_Z    -24.0f
#define R36MX_A_X        31.5f
#define R36MX_A_Z       -20.5f
#define R36MX_B_X        23.5f
#define R36MX_B_Z       -28.5f
#define R36MX_X_X        23.5f
#define R36MX_X_Z       -12.5f
#define R36MX_Y_X        15.5f
#define R36MX_Y_Z       -20.5f
#define R36MX_KEY_R       3.6f
/* The FN button printed like a soccer ball: in the middle, its ball larger
 * than the R36S's FN */
#define R36MX_FN_Z      -36.0f
#define R36MX_FN_R       5.0f
/* SELECT and START, heart-shaped on the shell (round in the drawing), either
 * side under FN; the status LED between them */
#define R36MX_SEL_X       7.3f
#define R36MX_SEL_Z     -47.0f
#define R36MX_LED_Z     -47.0f
/* The sticks in the lower corners; their sizes as the R36S Plus's */
#define R36MX_STICK_X    24.5f
#define R36MX_STICK_Z   -57.0f
#define R36MX_STICK_WELL 11.0f
#define R36MX_STICK_CAP   7.5f
#define R36MX_STICK_RING  2.4f
/* The speaker's grille between the d-pad and A B X Y: the R36S's slot rows
 * for now, a sketch of the pitch on the shell */
#define R36MX_GRILLE_Z  -21.0f
#define R36MX_GRILLE_DX   5.6f
#define R36MX_GRILLE_DZ   3.4f
#define R36MX_SLOT_LONG   5.9f
#define R36MX_SLOT_SHORT  2.4f
#define R36MX_SLOT_H      1.4f

/* ---- The sides: GUESSED ------------------------------------------------- */
/* Left: POWER a pill, RESET a hole under it; right: the volume rocker, VOL+
 * towards the top. Each side key this wide across the side, its middle this
 * far behind the front */
#define R36MX_POWER_Z    44.0f
#define R36MX_POWER_R     3.4f
#define R36MX_RESET_Z    33.0f
#define R36MX_RESET_R     1.6f
#define R36MX_VOL_Z      38.0f
#define R36MX_VOL_R       4.5f
#define R36MX_SIDE_W      3.3f
#define R36MX_SIDE_IN     7.0f

/* ---- The back: GUESSED -------------------------------------------------- */
/* The two grips drawn as one back, as the R36 Ultra X draws its two; the
 * ledge where it starts and the shoulders' tops; L1 and R1 outside, L2 and
 * R2 inside, as the R36S Plus has them */
#define R36MX_LEDGE_Z    -6.0f
#define R36MX_SHOULDER_Z 16.0f
#define R36MX_L1_X       31.0f
#define R36MX_L1_R        8.0f
#define R36MX_L2_X       13.5f
#define R36MX_L2_R        7.5f
#define R36MX_CORNER_TOP  3.0f
#define R36MX_CORNER_BOT  6.5f
#define R36MX_KEY_OUT     3.0f
#define R36MX_KEY_LOW     5.4f

#endif
