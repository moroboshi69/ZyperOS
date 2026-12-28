/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_APPDOC_H
#define ZYPEROS_APPDOC_H

/* What an app says about itself, for the Controls pages of the in-game menu
 * over it: its manifest's name and its `control` lines (src/zypack.h), as
 * the pages take a port's own words (src/portdoc.h's port_doc, the README's
 * rows). The menu's process runs outside the app's box and has no pack
 * mounted, so launch.sh's run_app has zyapp copy the manifest out before
 * each start (APP_MENU_DIR, src/portmenu.h).
 *
 * A button is said as the handheld's pages say it: its printed name in
 * capitals, the d-pad's directions in the language that is on (the page's
 * own words), a stick by its English name. What it does is the maker's own
 * words. No SDL and no T(): tools/zyapp-check.c holds it. */

#include "portdoc.h"
#include "zypack.h"

#include <stdbool.h>

/* The manifest's name and controls into `out`, the rows in the file's order */
void app_doc_from(const zypack_manifest *m, port_doc *out);

/* The same from `dir`/zyper.manifest, for the app `id`. False, `out` the id
 * as its title and no row, when the file is not there, does not read, or is
 * another app's. */
bool app_doc_read(const char *dir, const char *id, port_doc *out);

#endif
