/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_HINT_H
#define ZYPERNET_HINT_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* A supported core is a route, not evidence about this game. Only a
 * recognized game, an unambiguous player count or an actual core event
 * makes a notice eligible. The message never claims a peer has joined. */
enum { MP_HINT_MS = 4000 };
typedef struct {
	bool armed, known, visible, last_hint;
	unsigned overlays;
	uint32_t shown;
} mp_hint;

static inline unsigned mp_player_count(const char **p)
{
	unsigned n = 0;
	if (**p == '0') return 0;
	while (**p >= '0' && **p <= '9') {
		n = n * 10 + (unsigned)(**p - '0');
		(*p)++;
		if (n > 16) return 0;
	}
	while (**p == ' ') (*p)++;
	return n;
}

/* ScreenScraper and imported gamelist.xml player fields. A plain
 * number is a maximum. A range must admit two players. */
static inline bool mp_two_players(const char *p)
{
	if (!p) return false;
	while (*p == ' ') p++;
	unsigned n = mp_player_count(&p);
	if (!n) return false;
	if (!*p) return n >= 2;
	if (n > 2) return false;
	if (*p == '+') return n == 2 && !p[1];
	if (*p == '-') p++;
	else if (!strncmp(p, "–", 3)) p += 3;
	else return false;
	while (*p == ' ') p++;
	return mp_player_count(&p) >= 2 && !*p;
}

static inline bool mp_hint_due(mp_hint *h, bool running, bool signal, bool playing_together, bool busy)
{
	if (!h->armed || !running) return false;
	/* Decide on the first visible game tick. A later request teaches
	 * the next launch, never interrupts play in progress. An existing
	 * notice may delay delivery but cannot extend this decision. */
	h->known |= signal;
	if (playing_together || !h->known) { h->armed = false; return false; }
	if (busy) return false;
	h->armed = false;
	return true;
}

/* Diatom has a single overlay. One ordered acknowledgement follows
 * each submission, including clears and failures. A superseded hint
 * must not take focus even if its successful reply arrives late. */
static inline void mp_hint_submit(mp_hint *h, bool is_hint)
{
	h->overlays++;
	h->last_hint = is_hint;
	h->visible = false;
}

static inline bool mp_hint_ack(mp_hint *h, bool ok, uint32_t now)
{
	if (!h->overlays || --h->overlays || !h->last_hint || !ok) return false;
	h->visible = true;
	h->shown = now;
	return true;
}

static inline bool mp_hint_take_focus(mp_hint *h, uint32_t now)
{
	bool focus = h->visible && now - h->shown < MP_HINT_MS;
	h->visible = false;
	return focus;
}

#endif
