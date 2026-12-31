/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_TOOLS_TWOSAVES_STEPS_H
#define ZYPEROS_TOOLS_TWOSAVES_STEPS_H

/* Put before each source of twosaves-check (-include): the calls that change
 * a card's names or wait for it go through the check, which can end the
 * program at any of them, refuse one, or change a file meanwhile
 * (tools/twosaves-check.c). The system's own headers
 * come first, so their declarations keep their names. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

int step_fsync(int fd);
int step_rename(const char *from, const char *to);
int step_renameat(int from_dir, const char *from, int to_dir, const char *to);
int step_rename_new(int from_dir, const char *from, int to_dir, const char *to);
int step_unlink(const char *path);
int step_unlinkat(int dir, const char *name, int flags);
ssize_t step_read(int fd, void *b, size_t n);
ssize_t step_write(int fd, const void *b, size_t n);

#ifndef TWOSAVES_STEPS_REAL
#define fsync step_fsync
#define rename step_rename
#define renameat step_renameat
#define unlink step_unlink
#define unlinkat step_unlinkat
#define read step_read
#define write step_write
#define SAFEMOVE_FSYNC(fd) step_fsync(fd)
#define SAFEMOVE_NO_REPLACE step_rename_new
#endif

#endif
