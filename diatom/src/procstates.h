/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* Vendored from ZyperOS src/procstates.h, which is where it is changed: the
 * launcher shows the rows for a Java game's states where Diatom can take
 * them. Copy it back here whole; tools/check-copies.py compares. */
#ifndef ZYPEROS_PROCSTATES_H
#define ZYPEROS_PROCSTATES_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

/* Whether this handheld can save a game that is a process of its own, a
 * Java phone game's (diatom/src/procstate.h): it has CRIU, and a kernel with
 * process number spaces and checkpoints (/proc/PID/timers comes with
 * CONFIG_CHECKPOINT_RESTORE). A handheld whose image is made without CRIU
 * has none of those states. One answer for the two that ask:
 * Diatom, before it takes such a state, and the launcher (src/controls.c,
 * ctl_has_states), for the rows and hotkeys it shows. */

/* The program: package/zyperos-criu's, or another one a test names */
static inline const char *procstates_criu(void)
{
	const char *p = getenv("DIATOM_CRIU");

	return p && p[0] ? p : "/usr/sbin/criu";
}

/* The library that lets a saved game's clocks go on after a restart where the
 * kernel cannot (diatom/src/procclock.h), or another one a test names */
static inline const char *procstates_clock(void)
{
	const char *p = getenv("DIATOM_CLOCK");

	return p && p[0] ? p : "/usr/lib/zyperos/oneclock.so";
}

/* The kernel with /proc at `proc` has time namespaces: CRIU keeps the clocks */
static inline bool procstates_time_at(const char *proc)
{
	char ns[512];

	snprintf(ns, sizeof ns, "%s/self/ns/time", proc);
	return !access(ns, F_OK);
}

/* With CRIU at `criu`, /proc at `proc` and the clock library at `clock`,
 * which only a kernel with no time namespaces needs: without either, a game
 * loaded after a restart would stand still for as long as the handheld had
 * been on, so it has no states */
static inline bool procstates_at(const char *criu, const char *proc, const char *clock)
{
	char ns[512], timers[512];

	snprintf(ns, sizeof ns, "%s/self/ns/pid", proc);
	snprintf(timers, sizeof timers, "%s/self/timers", proc);
	return !access(criu, X_OK) && !access(ns, F_OK) && !access(timers, F_OK) &&
	       (procstates_time_at(proc) || !access(clock, F_OK));
}

static inline bool procstates_here(void)
{
	return procstates_at(procstates_criu(), "/proc", procstates_clock());
}

#endif
