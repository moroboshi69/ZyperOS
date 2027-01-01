/* SPDX-License-Identifier: GPL-3.0-only */
#include "hotspotuse.h"

static unsigned users;

bool hotspot_in_use(void) { return users != 0; }
bool hotspot_held(hotspot_user user) { return (users & user) != 0; }

bool hotspot_acquire(hotspot_user user)
{
	const hotspot_state state = hotspot_poll();

	if (!users) {
		/* A named network (Link Cable or Share Games) belongs to its
		 * game, with a different password and protocol. */
		if (state != HOTSPOT_OFF || !hotspot_start()) return false;
	} else {
		if (state != HOTSPOT_UP && state != HOTSPOT_STARTING) return false;
		if (users & user) return true;
		if (user != HOT_WATCH && (users & (HOT_ZYPERNET | HOT_FILES))) return false;
	}
	users |= user;
	return true;
}

void hotspot_release(hotspot_user user)
{
	if (!(users & user)) return;
	users &= ~user;
	if (!users) hotspot_stop();
}
