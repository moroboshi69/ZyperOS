/* SPDX-License-Identifier: GPL-3.0-only */
/* The emulators that a card's clips still need, kept after an update.
 *
 * A clip is states of its game (clipfile.h), and a core reads only its own
 * build's. An update that brings another build of one would leave each clip it
 * made unplayable. The version before is still on the card then, in
 * ZyperOS.prev/, until the next update: so the core goes from there into
 * userdata/clipcores/, if a clip needs it, for as long as one does.
 *
 *   userdata/clipcores/<first 16 digits of its sha256>/
 *       .files                    its line of that version's own index
 *       cores/<file>_libretro.so
 *   userdata/clipcores/index      a line for each core and version that clips
 *                                 need and the folder has:
 *                                 <folder> TAB <file> TAB <core> TAB <version> TAB <clips>
 *
 * laid out as the ZyperOS folder is, so that core.c finds it is one that
 * ZyperOS shipped the same way. Nothing else of the card is written, and only
 * what is in clipcores/ is ever taken away.
 *
 * `diatom --keep-cores CARD ZYPEROS` is this and nothing else, a process of its
 * own beside the launcher (src/clipkeep.h), which may be ended at any time: what
 * it left half done is begun again. */
#ifndef DIATOM_KEEPCORES_H
#define DIATOM_KEEPCORES_H

/* 0, or 1 where the card could not be read or written; 2 with no room on it */
int keepcores_run(const char *card, const char *zyperos);

#endif
