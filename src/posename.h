/* SPDX-License-Identifier: GPL-3.0-only */
/* The names and codes a pose shows (tools/i18n-shots.py's pages, drawn with
 * nothing behind them), from one place.
 *
 * What has a name from outside is a person's: a network, a computer, another
 * handheld, a headset, an account, an address, a password. A pose gives its
 * made-up one through here, and as it is. make check-private-pictures sets
 * ZYPEROS_POSE_WORD, and each then starts with that word; ZYPEROS_POSE_CODE
 * takes the place of each code of four digits. So the check looks for one word
 * and one code, whatever a pose calls its things and however many come, and it
 * needs no list of them. make check-private finds a pose that writes a name
 * past this. */
#ifndef ZYPEROS_POSENAME_H
#define ZYPEROS_POSENAME_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Good for a frame: a pose has fewer names than are kept */
static inline const char *pose_name(const char *name)
{
	static char kept[32][160];
	static int at;
	const char *word = getenv("ZYPEROS_POSE_WORD");

	if (!word || !word[0] || !name || !name[0]) return name;
	at = (at + 1) % 32;
	snprintf(kept[at], sizeof kept[at], "%s %s", word, name);
	return kept[at];
}

static inline const char *pose_code(const char *code)
{
	const char *other = getenv("ZYPEROS_POSE_CODE");

	return other && other[0] ? other : code;
}

/* The Board's ticket for logs that were sent, which goes into a link: the word
 * over its first letters, so the link is as long, and nothing in it but letters
 * and digits */
static inline const char *pose_ticket(const char *ticket)
{
	static char kept[16];
	const char *word = getenv("ZYPEROS_POSE_WORD");

	if (!word || !word[0] || strlen(word) >= strlen(ticket)) return ticket;
	snprintf(kept, sizeof kept, "%s%s", word, ticket + strlen(word));
	return kept;
}

#endif
