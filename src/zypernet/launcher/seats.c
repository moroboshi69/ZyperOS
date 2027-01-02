/* SPDX-License-Identifier: GPL-3.0-only */
/* Who plays player 2. See seats.h. */
#include "seats.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "../../outpad.h"
#include "../gameshare.h"
#include "browser.h"

/* The NES, Super Nintendo and N64 on each core of their shelves. */
static const zn_seats SYSTEMS[] = {
	{ "fceumm", 0x01FDu, 2 },
	{ "snes9x2010", 0x0FFFu, 2 },
	{ "snes9x", 0x0FFFu, 2 },
	{ "snes9x_beehive", 0x0FFFu, 2 },
	{ "parallel_n64", ZN_SHARE_N64, 2 },
	{ "mupen64plus_next", ZN_SHARE_N64, 2 },
	{ "arq_n64", ZN_SHARE_N64, 2 },
};

/* The systems that Take Turns is offered on (seats.h), by their tags in
 * config/systems.cfg: every console here whose controller 2 a game in turns
 * reads, as listed in the Take Turns lab (2026-12-10). Not the Nintendo 64 or
 * the Dreamcast yet (each after a test of its own), and none with one
 * controller: the Game Boy, the Game Boy Color and the Game Boy Advance play
 * two players over the Link Cable, and the Game Gear, the Lynx, the Neo Geo
 * Pocket, the WonderSwan, the Virtual Boy and the handhelds after them had
 * one controller each. */
static const char *const SAME_SYSTEMS[] = {
	"A2600", "COLECO", "A5200", "VECTREX", "SG1000", "NES", "MSX2", "A7800", "SMS", "MD",
	"PCE", "NEOGEO", "SFC", "SEGACD", "3DO", "32X", "SATURN", "PS1", "NEOCD", "TIC80",
	"ARCADE", "MAME",
};

bool zn_same_offered(const char *tag)
{
	size_t i;

	for (i = 0; tag && i < sizeof SAME_SYSTEMS / sizeof SAME_SYSTEMS[0]; i++)
		if (!strcmp(tag, SAME_SYSTEMS[i])) return true;
	return false;
}

/* N64 has a separate second controller but no Same Buttons mode. */
bool zn_usb_offered(const char *tag)
{
	return zn_same_offered(tag) || (tag && !strcmp(tag, "N64"));
}

const zn_seats *zn_seats_of(const char *core)
{
	size_t i;

	for (i = 0; core && i < sizeof SYSTEMS / sizeof SYSTEMS[0]; i++)
		if (!strcmp(core, SYSTEMS[i].core)) return &SYSTEMS[i];
	return NULL;
}

const zn_seats *zn_match_seats(const char *tag, const char *core)
{
	static const zn_seats gb = { "mgba_zypernet", 0x01FDu, 2 };
	static const zn_seats gba = { "mgba_zypernet", 0x0DFDu, 2 };

	if (!tag || !core) return NULL;
	if ((!strcmp(tag, "NES") && !strcmp(core, "fceumm")) || (!strcmp(tag, "SFC") && !strcmp(core, "snes9x2010")))
		return zn_seats_of(core);
	if (!strcmp(tag, "N64")) {
		const zn_seats *s = zn_seats_of(core);
		return s && s->buttons == ZN_SHARE_N64 ? s : NULL;
	}
	if (strcmp(core, gb.core)) return NULL;
	return !strcmp(tag, "GB") || !strcmp(tag, "GBC") ? &gb : !strcmp(tag, "GBA") ? &gba : NULL;
}

bool zn_hint_named(const char *tag, const char *file)
{
	const char *slash = file ? strrchr(file, '/') : NULL, *p, *dot;

	if (!tag || !file || strcmp(tag, "SFC")) return false;
	if (slash) file = slash + 1;
	if (!(dot = strrchr(file, '.')) || strcasecmp(dot, ".sfc")) return false;
	for (p = file; p < dot; p++)
		if (!strncasecmp(p, "fetch", 5)) return true;
	return false;
}

bool zn_hint_for(const char *tag, const char *file, const char *core, bool device)
{
	return zn_browser_offered(core, device) && zn_hint_named(tag, file);
}

bool zn_hint_is(const char *name)
{
	return !memcmp(name, "FETCH                ", ZN_HINT_NAME);
}

bool zn_browser_offered(const char *core, bool device)
{
	return device && zn_seats_of(core) != NULL;
}

/* ---- who has it ---------------------------------------------------------- */

/* Diatom answers from its pause in a frame */
#define ANSWER_MS 500
/* Old answers read away before a question, at most: a stop's and a failure's
 * are one each, so this is only a bound on a loop that reads the socket */
#define STALE_MAX 16
#define USB_LOOK_MS 500

const zn_seat_calls *zn_calls;
/* Take Turns, on for this play of the game */
static bool g_same;
/* The pad on the USB port as player 2 for this play; whether one was plugged
 * in at the last look (-1: not looked yet), and when */
static bool g_usb;
static int  g_usb_in = -1;
static unsigned g_usb_at, g_joins;


unsigned zn_joins(void) { return g_joins; }
void zn_joined(void) { g_joins++; }

/* A friend's browser can join, or plays */
static bool browser_has_it(void)
{
	const zn_browser_state st = zn_browser_now();

	return st == ZN_BROWSER_WAITING || st == ZN_BROWSER_CONNECTED;
}

