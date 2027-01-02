/* SPDX-License-Identifier: MPL-2.0 */
/* Guest players: the game's frames out, and the guests'
 * buttons in.
 *
 * A second player joins from a browser, and ZyperNet serves the page.
 * The two cross as memory, one file mapped by both (gameshare.h has the layout
 * and why): Diatom writes each frame into it and reads the guests' ports
 * from it. Off for every game until the launcher sends SETGUEST on=1 while
 * it runs, and off again, the file gone, when the game ends, however it ends.
 *
 * The launcher says what the system gives a guest, from its system table:
 * the RetroPad buttons it has (buttons=, the NES's 0x01FD when not said) and
 * how many play at once (players=, 2 when not said). The guests are ports 1
 * to players-1, and each reads only those buttons, so a guest never presses
 * one the game's own pad has not got, nor one of Diatom's hotkeys.
 *
 * Nothing here waits on ZyperNet, because the Pixel must not drop a frame for a
 * guest: a frame is a copy into a slot, and the pads are words read once a
 * frame, with no syscall and no lock. ZyperNet bumps its beat at least every 100
 * ms while it runs. A beat that stands still for 500 ms is a server that died or
 * hung, and every guest's last buttons are let go rather than held down for
 * ever. */
#ifndef DIATOM_GUEST_H
#define DIATOM_GUEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../../src/zypernet/gameshare.h"

/* On: the file made new, sized and mapped, the session's ID (ZN_SHARE_ID
 * characters, which the launcher makes up for each start) and the system's
 * buttons and players in its header (as asked, by gameshare.h's zn_share_buttons and zn_share_players: 0 for
 * "not said"), its magic and version written last. An on with the same ID
 * keeps what it has, one with another takes its place. Off: its magic
 * cleared, unmapped and removed; nothing else is read. True when it is now as
 * asked; false only for an on that failed, which it logs. */
bool guest_set(bool on, const char *id, uint32_t buttons, long players);
bool guest_on(void);
/* The session it is on for, "" while off */
const char *guest_id(void);
/* Set before enabling the share. A GPU core uses the port's game-only
 * capture thread as the sole picture producer. */
void guest_hardware(bool active);
/* The signed X and Y words sampled with guest_pads (zero for a stale pad). */
uint32_t guest_stick(unsigned k);

/* While on, what the header says: the system's buttons and how many play */
uint32_t guest_buttons(void);
unsigned guest_players(void);

/* From the core's video callback, after Diatom's own copy: the frame into
 * the next slot as XRGB8888, fmt in libretro's numbering (0 0RGB1555,
 * 1 XRGB8888, 2 RGB565). Nothing while off, for a dupe (NULL) or for a frame
 * the GPU drew. */
void guest_frame(const void *data, unsigned w, unsigned h, size_t pitch, int fmt);

/* The game's sound into the share's ring, for a guest who asks for it:
 * `frames` of stereo as the core gave them, at the rate said with
 * guest_sound_rate (once a game, the core's own). Only what the speaker gets:
 * nothing while the game runs fast or the sound warms up. A copy, never a
 * wait; nothing while no guest is on. */
void guest_sound_rate(unsigned rate);
void guest_sound(const int16_t *stereo, size_t frames);

/* Every guest's RetroPad bits, pads[k] port k+1's, each within the system's
 * buttons. 0 for a port no guest may play (players-1 and up), and every one
 * 0 while off, before ZyperNet's first beat, and once its beat has stood still
 * for 500 ms. */
void guest_pads(unsigned now_ms, uint32_t pads[ZN_SHARE_GUESTS]);

/* For a game that ends without Diatom's own end: a crash (a signal handler
 * may call it) or a core's exit(). The magic cleared and the file removed,
 * nothing else; the mapping goes with the process. */
void guest_abandon(void);

#endif /* DIATOM_GUEST_H */
