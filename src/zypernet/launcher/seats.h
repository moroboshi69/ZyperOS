/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_SEATS_H
#define ZYPERNET_SEATS_H

/* Who plays player 2 in the game that runs: nobody, the handheld's own buttons
 * (Take Turns), a controller on its USB port, or a friend's browser
 * (browser.h). The game's second port has one owner at a time. Which of them a
 * game can have, by its system and its core, is here too, in one table for
 * the menus and for Diatom.
 *
 * No SDL and no system calls of its own: every action goes through
 * zn_seat_calls, which device.c fills with the real ones and
 * tools/zypernet/seats-check.c with fakes that write down the order they were
 * asked in. */

#include <stdbool.h>
#include <stddef.h>

/* ---- what a game can have ------------------------------------------------
 *
 * A browser, by the core that runs the game, with the RetroPad buttons a guest
 * gets (libretro's bit ids, within ZN_SHARE_PAD_CEILING, or the separate
 * ZN_SHARE_N64 layout) and how many play at once, the handheld's own player
 * included. Diatom takes both from SETGUEST and ZyperNet from the share, and
 * the page builds its pad from the buttons, so a system is added here: a row
 * for each core of its shelf in config/systems.cfg (make check-zypernet-seats
 * names one left out), and its pad's layout on the page (res/web/play/pad.js)
 * if its buttons are neither the NES's nor a Super Nintendo's.
 * The NES's: B SELECT START and the d-pad and A (0x01FD), two players. The
 * Super Nintendo's: those and Y, X, L and R (0x0FFF), two players. */
typedef struct {
	const char *core;
	unsigned    buttons;
	int         players;
} zn_seats;

/* The row for `core`, NULL when no browser can join a game on it */
const zn_seats *zn_seats_of(const char *core);
/* The same for a match of its own, which a linked core or a second controller
 * can play where the running game cannot: ordinary mGBA and Gambatte games
 * still have just one controller. */
const zn_seats *zn_match_seats(const char *tag, const char *core);
/* Offered for a game on `core` on a device that takes guests (`device`:
 * plat_guests) */
bool zn_browser_offered(const char *core, bool device);

/* Take Turns: player 2 on the handheld's own buttons, for a game played in
 * turns on one handheld. Diatom answers port 1 as port 0 (SETSAME, diatom.h's
 * diatom_input_set_same), so both controllers are the same pad *(my picks in
 * the Take Turns lab, 2026-12-10: both at once, on the Player 2 row, no
 * hotkey, a pop-up at each change, this play only, the phone wins, a list of
 * systems)*. It needs no radio, so every handheld has it, on a game of a system
 * in the list (seats.c's SAME_SYSTEMS): a system whose console had a second
 * controller, each one tried. By the system, not the core: Genesis Plus GX runs
 * the Game Gear too, which had one. A system's core may say nothing of its
 * ports before a game loads, so the list is data, not a count read from the
 * core. Offered for a game of the system tagged `tag` (its shelf's own system,
 * on Favorites too). */
bool zn_same_offered(const char *tag);
bool zn_usb_offered(const char *tag);

/* ---- who has it ---------------------------------------------------------- */

/* As the in-game menu's Multiplayer row and its page say it. A browser has it
 * while it is on, waiting or connected. */
typedef enum { ZN_SEAT_OFF, ZN_SEAT_SAME, ZN_SEAT_USB, ZN_SEAT_BROWSER } zn_seat;

/* How a browser's session is (browser.h) */
typedef enum { ZN_BROWSER_OFF, ZN_BROWSER_WAITING, ZN_BROWSER_CONNECTED, ZN_BROWSER_FAILED } zn_browser_state;
/* What a notice over the game says: a player joined or left, or the second
 * player was ended by something else (ZyperNet, the hotspot or the network
 * went away) */
typedef enum { ZN_JOINED, ZN_LEFT, ZN_STOPPED } zn_news;

