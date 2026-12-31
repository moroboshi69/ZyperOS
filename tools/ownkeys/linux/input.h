/* SPDX-License-Identifier: GPL-3.0-only */
/* What the programs that look for the handheld's keys take from
 * <linux/input.h>, for tools/ownkeys-check.py, on a Mac and on Linux alike.
 * The codes are the kernel's; the requests are the check's own, read back by
 * its ioctl (world.h), never a kernel's. */
#ifndef OWNKEYS_LINUX_INPUT_H
#define OWNKEYS_LINUX_INPUT_H

#include <stdint.h>
#include <sys/time.h>

#define EV_SYN 0x00
#define EV_KEY 0x01
#define EV_ABS 0x03
#define EV_SW  0x05
#define EV_FF  0x15
#define SYN_REPORT 0
#define SYN_DROPPED 3
#define KEY_ENTER 28
#define KEY_VOLUMEDOWN 114
#define KEY_VOLUMEUP 115
#define KEY_POWER 116
#define BTN_SOUTH 0x130
#define BTN_SELECT 0x13a
#define BTN_START 0x13b
#define BTN_MODE 0x13c
#define BTN_THUMBL 0x13d
#define BTN_THUMBR 0x13e
#define BTN_TRIGGER_HAPPY1 0x2c0
#define KEY_MAX 0x2ff
#define SW_HEADPHONE_INSERT 2
#define SW_MAX 0x11
#define FF_RUMBLE 0x50
#define FF_MAX 0x7f
#define ABS_X 0x00
#define ABS_Y 0x01
#define ABS_RX 0x03
#define ABS_RY 0x04
#define ABS_MAX 0x3f
#define BUS_BLUETOOTH 0x05

struct input_event { struct timeval time; uint16_t type, code; int32_t value; };
struct input_id { uint16_t bustype, vendor, product, version; };
/* Held by tools/pkcopy.h's pkcopy, on Linux alone; no search reads one */
struct ff_effect { uint16_t type; int16_t id; };
struct input_absinfo { int32_t value, minimum, maximum, fuzz, flat, resolution; };

#define OK_REQ(what, len) (0x40000000ul | (unsigned long)(what) << 16 | (unsigned long)(len))
#define EVIOCGID          OK_REQ(0x100, 8)
#define EVIOCGNAME(len)   OK_REQ(0x101, len)
#define EVIOCGRAB         OK_REQ(0x102, 0)
#define EVIOCSCLOCKID     OK_REQ(0x103, 0)
#define EVIOCGKEY(len)    OK_REQ(0x104, len)
#define EVIOCGSW(len)     OK_REQ(0x105, len)
#define EVIOCGBIT(ev, len) OK_REQ(0x200 + (ev), len)
#define EVIOCGABS(a)      OK_REQ(0x300 + (a), 0)

#endif
