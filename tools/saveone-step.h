/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SAVEONE_STEP_H
#define SAVEONE_STEP_H
/* Before every source of tools/saveone-check.c and tools/syncpick-check.c (mk/checks/):
 * a move of src/safemove.h's, and each time it writes out, is a step the
 * program can end before, as each rename and unlink is. The names they call
 * are declared by the time they are used. */
void before_step(void);
#define SAFEMOVE_FSYNC(fd) (before_step(), fsync(fd))
#define SAFEMOVE_NO_REPLACE(fd, from, td, to) (before_step(), safemove_no_replace(fd, from, td, to))
#endif
