/* SPDX-License-Identifier: GPL-3.0-only */
/* See btlook.h. */
#include "btlook.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "spawnread.h"

#define ASK_S 6              /* bt.c's BT_ASK_S */

static const char *g_ctl     = "/usr/bin/bluetoothctl";
static const char *g_hcitool = "/usr/bin/hcitool";
static const char *g_adapter;   /* the check's stand-in; else bt_adapter */

typedef enum { REST, SHOW, DEVICES, LINKS, GIVEN_UP } step;

static spawn_read g_ask;
static step       g_step;
static bool       g_over;          /* the one that ran has ended, with g_rc */
static int        g_rc;
static bool       g_all, g_due = true;
static unsigned   g_next;
static bt_look    g_last, g_new;

void btlook_paths(const char *bluetoothctl, const char *hcitool, const char *adapter)
{
	if (bluetoothctl) g_ctl = bluetoothctl;
	if (hcitool)      g_hcitool = hcitool;
	if (adapter)      g_adapter = adapter;
}

static bool ask(step s, const char *program, const char *a)
{
	/* The agent as in every bluetoothctl of bt.c */
	char *ctl[] = { (char *)program, (char *)"--agent", (char *)"NoInputNoOutput", (char *)a, NULL };
	char *hci[] = { (char *)program, (char *)a, NULL };
	/* A USB adapter's links, the LE ones too (bt_mark_listed) */
	char *usb[] = { (char *)g_ctl, (char *)"devices", (char *)"Connected", NULL };

	g_step = s;
	g_over = false;
	return spawn_read_begin(&g_ask, s != LINKS ? ctl : bt_usb_enabled() ? usb : hci, ASK_S);
}

static void done(unsigned now, unsigned every_ms)
{
	static unsigned count;

	if (!++count) count = 1;
	g_new.count = count;
	g_last = g_new;
	g_step = REST;
	g_next = now + every_ms;
}

/* Who is connected, the last question; with nobody to ask about, none */
static void links(unsigned now, unsigned every_ms)
{
	if (!g_new.n || !ask(LINKS, g_hcitool, "con")) done(now, every_ms);
}

void btlook_tend(void)
{
	if (g_step != REST && !g_over && spawn_read_ended(&g_ask, &g_rc)) g_over = true;
}

const bt_look *btlook_now(unsigned now, unsigned every_ms, bool all)
{
	int rc;

	/* The page opened over MENU's own look: its list is not in that one */
	if (all && !g_all) {
		btlook_again(false);
		g_all = true;
	}
	if (g_step != REST) {
		btlook_tend();
		if (!g_over) return &g_last;
	} else if (!g_due && (int)(now - g_next) < 0) {
		return &g_last;
	}
	rc = g_rc;
	switch (g_step) {
	case REST:
	case GIVEN_UP:
		g_due = false;
		g_all = all;
		memset(&g_new, 0, sizeof g_new);
		g_new.all = all;
		g_new.state = BT_NO_ADAPTER;
		/* MENU's row with nobody paired has nothing to ask */
		if (!all && !bt_bonded(g_new.dev, BT_MAX)) { done(now, every_ms); break; }
		/* Never asked without an adapter: bluetoothctl waits for one */
		if (access(g_adapter ? g_adapter : bt_adapter(), F_OK) != 0 || !ask(SHOW, g_ctl, "show")) done(now, every_ms);
		break;
	case SHOW:
		if (rc == 0) g_new.state = strstr(g_ask.out, "Powered: yes") ? BT_READY : BT_POWERED_OFF;
		if (g_new.state != BT_READY) { done(now, every_ms); break; }
		if (g_all && ask(DEVICES, g_ctl, "devices")) break;
		g_new.n = bt_bonded(g_new.dev, BT_MAX);
		links(now, every_ms);
		break;
	case DEVICES:
		g_new.n = bt_merge(rc == 0 ? g_ask.out : "", g_new.dev, BT_MAX);
		links(now, every_ms);
		break;
	case LINKS:
		if (rc == 0 && bt_usb_enabled()) bt_mark_listed(g_ask.out, g_new.dev, g_new.n);
		else if (rc == 0) bt_mark_connected(g_ask.out, g_new.dev, g_new.n);
		done(now, every_ms);
		break;
	}
	return &g_last;
}

void btlook_again(bool drop)
{
	if (drop) memset(&g_last, 0, sizeof g_last);
	g_due = true;
	if (g_step == REST) return;
	spawn_read_stop(&g_ask);
	g_step = GIVEN_UP;
}
