/* SPDX-License-Identifier: GPL-3.0-only */
/* A port's zip put into Roms/Ports installs by itself.
 *
 * The Ports shelf lists scripts, so a zip beside them was nothing to it. Now,
 * after each reading of the shelves (a start, a File Transfer or Flash Drive
 * that ended, Refresh Library) with a zip there, res/portmaster/pm-drop.py
 * starts on its own and gives each to PortMaster's installer, which shows no
 * screen. It outlives the launcher, as pm-install.py does: a game played
 * meanwhile does not stop it. It says what happened in PZ_LINES, and the
 * launcher says that in toasts, the ones of a run a game was played over as
 * the home is back.
 *
 * While it runs PortMaster does not start, nor does the port being installed,
 * and Auto Off waits (pm_installing). What the launcher does with it is
 * src/portzip_run.h's; nothing here touches a file, so `make check` holds the
 * words (tools/portzip-check.c). */
#ifndef ZYPEROS_PORTZIP_H
#define ZYPEROS_PORTZIP_H

#include <stdbool.h>
#include <stddef.h>

#include "toastart.h"

#define PZ_INSTALLER "portmaster/pm-drop.py"
/* In PM_STATUS_DIR (src/pminstall.h): held while it runs, what happened, and
 * the last line said here. pm-drop.py has the first two names too */
#define PZ_LOCK  "zip-lock"
#define PZ_LINES "zips"
#define PZ_SEEN  "zip-seen"
/* pm-drop.py's note of an install not finished, beside the ports */
#define PZ_NOTE  ".zyperos-port-install"
#define PZ_MAX   16

typedef enum { PZ_INSTALLING, PZ_INSTALLED, PZ_NO_ROOM, PZ_NOT_PORT, PZ_THERE, PZ_NEED_PM } pz_kind;

typedef struct {
	long               n;
	pz_kind            kind;
	unsigned long long bytes;     /* PZ_NO_ROOM: what it needs */
	char               name[128]; /* the port, or PZ_NOT_PORT's zip */
} pz_line;

/* The lines of `text` after number `seen`, oldest first, at most PZ_MAX, less
 * an "installing" whose end is there too. `last` is the newest number, `seen`
 * with no line newer. */
int pz_parse(const char *text, long seen, pz_line out[PZ_MAX], long *last);
/* What its toast says, whole. `size` is l->bytes as the launcher writes one
 * (sys_menu_bytes) */
void pz_text(const pz_line *l, const char *size, char *out, size_t n);
toast_tone pz_tone(pz_kind k);

#endif
