/* SPDX-License-Identifier: GPL-3.0-only */
/* inotify for tools/ownkeys-check.py: the names and the event's shape; the
 * calls are world.h's */
#ifndef OWNKEYS_SYS_INOTIFY_H
#define OWNKEYS_SYS_INOTIFY_H
#include <stdint.h>
struct inotify_event { int wd; uint32_t mask, cookie, len; char name[]; };
#define IN_ATTRIB     0x00000004u
#define IN_CREATE     0x00000100u
#define IN_Q_OVERFLOW 0x00004000u
#define IN_NONBLOCK   0x800
#define IN_CLOEXEC    0x80000
#endif
