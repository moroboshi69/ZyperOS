/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_PATHMOVE_CHECK_H
#define ZYPEROS_PATHMOVE_CHECK_H

/* Read before each file of tools/pathmove-check.c's program: the fsync of a
 * rename (src/safemove.h) and of the pictures' folders (src/mp4moved.c) is
 * the check's own, which can say no as a card can */
int check_fsync(int fd);
#define SAFEMOVE_FSYNC(fd) check_fsync(fd)

#endif
