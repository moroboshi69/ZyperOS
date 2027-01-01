/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_COREOPTMAX_H
#define ZYPEROS_COREOPTMAX_H

/* The most options one core may declare: Diatom's table of them
 * (diatom/src/options.c), Core Settings' list (src/coreopt_defs.h) and the
 * names kept of a core's options (src/coreopts.h) all hold this many, so what
 * the one takes the others show. An option past it is dropped with a line in
 * the log.
 *
 * 96 until 1.1.3, a number of its own on each side. No core ZyperOS had then
 * declares more than 77, but FBNeo adds an option for each cheat and IPS
 * patch a game has files for. make check-coreopt-max counts the options of
 * every core in vendor/cores against it. Not 256: Core Settings keeps a row's
 * number in a byte, and the number after the last option is its Reset row. */
#define CORE_OPTIONS_MAX 255

#endif