typedef struct {
	/* One protocol line to Diatom, as plat_resident_line sends it */
	bool (*resident)(const char *line);
	/* The next line from Diatom that starts with `prefix`, within `ms`, into
	 * `out`, the ones before it gone: false when none came. With `ms` 0, only
	 * among the lines waiting already. Only asked while the game is paused. */
	bool (*answer)(const char *prefix, char *out, unsigned n, unsigned ms);
	/* The handheld's theme now, into WEBTHEME_FILE (src/webtheme.h) */
	bool (*theme)(void);
	/* The guests of this session's share (gameshare.h): bit k while a browser
	 * plays port k+1; -1 when there is no such share, which Diatom takes away
	 * only as the game ends; and the share's file removed, for a Diatom killed
	 * before it could (SIGKILL: the STOP's last step, or the kernel short of
	 * memory) */
	int  (*guests)(const char *id);
	void (*unshare)(void);
	/* A notice over the game: `player` (2 is the first guest) joined or left,
	 * or ZN_STOPPED (`player` 0) */
	void (*notice)(zn_news what, int player);
	/* The launcher's language now, as --lang takes it ("pt-BR") */
	const char *(*lang)(void);
	/* A pad or a keyboard on the handheld's USB port now: 1, 0 for none,
	 * -1 on a handheld that reads none (plat_usb_pad); NULL where nothing
	 * asks. A look at the plugs, asked twice a second at most. */
	int  (*usb_pad)(void);
	const char *zypernet; /* the program */
	const char *root;     /* the folder it serves play/ and i18n/ from */
} zn_seat_calls;

/* NULL until the launcher has started (device.c) */
extern const zn_seat_calls *zn_calls;

/* Diatom's answer to SETSAME, "SAME\ton=1" or "SAME\ton=0": false for a line
 * that is no SAME answer */
bool zn_same_answer(const char *line, bool *on);

/* Take Turns on or off for this play of the game: SETSAME, its answer read (any
 * SAME answer still waiting read away first). True when it is now as asked. An
 * on is refused while a browser is player 2 (the phone wins), and by a Diatom
 * that does not take it or does not answer in time, which is told off too. Over
 * the paused game only. */
bool zn_same_set(bool on);
/* Off at every start (zn_game_over), and off once a browser takes the seat */
bool zn_same_on(void);

/* The pad on the handheld's USB port as player 2, or player 1 again beside
 * the handheld's own buttons: SETUSB2, by zn_same_set's rules; Diatom gives
 * port 1 to the last of the two asked for, so each one on is the other off.
 * This play only. While it is on, zn_tick says over the game when the pad is
 * pulled out ("Player 2 left") and when one is plugged in again ("Player 2
 * joined"), a browser's own notices; the choice stays. */
bool zn_usb_set(bool on);
bool zn_usb_on(void);
/* The RUN key for a game of the system tagged `tag`, which starts now:
 * "usbpad=2" where src/outpad.h's OUTPAD_PLAYER is 2 and the game's console
 * had a second controller, "" for player 1. The page then says it too
 * (zn_usb_on). OUTPAD_PLAYER is the one place the default is said. */
const char *zn_usb_run_key(const char *tag);

/* Both of them off, for a browser that takes the seat (browser.c) */
void zn_seat_clear(void);
/* The USB controller looked at, and the game over, from zn_tick and
 * zn_game_over (browser.c) */
void zn_seat_tick(unsigned now);
void zn_seat_game_over(void);

zn_seat zn_seat_now(void);

/* Goes up each time player 2 joins: a friend's phone or handheld, also one
 * back after it was said to have left, or a USB controller taken as player 2
 * or plugged in while it is. A link back within the grace is no join. Compare
 * across the page's own input and tick only: a guest already playing never
 * closes a reopened menu. */
unsigned zn_joins(void);
void zn_joined(void);

/* What the pop-up over the game says (popup_say, as the FDS disk's and the
 * Speed's), as the game goes on after the in-game menu, from who played
 * player 2 as it opened (`was`) to now (`now`): nothing when it is the same,
 * or when a browser was started from Off (the notice says it waits, below);
 * the row's words, Multiplayer over its new value, for Take Turns on and for
 * Off; and Take Turns over Off when a browser took player 2 from it */
typedef enum { ZN_SAY_NOTHING, ZN_SAY_ROW, ZN_SAY_SAME_OFF, ZN_SAY_USB_OFF } zn_say_seat;
zn_say_seat zn_seat_said(zn_seat was, zn_seat now);

/* ---- a friend can play ---------------------------------------------------
 *
 * The original Fetch cartridge check still works offline. The
 * Multiplayer menu also uses game metadata and an optional core event
 * (src/zypernet/hint.h). Each ordinary launch has its own suggestion. */
#define ZN_HINT_AT     0x7FC0            /* the cartridge's name in the file... */
#define ZN_HINT_NAME   21                /* ...and its length */

/* Whether a game's file is worth a look into it: by its system's tag and its
 * name, so no other game's start reads a byte more */
bool zn_hint_named(const char *tag, const char *file);
/* ...and whether Multiplayer offers a browser there: on the core the
 * game runs on and on this device (zn_browser_offered), or the pop-up would
 * send the player to a page that cannot do what it said */
bool zn_hint_for(const char *tag, const char *file, const char *core, bool device);
/* ...and what the look found: the cartridge's name, ZN_HINT_NAME bytes */
bool zn_hint_is(const char *name);

#endif
