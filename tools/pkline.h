/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PKLINE_H
#define ZYPEROS_PKLINE_H

/* What an app says to portkeys: one pipe for every app (src/zyrun.h, "The
 * motor"), written by the app and by nobody else, read here. Two words go
 * over it, each a record of ZYRUN_RUMBLE_RECORD bytes:
 *
 *   the motor's wish   tools/pkrumble.h. Taken ONLY from an app that was
 *                      allowed the motor, which launch.sh tells portkeys
 *                      when it starts it. Without that word, or with a word
 *                      that is not clear, the answer is no: the record is
 *                      read and dropped, and the motor stays still. The
 *                      name the app's library looks for (ZY_RUMBLE) is not
 *                      the gate: an app can write the pipe without it.
 *   the pause is taken ZYRUN_PAUSED_MARK and three zero bytes. Before the
 *                      app is stopped for the in-game menu it is told, and
 *                      portkeys waits for this word, PK_PAUSE_MS at the
 *                      most. An app that does not say it (an older
 *                      library, a busy app, a pipe it closed) is stopped
 *                      after that time, as before there was the word.
 *
 * What an app can gain by it is to be stopped earlier, and nothing else:
 *   - Before the pause is sent the pipe is emptied, so a word written
 *     earlier is not taken for this pause's. The emptying is bounded:
 *     PK_LINE_DRAIN_READS reads of PK_LINE_READ bytes, however much the app
 *     wrote and however fast it writes on.
 *   - The wait reads the same bounded pieces and ends at the word or at
 *     PK_PAUSE_MS, whichever is first. Half a record, a record with other
 *     bytes, anything else: not the word.
 *
 * No file and no clock of its own: tools/pkline-check.c holds every rule
 * on bytes and times given by hand. */

#include "pkrumble.h"

#include <stdbool.h>
#include <stddef.h>

#define PK_LINE_READ        256   /* the bytes of one read: 64 records */
#define PK_LINE_DRAIN_READS 4     /* reads that empty the pipe before a pause, at the most */
#define PK_PAUSE_MS         100   /* how long an app has to say that the pause is taken */
#define PK_LINE_REOPEN_MS   1000  /* after an app closed its end, the pipe is not asked again before this */

/* Whether launch.sh's word says that this app was allowed the motor:
 * exactly "motor". NULL, "", or anything else is no. */
bool pk_line_motor_word(const char *word);

/* The motor's part of one read, handed to its reader for an app that was
 * allowed the motor, and dropped for any other */
void pk_line_motor(pk_rumble *r, bool allowed, const unsigned char *buf, size_t n, long now);

/* The app closed its end of the pipe, and portkeys opened it anew: it is
 * not asked again for PK_LINE_REOPEN_MS. So an app that opens and closes
 * it without end costs one reopening a second, and no pass of the loop
 * between; an app that is quiet costs nothing, as the loop does not wake
 * for a pipe nobody writes. */
void pk_line_closed(pk_rumble *r, long now);

/* Whether one read holds the word "the pause is taken": a whole number of
 * records, one of them the mark and three zero bytes */
bool pk_line_paused(const unsigned char *buf, size_t n);

/* While the pipe is emptied before a pause: after `reads` reads, the last
 * of which gave `got` bytes (0 or less: nothing more, or closed), whether
 * to read once more */
bool pk_line_drain_more(int reads, long got);

/* The wait for the word */
typedef struct {
	long t0;
	bool done;
} pk_pause;

void pk_pause_begin(pk_pause *p, long now);
/* One read while waiting: true once the word came */
bool pk_pause_read(pk_pause *p, const unsigned char *buf, size_t n);
/* Milliseconds still to wait at `now`: 0 once the word came or the time is over */
int pk_pause_left(const pk_pause *p, long now);

#endif
