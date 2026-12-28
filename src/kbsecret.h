/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_KBSECRET_H
#define ZYPEROS_KBSECRET_H

/* A secret field on the on-screen keyboard (DESIGN.md 11.5): a password, a
 * key, a token. Each character is a dot but the one typed last, which shows
 * for DS_MS_SECRET_PEEK or until the text or the cursor changes, as a phone
 * has it: on a d-pad the letter just typed is the one to look at. What was in
 * the field before is dots alone, and so is every letter a delete or a step
 * of the cursor comes to. SELECT shows it all and hides it again, and every
 * field opens hidden.
 *
 * No SDL here: tools/kbsecret-check.c holds it through src/keyboard.c. */

#include <stdbool.h>

#include "design.h"
#include "ds/layout.h"

typedef struct {
	bool on;          /* the field is a secret */
	bool shown;       /* SELECT: all of it, in clear */
	bool peeks;       /* buf[peek] shows, since `at` */
	int peek;
	unsigned at;
	bool armed;       /* SELECT is down, alone since it went down */
} kb_secret;

static inline void kbsecret_open(kb_secret *s, bool on)
{
	*s = (kb_secret){ .on = on };
}

/* A character typed: it is buf[i] now */
static inline void kbsecret_typed(kb_secret *s, int i, unsigned now)
{
	s->peeks = true;
	s->peek = i;
	s->at = now;
}

/* A delete, or a step of the cursor */
static inline void kbsecret_moved(kb_secret *s) { s->peeks = false; }

static inline bool kbsecret_hidden(const kb_secret *s) { return s->on && !s->shown; }

/* The character that shows among the dots at `now`, -1 for none */
static inline int kbsecret_peek(const kb_secret *s, unsigned now)
{
	return kbsecret_hidden(s) && s->peeks && now - s->at < DS_MS_SECRET_PEEK ? s->peek : -1;
}

/* SELECT, at each poll: true as it shows or hides the text. As it is let go,
 * and only when it was alone: SELECT begins the hotkeys, and a screenshot's
 * must not open the field it is taken of. */
static inline bool kbsecret_select(kb_secret *s, bool pressed, bool down, bool others)
{
	if (!s->on) return false;
	if (pressed) s->armed = true;
	if (others) s->armed = false;
	if (!s->armed || down) return false;
	s->armed = false;
	s->shown = !s->shown;
	s->peeks = false;
	return true;
}

/* Where character `i` begins, from the text's left: a dot and its gap for
 * each before it, and for the one that shows its own width and the gap */
static inline int kbsecret_x(int i, int peek, int peek_w)
{
	int x = i * (DS_SECRET_DOT + DS_SECRET_GAP);

	return peek >= 0 && i > peek ? x + peek_w - DS_SECRET_DOT : x;
}

#endif
