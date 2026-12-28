/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PORTINFO_H
#define ZYPEROS_PORTINFO_H

/* Which files on the Ports shelf are a port's own (Delete Game, DESIGN.md
 * 11.31; Storage, 11.32).
 *
 * A port is a script at the top of Roms/Ports and the folders it runs from.
 * PortMaster writes what is whose into each port's folder, port.json: its
 * "items" are the script and the folders ("stardewvalley/",
 * "StardewValley.sh"), and attr.title its name. A port without one names its
 * folder in its script, GAMEDIR="/$directory/ports/stardewvalley". PortMaster
 * itself - PortMaster.sh and its folder, the runtimes and libraries every
 * port runs on - is no port's, and is never one's to delete.
 *
 * A port can be on the second card too (src/card2lib.h): every folder and
 * file here is read through src/card2io.h, so one there is never read
 * through a link or waited on as a FIFO.
 *
 * No SDL: tools/gamedel-check.c and tools/storage-check.c link it, with
 * src/card2io.c. */

#include <stdbool.h>
#include <stddef.h>

#define PI_NAME  256
#define PI_ITEMS 8
#define PI_MAX   128

typedef struct {
	char folder[PI_NAME];               /* the folder its port.json is in */
	char title[PI_NAME];                /* attr.title, "" for none */
	char scripts[PI_ITEMS][PI_NAME];    /* its items that are files */
	int  nscripts;
	char folders[PI_ITEMS][PI_NAME];    /* its items that are folders, no slash */
	int  nfolders;
} pi_port;

/* Every port.json in a folder of `dir` (Roms/Ports): how many, at most `max` */
int pi_scan(const char *dir, pi_port *out, int max);

/* The folders `script` runs from: the items of the port.json that names it,
 * else the folder its GAMEDIR names; only folders at the top of `dir` that
 * are there, never PortMaster's. How many, at most `max`. */
int pi_folders(const char *dir, const pi_port *all, int n, const char *script,
               char out[][PI_NAME], int max);

/* The folder at the top of `dir` that `name` is, by the listing itself, its
 * real name into `out`: never a path handed to the filesystem, which on the
 * card's exFAT can drop trailing dots or spaces and land on another folder
 * ("PortMaster." on PortMaster). False for none, and for a name that ends
 * in a dot or a space. */
bool pi_real_folder(const char *dir, const char *name, char *out, size_t n);

/* PortMaster's own: its script or its folder, by name */
bool pi_runtime(const char *name);

/* A name at the top of Roms/Ports that is PortMaster's to have: its script and
 * folder, the folder its own release files are installed from
 * (PM_OFFLINE_DIR), and any other that begins with its name. Nobody else's
 * port goes there. */
bool pi_reserved(const char *name);

/* Whether the port that starts by `script` may have files in `folder` of
 * `dir`: the folder is not there, or the port.json in it names the script,
 * or it has none, no other port's claims it, and every other script there
 * says by itself that it runs from another (what a send that was cut left).
 * Another folder's port.json never makes a folder free: it can name any
 * script and any folder. False for all that cannot be told: a folder the
 * card finds by a name the listing has otherwise, a script that does not say
 * its folder, more ports than are read. */
bool pi_folder_free(const char *dir, const char *folder, const char *script);

/* The port.json of `folder`, or NULL */
const pi_port *pi_of_folder(const pi_port *all, int n, const char *folder);

#endif
