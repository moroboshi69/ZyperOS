/* SPDX-License-Identifier: GPL-3.0-only */
/* src/share_target.h: the cursor on Share Games' Send To stays on its
 * handheld while the list is built again under it. A handheld that leaves
 * this network moves up the ones under it, one that comes late is put where
 * it answered, and each scan sorts the handhelds with a network of their own
 * by signal: the cursor goes with its row, so A asks the handheld the player
 * chose. No SDL, no network. */
#include <stdio.h>

#include "../src/share_target.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* One that answers on this network, by its address there */
static share_target near(const char *name, const char *addr)
{
	share_target t = { .own = false };

	snprintf(t.name, sizeof t.name, "%s", name);
	snprintf(t.addr, sizeof t.addr, "%s", addr);
	return t;
}

/* One on a network of its own, as a scan gives it; "" for a BSSID not read */
static share_target own(const char *name, const char *bssid)
{
	share_target t = { .own = true };

	snprintf(t.name, sizeof t.name, "%s", name);
	snprintf(t.ssid, sizeof t.ssid, "ZyperOS Share %s", name);
	snprintf(t.bssid, sizeof t.bssid, "%s", bssid);
	return t;
}

/* A handheld leaves, or comes, over the cursor's row */
static void this_network(void)
{
	const share_target brick = near("Brick 0C11", "192.168.1.20"), r36s = near("R36S 1A2B", "192.168.1.31"),
	                   pixel = near("Pixel 2 3B90", "192.168.1.44"), late = near("Brick 77E0", "192.168.1.9");
	share_target was[] = { brick, r36s, pixel }, gone[] = { r36s, pixel }, came[] = { late, brick, r36s, pixel };

	CHECK(share_target_sel(was, 3, 2, &pixel) == 2);
	/* the first one left: the cursor's handheld is a row up */
	CHECK(share_target_sel(gone, 2, 2, &pixel) == 1);
	CHECK(share_target_sel(gone, 2, 1, &r36s) == 0);
	/* one came over it: a row down */
	CHECK(share_target_sel(came, 4, 1, &r36s) == 2);
	CHECK(share_target_sel(came, 4, 0, &brick) == 1);
}

/* A scan sorts the networks handhelds made of their own by signal */
static void own_networks(void)
{
	const share_target brick = near("Brick 0C11", "192.168.1.20");
	const share_target a = own("R36S 1A2B", "aa:bb:cc:00:00:01"), b = own("Pixel 2 3B90", "aa:bb:cc:00:00:02");
	share_target sorted[] = { brick, b, a };
	/* the same network read with no BSSID in one of the two scans */
	share_target bare[] = { own("Pixel 2 3B90", ""), brick, own("R36S 1A2B", "") };

	CHECK(share_target_sel(sorted, 3, 1, &a) == 2);
	CHECK(share_target_sel(sorted, 3, 2, &b) == 1);
	CHECK(share_target_sel(bare, 3, 1, &a) == 2);
	CHECK(share_target_sel(bare, 3, 2, &b) == 0);
}

/* The same name is not the same handheld on another way, nor at another
 * address: a row is its handheld by the way to it */
static void not_by_name(void)
{
	const share_target here = near("Brick 0C11", "192.168.1.20"), theirs = own("Brick 0C11", "aa:bb:cc:00:00:03");
	share_target list[] = { theirs, here }, other[] = { near("Brick 0C11", "192.168.1.21"), near("R36S 1A2B", "192.168.1.31") };

	CHECK(share_target_sel(list, 2, 0, &here) == 1);
	CHECK(share_target_sel(list, 2, 1, &theirs) == 0);
	/* not there any more: the row it was on, where the list still has one */
	CHECK(share_target_sel(other, 2, 1, &here) == 1);
}

/* The cursor's handheld is gone, or nothing was drawn yet */
static void gone_or_none(void)
{
	const share_target brick = near("Brick 0C11", "192.168.1.20"), r36s = near("R36S 1A2B", "192.168.1.31");
	share_target one[] = { brick };

	CHECK(share_target_sel(one, 1, 1, &r36s) == 0);
	CHECK(share_target_sel(one, 0, 1, &r36s) == 0);
	CHECK(share_target_sel(one, 1, 0, NULL) == 0);
	CHECK(share_target_sel(one, 1, 3, NULL) == 0);
}

/* Looking with nobody found: the line about the other one's version comes
 * at ten seconds, on a clock that can go round */
static void looked_long(void)
{
	CHECK(!share_look_late(5000u, 5000u));
	CHECK(!share_look_late(5000u, 14000u));
	CHECK(!share_look_late(5000u, 14999u));
	CHECK(share_look_late(5000u, 15000u));
	CHECK(share_look_late(5000u, 90000u));
	CHECK(!share_look_late(0xfffffff0u, 0x100u));
	CHECK(share_look_late(0xfffffff0u, 0x2710u));
}

int main(void)
{
	this_network();
	own_networks();
	not_by_name();
	gone_or_none();
	looked_long();
	if (fails) printf("check-share-to: %d FAILED\n", fails);
	else printf("check-share-to: the cursor on Send To stays on its handheld, and ten seconds alone is long\n");
	return fails != 0;
}
