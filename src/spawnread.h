/* SPDX-License-Identifier: GPL-3.0-only */
/* spawn_capture (src/spawn.h) with nothing waited on: a program started, and
 * what it says taken a frame at a time. For a question a screen asks again and
 * again while it draws (Bluetooth's list, src/btlook.h). */
#ifndef ZYPEROS_SPAWNREAD_H
#define ZYPEROS_SPAWNREAD_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
	long     pid;            /* 0: none */
	int      fd;
	size_t   used;
	unsigned until;          /* its deadline, by the monotonic clock's ms */
	bool     killed;
	char     out[8192];      /* NUL-terminated; what is past it is dropped */
} spawn_read;

/* Start argv[0] with argv, its stdout and stderr to be read, killed when it is
 * still going `timeout_s` seconds on. Never a shell. Its stdin is /dev/null
 * and nothing else of this process's is open in it. False when it could not be
 * started. `r` holds none before (zeroed, or one that ended). */
bool spawn_read_begin(spawn_read *r, char *const argv[], int timeout_s);

/* Take what it said by now. False while it runs; true once it has ended and is
 * reaped, `status` its exit status, -1 when a signal ended it and -2 when its
 * deadline did. Never waits. */
bool spawn_read_ended(spawn_read *r, int *status);

/* Give it up: killed, and to be asked with spawn_read_ended until that says
 * true. Nothing when there is none. */
void spawn_read_stop(spawn_read *r);


/* Whether the process `pid` is there and at work: not one that has ended and
 * waits to be reaped. For one started with spawn_detached, whose number the
 * caller has. */
bool spawn_alive(long pid);

#endif
