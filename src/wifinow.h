/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_WIFINOW_H
#define ZYPEROS_WIFINOW_H

/* Wi-Fi as it is now, for what draws each frame: nothing here waits.
 *
 * THE TURN. /etc/init.d/wpa_supplicant turns Wi-Fi on and off, whoever asks:
 * launch.sh at boot, the Wi-Fi page, File Transfer, Sync. It holds a lock
 * while it works, with what it does in it and at its end what came of it, so
 * there is one answer for all of them. A turn is over when the script has
 * ended, by itself or killed. The launcher sets it no time: each step of the
 * script that can hang has a bound there, and one that hangs ends the script
 * as a failure. A system
 * from before it wrote that has an empty file: then a script at work reads as
 * a start, and this launcher's own turns end with their process.
 *
 * THE LOOK. What the supplicant says (the network, the address, the signal)
 * by wpa_cli, started here and read when it has answered. */

#include <stdbool.h>

#include "i18n_ids.h"
#include "wifi.h"

typedef enum {
	WIFI_TURN_OFF, WIFI_TURN_UP, WIFI_TURN_ON, WIFI_TURN_DOWN,
	WIFI_TURN_FAILED     /* until wifi_turn_told */
} wifi_turn_state;

/* `why`, may be NULL: a failure's line, for T(). Two small files in memory
 * read: a few times a second, not each frame. wifi_turn (wifi.h) turns it. */
wifi_turn_state wifi_turn_now(str_id *why);
/* Whether Wi-Fi is on, or will be once the turn under way has ended: what a
 * page asks before it offers to turn it on, and what a hotspot gives back */
bool wifi_to_be_on(void);
/* A supplicant is there to ask, by its socket: one stat */
bool wifi_running(void);
/* A turn that is not the script alone: `argv`, a program that ends with Wi-Fi
 * `on`, or leaves it off (the hotspot's end, src/hotend.h). A turn of this
 * launcher's from its start to its end, as a press on the switch is. The one
 * that is under way (wifi_turn_pid) is waited for by the program. It outlives
 * this launcher, and the next one finds it at work, or what was asked for
 * meanwhile still to begin. False when it could not be started. */
bool wifi_turn_job(char *const argv[], bool on);
/* The process of this launcher's own turn, 0 with none under way */
long wifi_turn_pid(void);
/* Until this launcher's own turns have ended, for what waits anyhow (wifi_up,
 * wifi_down): two at once would undo one another */
void wifi_turn_wait(void);
/* The script's path, for a turn that runs it itself; wpa_cli's and its
 * socket's, for another question to the supplicant */
const char *wifi_script(void);
const char *wifi_cli(void);
const char *wifi_sock(void);
/* The failure was shown: it is told once, by a later launcher too */
void wifi_turn_told(void);

typedef struct {
	wifi_state state;
	char       ssid[WIFI_SSID_MAX], ip[64];
	char       signal[512];  /* wpa_cli's signal_poll while connected; "" none */
	unsigned   count;        /* one more for each answer; 0: none yet */
} wifi_held;

/* The last answer, and the next asked for when it is two seconds old. Off at
 * once when no supplicant runs, Connecting before the first answer. To draw:
 * what it says can be from before a game, or a drop of a moment ago. */
const wifi_held *wifi_look(void);
/* To act on: an answer to a question asked at `asked` (wifi_now_ms) or later,
 * asked for at once. NULL while it is on its way; call again. */
const wifi_held *wifi_look_since(unsigned asked);
/* Whether Wi-Fi is on its way to a network, for a start that waits for it
 * (Sync's): by an answer to a question asked at `asked` or later, `known`
 * false until there is one. Joining is on its way; so is a drop that
 * `rejoining` says the supplicant comes back from (1, 0 for no, -1 while the
 * answer is on its way), and so is a turn on, a hotspot's end giving Wi-Fi
 * back too: both looked at only when it is not connected and no `other` way
 * out is there. */
bool wifi_coming(unsigned asked, bool other, int (*rejoining)(void), bool *known);
/* Whether a join under way is still waited for: WIFI_JOIN_WAIT_MS from the
 * first look that saw it. An access point can refuse the
 * handheld, have another security than the one saved, or give no address, and
 * the supplicant tries for ever. `since` starts at 0. Pure. */
bool wifi_join_waits(unsigned *since, bool joining, unsigned now_ms);
/* The look's clock, which runs while asleep too */
unsigned wifi_now_ms(void);
/* Each loop's: what runs here tended with nobody looking. The question on its
 * way ended at its bound and reaped, a scan's too, and a turn asked for while
 * another ran begun. Asks nothing. */
void wifi_look_tend(void);
/* An answer somebody waited for (wifi_status), asked at `asked`, so the held
 * one is not older */
void wifi_heard(unsigned asked, wifi_state state, const char *ssid, const char *ip);

/* For the check: the script, its lock, the supplicant's socket and wpa_cli;
 * and all that is remembered forgotten, as a new launcher has it. And the
 * clock put on by `ms` */
void wifi_now_paths(const char *script, const char *lock, const char *sock, const char *wpa_cli);
void wifi_now_later(unsigned ms);

#endif
