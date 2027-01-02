/* SPDX-License-Identifier: GPL-3.0-only */
/* Who may play from a browser. One rule for every system: on the Wi-Fi
 * network that the handheld has joined, anyone could open the page, so a
 * guest proves itself first. On the handheld's own hotspot and on the USB
 * cable, the password and the cable are the proof, and there is no door.
 *
 * Two secrets open it:
 *
 *   - the key, 128 bits, is in the code on the handheld's screen, after the
 *     address's "#", which no browser puts into a request. No guess can
 *     find it, so a wrong one counts for nothing;
 *   - the PIN, four digits, is for a person who types the address. DOOR_MAX
 *     wrong ones in all, from anybody, close it. A machine can take many
 *     addresses, so a count by address would give it more guesses. It has
 *     DOOR_MAX in 10,000, and the key still opens the door. A right one is
 *     answered with the key, and the page keeps that (web.c): a friend who
 *     plays comes back after somebody else closed the PIN, and a page of the
 *     game before takes no try from the next one.
 *
 * A session that stops and starts again in one game keeps both, and the
 * count, so a page that dropped comes back by itself and a guesser gets no
 * new tries. The launcher holds the line that says them (door_line) for so
 * long, in memory only. A PIN that is closed by then is made new.
 *
 * No socket and no clock here, so tools/zypernet/door-check.c can be several
 * browsers at once. */
#ifndef ZYPERNET_DOOR_H
#define ZYPERNET_DOOR_H

#include <stdbool.h>
#include <stddef.h>

enum { DOOR_PIN = 4, DOOR_KEY = 32, DOOR_MAX = 5, DOOR_LINE = DOOR_KEY + DOOR_PIN + 4 };

typedef enum {
	DOOR_IN,        /* the key or the PIN: it plays */
	DOOR_WRONG,     /* neither; `left` more PINs are taken */
	DOOR_CLOSED,    /* a PIN, and no more of them are taken */
} door_says;

/* A new key and a new PIN. False when the system has no random bytes. */
bool door_new(void);
/* The ones of the session before, as door_line said them. False for a line
 * that is none, and for no random bytes for the PIN it has to replace. */
bool door_again(const char *line);
/* No door: the handheld's own hotspot, and the cable */
void door_open(void);
/* No guest may come in any more, as before the first of these calls: the
 * secrets go, and every newcomer is told that the game is full. */
void door_shut(void);

typedef enum { DOOR_SHUT, DOOR_OPEN, DOOR_ASKS } door_state;
door_state door_now(void);

/* What a guest said, n bytes, and the wrong PINs so far */
door_says door_knock(const char *said, size_t n, int *left);
int door_wrong(void);

/* The key for a link that needs one of its own (direct.h): the door's, or a
 * new one where there is no door. False when there are no random bytes. */
bool door_key(char out[DOOR_KEY + 1]);

/* "KEY PIN WRONG", for the launcher alone, never for a log */
void door_line(char out[DOOR_LINE]);

#endif
