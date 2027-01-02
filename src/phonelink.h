/* SPDX-License-Identifier: GPL-3.0-only */
/* A phone's USB tethering on the Pixel 2's USB port (DESIGN.md 11.36).
 *
 * A phone on a USB-C to USB-C cable takes the side that waits for power at
 * every plug, and the handheld, with no Type-C controller, cannot make it
 * swap. So Phone powers it (usbrole's host), and the phone joins the
 * handheld's USB bus as a device (2026-11-13: an AYN Thor as 18d1:4e11, an
 * iPhone as 05ac:12a8 "iPhone"). Its USB tethering then makes it a USB
 * network device - RNDIS on most Android phones, CDC NCM or ECM on some -
 * whose driver (rndis_host, cdc_ncm, cdc_ether; plastron builds them as
 * modules) usbrole loads by the phone's alias. The handheld takes an address
 * from the phone's DHCP server on that link, and with it the phone's
 * internet (the top bar's link mark), and MENU's USB File Transfer opens on
 * it, for the phone's own browser. An iPhone shares its network only with a
 * computer it trusts. usbmuxd, on the images that have it (plastron's
 * package/usbmuxd), asks it to and pairs with it, and its network then comes
 * as any phone's (plat_iphone_pair); without it an iPhone gets a message.
 *
 * The rules, apart from the device files so tools/phonelink-check.c reaches
 * them: which network interface is a phone's, its name, and which device on
 * the bus is an iPhone. The platform reads the files (usbpeer.h). */
#ifndef PHONELINK_H
#define PHONELINK_H

#include <stdbool.h>

/* The name the phone's interface is given. The kernel names a USB network
 * device "usb0" when that is free, and USB File Transfer's own link (the
 * NCM gadget, registered at its first bind) needs "usb0": every part of it
 * looks for that name (plastron's S40usbgadget, the launcher's link). So the
 * phone's is renamed while it is still down, before anything uses it. */
#define PHONELINK_IF "phone0"

/* A network interface's driver (the basename of its device/driver link) is
 * a phone's tethering: rndis_host (Android's RNDIS), cdc_ncm and cdc_ether
 * (CDC NCM and ECM), ipheth (an iPhone's, which needs it paired first) */
bool phonelink_driver(const char *driver);

/* The interface to use, from `n` interfaces' names and drivers: the one
 * already called PHONELINK_IF, else the first whose driver is a phone's;
 * -1 for none */
int phonelink_pick(const char *const *names, const char *const *drivers, int n);

/* A phone's lease left its name server in `resolv`, /etc/resolv.conf's text
 * as read (Buildroot's DHCP script ends each line it writes with "# " and
 * its interface): with the phone gone, the resolver asks that one first and
 * every name waits 5 s for it. PHONELINK_GONE is plastron's script that takes
 * a gone network's lines out. */
#define PHONELINK_GONE "/usr/share/udhcpc/default.script.d/gone-links"
bool phonelink_left(const char *resolv);

/* The device on the bus, by its idVendor and idProduct, is an iPhone or an
 * iPad: Apple's (05ac) and one of the numbers usbmuxd takes for them (its
 * usb.h, 1290 to 12bf). Apple's headphone adapter, EarPods, keyboards and
 * Macs have others. Both as read from sysfs: a trailing newline or space is
 * left out */
bool phonelink_is_iphone(const char *vendor, const char *product_id);

/* The answer kept for the iPhone on the port ("PLUG\nyes\n" or
 * "PLUG\nno\n" in `kept`), so that the next launcher, after a port, does not
 * ask again: 1 yes, 0 no, -1 when it is for another plug or there is none.
 * `plug` names this one: the bus's number for the device, new at each plug,
 * and its serial number */
int phonelink_answer(const char *kept, const char *plug);

/* Asked to go online through the iPhone `since` ms ago, and still no network:
 * its player said Don't Trust, or Personal Hotspot is off. The question,
 * which says what to do on the iPhone, comes again, and Go Online has the
 * iPhone ask again */
#define PHONELINK_IPHONE_MS 60000u
bool phonelink_iphone_again(unsigned since, bool online);

/* The device on the bus is another ZyperOS handheld, by its manufacturer
 * string as read from sysfs ("ZyperOS", plastron's S40usbgadget): the Link
 * Cable's other end, whose USB network is no phone's tethering (src/zypernet/launcher/link.h
 * takes its lease itself) */
bool phonelink_is_handheld(const char *manufacturer);

/* Once per link: true when the link `ifname` at `ip` is new since the last
 * call that said true, so the phone message goes once it has its address,
 * and the launcher logs the link once, not twice a second while the same
 * phone stays. A link gone (ip NULL or empty) forgets the last one. `last`
 * is the caller's own, "" at first. */
bool phonelink_new(char last[64], const char *ifname, const char *ip);

/* A way out to the internet, for what fetches from it (box art, System
 * Update, achievements, PortMaster): Wi-Fi joined, or a default route out
 * on a link other than lo in `route`, /proc/net/route's table as read (NULL
 * or empty for none): a phone's USB tethering (its lease gives the route,
 * 2026-11-13), QEMU's network, a wired adapter. A computer on the USB cable
 * gives the handheld no route out, so File Transfer's cable link never
 * counts (it leads nowhere, 2026-11-09). *metered (may be NULL): the route
 * out with the lowest metric is the phone's, so its mobile data, likely,
 * and nothing large starts by itself over it. `phone_linked` is the phone's
 * link having its carrier (phoneclient.h): the table lists its route without
 * one too, and the kernel then goes by the next. */
bool phonelink_way_out(bool wifi, const char *route, bool phone_linked, bool *metered);

/* A way out on another link than `ifname` (Wi-Fi's), whatever their metrics:
 * one that is there while Wi-Fi is not */
bool phonelink_way_beside(const char *route, const char *ifname, bool phone_linked);

#endif
