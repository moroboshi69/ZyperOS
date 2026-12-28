/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_RECSYS_H
#define ZYPEROS_RECSYS_H

/* Which systems' games can be recorded on this handheld (DESIGN.md 11.61).
 *
 * A recording costs the handheld a second program that works as hard as the
 * game does, so it is on for a system only where a game of it, or of one that
 * draws as much, was measured to lose nothing by it: each list says which
 * were. The list is the handheld's own, `rec_systems` in its
 * src/device/<id>_profile.c; a handheld with none has no recording, and there
 * the screenshot's hold is its press.
 *
 * What nobody has measured on a handheld (`rec_measured` in its profile) is in
 * the test versions, whose logs say how it goes, and by itself in no release:
 * a version with no suffix has there neither the list nor the whole screen's
 * recording.
 *
 * Pure but for the flag below, so tools/recsys-check.c holds it. */
#include <stdbool.h>

/* A file that turns every system on, on any handheld, a GPU core's too, so
 * one can be measured before it is on a list:
 *     touch /tmp/zyperos_record_all
 * read as a game starts; a restart of the handheld takes it away. */
#define RECSYS_ALL_FLAG "/tmp/zyperos_record_all"

typedef enum {
	RECSYS_NONE,    /* this handheld has no recording */
	RECSYS_OFF,     /* it has, and not for this system */
	RECSYS_ON,
	RECSYS_ALL      /* on by the flag: a GPU core's games too */
} recsys;

recsys recsys_of(const char *tag);

/* Whether this handheld's own list has a system at all: recording is a thing
 * it does. The flag above does not count for it. */
bool recsys_any(void);

/* Whether the whole screen's recording (src/sysrec.h) may be offered here */
bool recsys_screen(void);

/* The version this is, for the check; the launcher's own is its build's */
void recsys_version(const char *version);

#endif