/* Diatom's answer `word` ("SAME", "USB2"), "WORD\ton=1" */
static bool port1_answer(const char *line, const char *word, bool *on)
{
	const size_t w = strlen(word);
	const char *p;

	if (!line || strncmp(line, word, w) || line[w] != '\t') return false;
	for (p = line + w + 1; *p; ) {
		size_t len = strcspn(p, "\t");

		if (len > 3 && !strncmp(p, "on=", 3)) {
			if (on) *on = p[3] == '1';
			return true;
		}
		p += len;
		if (*p) p++;
	}
	return false;
}

bool zn_same_answer(const char *line, bool *on)
{
	return port1_answer(line, "SAME", on);
}

/* Port 1 to one of the handheld's own two, or back (`*is`, `other` the one
 * it takes it from): SET`word`, its answer read */
static bool port1_set(const char *word, const char *what, bool *is, bool *other, bool on)
{
	char ask[32], pre[16], ans[64];
	bool now = false;
	int i;

	if (!zn_calls) return false;
	/* The phone wins: while a friend's phone can join, neither is offered,
	 * and the page and the row say deny */
	if (on && browser_has_it()) return false;
	snprintf(pre, sizeof pre, "%s\t", word);
	/* An answer that nothing read is not this one's: Diatom answers a stop
	 * too, while the game is paused under the menu and nothing reads it */
	for (i = 0; i < STALE_MAX && zn_calls->answer(pre, ans, sizeof ans, 0); i++)
		fprintf(stderr, "multiplayer: an old %s answer read away: %s\n", what, ans);
	snprintf(ask, sizeof ask, "SET%s\ton=%d", word, on);
	if (!zn_calls->resident(ask)) {
		fprintf(stderr, "multiplayer: no game to ask for %s\n", what);
		return false;
	}
	if (!zn_calls->answer(pre, ans, sizeof ans, ANSWER_MS) || !port1_answer(ans, word, &now)) {
		/* No answer in time is no answer: one that comes late would turn
		 * the buttons into player 2's with nothing saying so */
		fprintf(stderr, "multiplayer: the game did not answer %s\n", what);
		if (on) {
			snprintf(ask, sizeof ask, "SET%s\ton=0", word);
			zn_calls->resident(ask);
		}
		*is = false;
		return !on;
	}
	*is = now;
	if (now) *other = false;
	fprintf(stderr, "multiplayer: %s %s\n", what, now ? "on" : "off");
	return now == on;
}

bool zn_same_set(bool on) { return port1_set("SAME", "same buttons", &g_same, &g_usb, on); }
bool zn_same_on(void)     { return g_same; }

/* ---- a USB controller ----------------------------------------------------- */

bool zn_usb_set(bool on)
{
	const bool was = g_usb;
	const bool ok = port1_set("USB2", "the usb pad", &g_usb, &g_same, on);

	/* What is plugged in as it starts is not news; a change after it is */
	g_usb_in = g_usb && zn_calls && zn_calls->usb_pad ? zn_calls->usb_pad() > 0 : -1;
	if (ok && on && !was && g_usb_in > 0) g_joins++;
	return ok;
}

bool zn_usb_on(void) { return g_usb; }

const char *zn_usb_run_key(const char *tag)
{
	g_usb = OUTPAD_PLAYER == 2 && zn_usb_offered(tag);
	g_usb_in = -1;
	return g_usb ? "usbpad=2" : "";
}

/* The pad as player 2 pulled out, or one plugged in again: said over the
 * game as a friend's phone leaving and joining is */
void zn_seat_tick(unsigned now_ms)
{
	int in;

	if (!g_usb || !zn_calls->usb_pad || now_ms - g_usb_at < USB_LOOK_MS) return;
	g_usb_at = now_ms;
	in = zn_calls->usb_pad() > 0;
	if (g_usb_in >= 0 && in != g_usb_in) {
		if (in) g_joins++;
		zn_calls->notice(in ? ZN_JOINED : ZN_LEFT, 2);
	}
	g_usb_in = in;
}

void zn_seat_clear(void)
{
	/* The phone wins: both go before its guest takes port 1, so the guest is
	 * player 2 alone and neither comes back when the phone stops (Diatom turns
	 * them off at SETGUEST on=1 too, the one owner of port 1 kept at both
	 * ends) */
	if (g_same && !zn_same_set(false)) {
		g_same = false;
		fprintf(stderr, "multiplayer: same buttons not said off; the phone's on=1 turns it off\n");
	}
	/* And the pad on the USB port is player 1's again, the same way */
	if (g_usb && !zn_usb_set(false)) g_usb = false;
}

void zn_seat_game_over(void)
{
	/* This play's alone, and Diatom's ends with the game */
	g_same = g_usb = false;
	g_usb_in = -1;
}

zn_seat zn_seat_now(void)
{
	if (browser_has_it()) return ZN_SEAT_BROWSER;
	return g_same ? ZN_SEAT_SAME : g_usb ? ZN_SEAT_USB : ZN_SEAT_OFF;
}

zn_say_seat zn_seat_said(zn_seat was, zn_seat now)
{
	if (was == now) return ZN_SAY_NOTHING;
	if (now == ZN_SEAT_BROWSER)
		return was == ZN_SEAT_SAME ? ZN_SAY_SAME_OFF : was == ZN_SEAT_USB ? ZN_SAY_USB_OFF : ZN_SAY_NOTHING;
	return ZN_SAY_ROW;
}
