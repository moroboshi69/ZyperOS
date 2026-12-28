/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PKRUMBLE_H
#define ZYPEROS_PKRUMBLE_H

/* The motor, run for an app (src/zyrun.h, "The motor"). An app in its box
 * cannot write the pad, so it cannot run the motor; it writes what it
 * wishes into a pipe, and portkeys, which is beside every app and outside
 * its box, reads the pipe and runs the motor the way it buzzes it for the
 * volume's top (tools/portkeys.c, motor_run).
 *
 * A wish is a stranger's, so what becomes of it is decided here, by rules
 * an app has no part in. No file, no clock and no motor of its own: the
 * times are portkeys's, milliseconds that only go forward, so
 * tools/portkeys-flow-check.c holds every rule on a clock moved by hand,
 * beside the loop that reads the pipe.
 *
 *   What is read   records of ZYRUN_RUMBLE_RECORD bytes: the mark, a
 *                  strength 0 to 100, a length up to ZYRUN_RUMBLE_MS_MOST.
 *                  A record that breaks any of those is dropped, and so is
 *                  a whole read that is not a whole number of records. Of
 *                  the records of one read the last good one is the wish:
 *                  a new wish takes the place of the one before it.
 *   How often      the pipe is read once in PK_RUMBLE_READ_MS at the most,
 *                  20 times a second, and not looked at in between, so an
 *                  app that writes without end costs portkeys nothing and
 *                  finds the pipe full. So the motor changes 20 times a
 *                  second at the most, and a stop is at most that late.
 *   How strong     the wish's strength times the player's level (MENU >
 *                  Sound > Rumble, read by portkeys from the settings, not
 *                  from anything the app says): Off runs nothing and stops
 *                  what runs; a level above Off never makes a wish above
 *                  nothing into nothing.
 *   How long       a run spends a budget, a millisecond for each one the
 *                  motor is on, whatever its strength; the budget holds
 *                  PK_RUMBLE_FULL_MS and comes back a millisecond for each
 *                  one the motor rests. A wish is cut to what is left, and
 *                  with under PK_RUMBLE_LEAST_MS left it is dropped. So
 *                  the motor runs 10 s in a row at the most, and after
 *                  that half of the time at the most: no app runs it
 *                  without end.
 *   When it stops  at the end of its length; at a wish of 0; at a wish
 *                  while the level is Off; and when portkeys says so
 *                  (pk_rumble_halt): the app stopped for the in-game menu
 *                  or the lock, the app's end of the pipe closed (it
 *                  ended, however), portkeys ending. A wish read before a
 *                  halt is forgotten with it. */

#include <stdbool.h>
#include <stddef.h>

#define PK_RUMBLE_READ_MS  50
#define PK_RUMBLE_FULL_MS  10000
#define PK_RUMBLE_LEAST_MS 20

typedef struct {
	bool wish;             /* one read and not acted on yet */
	int  wish_pct, wish_ms;
	long read_next;        /* the pipe is not read before this */
	bool on;               /* the motor was told to run */
	long on_until;         /* when its run ends */
	long budget;           /* milliseconds it may still run */
	long at;               /* when the budget was last counted */
	unsigned long took, dropped, runs;   /* for the log */
} pk_rumble;

enum { PK_RUMBLE_KEEP, PK_RUMBLE_RUN, PK_RUMBLE_STOP };

/* What the motor is to be told: nothing, to run `ms` at `pct` of its full
 * strength (the player's level already in it), or to stop */
typedef struct {
	int what;
	int pct, ms;
} pk_rumble_act;

void pk_rumble_init(pk_rumble *r, long now);

/* Whether the pipe is to be read at `now`: not inside PK_RUMBLE_READ_MS of
 * the last read that found anything */
bool pk_rumble_reads(const pk_rumble *r, long now);

/* What one read of the pipe gave, `n` bytes (none is no read) */
void pk_rumble_read(pk_rumble *r, const unsigned char *buf, size_t n, long now);

/* Whether a wish waits for pk_rumble_step, which then needs the level */
bool pk_rumble_wishes(const pk_rumble *r);

/* The rules above at `now`, with the player's level in percent (0 is Off) */
pk_rumble_act pk_rumble_step(pk_rumble *r, long now, int level_pct);

/* Stopped from outside. True when the motor was running, and is to be told
 * to stop. */
bool pk_rumble_halt(pk_rumble *r, long now);

/* Milliseconds until pk_rumble_step has something to do with no new read (a
 * run's end, the pipe's next read), -1 for none */
int pk_rumble_wait(const pk_rumble *r, long now);

/* ---- An app's LEDs ----
 *
 * An app with the lights permission writes signs into a pipe of its own
 * (src/zyrun.h, ZYRUN_LIGHTS_*). Its reader hands the system's LED program
 * one line for a sign, the launcher's own "done" or "cheer", and no more
 * than one in PK_LIGHTS_GAP_MS: an app cannot make the LEDs flicker, and
 * cannot hold them. Of several signs read at once the last one counts.
 * What is no sign is dropped. */
#define PK_LIGHTS_GAP_MS 1000

typedef struct {
	long next;                    /* no sign goes on before this */
	bool any;                     /* one has gone on */
	unsigned long took, dropped;  /* for the log */
} pk_lights;

void pk_lights_init(pk_lights *l);
/* The line for what `n` bytes of the pipe say, or NULL for none */
const char *pk_lights_read(pk_lights *l, const unsigned char *buf, size_t n, long now);

#endif
