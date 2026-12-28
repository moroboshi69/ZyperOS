/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZYPEROS_EVOWN_H
#define ZYPEROS_EVOWN_H

/* Whether an input device is the handheld's own, soldered to its board, or
 * something plugged in.
 *
 * A keyboard may send POWER, and the volume keys; an Xbox pad's guide button
 * is BTN_MODE, which is MENU on the Brick. So a program that looks for the
 * handheld's POWER, MENU, volume keys or joypad by the codes a device sends
 * asks this first, and passes over a device from outside: in whatever order
 * the kernel numbered them or a folder lists them, a keyboard is never the
 * power key, and its POWER turns nothing off.
 *
 * The bus says it: every handheld's own devices are on the board (BUS_HOST),
 * the sound card's (ALSA's jack, no bus) or ZyperOS's own programs'
 * (BUS_VIRTUAL: the Smart Pro's sppad, portkeys's pads), and a device from
 * outside is USB's or Bluetooth's. One that gives no answer is the
 * handheld's, as before this was asked.
 *
 * Read by the launcher, Diatom's ports, portkeys, zyhome and plastron's
 * hwdog, powerkey, usbdrive and splash; tools/ownkeys-check.py runs each
 * one's own search with a keyboard and a pad listed first. */

#include <linux/input.h>
#include <stdbool.h>
#include <string.h>
#include <sys/ioctl.h>

/* linux/input.h's BUS_USB and BUS_BLUETOOTH */
#define EVOWN_BUS_USB       0x03
#define EVOWN_BUS_BLUETOOTH 0x05

static inline bool evown_bus(unsigned bus)
{
	return bus != EVOWN_BUS_USB && bus != EVOWN_BUS_BLUETOOTH;
}

static inline bool evown_fd(int fd)
{
	struct input_id id;

	memset(&id, 0, sizeof id);
	return ioctl(fd, EVIOCGID, &id) < 0 || evown_bus(id.bustype);
}

#endif
