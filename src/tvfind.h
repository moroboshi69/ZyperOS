/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_TVFIND_H
#define ZYPEROS_TVFIND_H
/* The TVs on the Wi-Fi that can show the handheld, for Share Screen's list of
 * places (src/shareview_screen.c): the question to the network and its answers,
 * while that page is open and no longer.
 *
 * A packet of multicast DNS is anybody's word, and the handheld will connect
 * to the address in it. So an answer counts only when it came from the
 * handheld's own subnet and names an address in it (tvfind_take), and the
 * address is held to the subnet of that moment again before a share starts
 * (tvfind_near). Reading the packet is src/zycast/castfind.h's.
 *
 * The first half has no socket, so tools/tvfind-check.c holds it. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "zycast/castfind.h"

#define TVFIND_MAX 8

/* The TVs found, in the order they answered, so a row never moves under the
 * cursor */
typedef struct {
	cast_tv tv[TVFIND_MAX];
	int     n;
} tvfind_list;

/* `addr` is another host's of the subnet `own` and `mask` are: not the
 * handheld's own, the network's or the broadcast address */
bool tvfind_in_subnet(const uint8_t addr[4], const uint8_t own[4], const uint8_t mask[4]);

/* A packet of `n` bytes that came from `from`: true when the list changed.
 * It counts only when the address it names is `from` itself. A TV is taken
 * once, by that address; one that says something new, a name or a port, has
 * it in its row. */
bool tvfind_take(tvfind_list *l, const uint8_t *p, size_t n, const uint8_t from[4],
                 const uint8_t own[4], const uint8_t mask[4]);

/* Another TV of the list has row i's name: its line then says its model */
bool tvfind_twin(const tvfind_list *l, int i);

/* ---- the socket ---------------------------------------------------------- */

/* Starts a search on `ifname` with an empty list, asking at once and a
 * second later; false when there is no address or no socket to ask with */
bool tvfind_start(const char *ifname, unsigned now_ms);
/* The answers that came, a few at most, and the second question when it is
 * due; from the page's loop */
void tvfind_poll(unsigned now_ms);
void tvfind_stop(void);
const tvfind_list *tvfind_found(void);
/* The TV's address is in the subnet the handheld is on now */
bool tvfind_near(const cast_tv *tv);

#endif
