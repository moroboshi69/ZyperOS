/* SPDX-License-Identifier: GPL-3.0-only */
/* See multiplayer_page.h. */
#include "multiplayer_page.h"
#include "multiplayer.h"
#include "net.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#ifndef MP_PAGE_WAIT_S
#define MP_PAGE_WAIT_S 10   /* a phone at the code has the handheld's page for as long */
#endif

static struct {
	bool asking, there;
	char file[128];
} g_page;

void mp_page_ask(const char *dir)
{
	const char *page = MP_PAGE;     /* up to its #, which begins the code */
	char url[128];
	mp_page_end();
	if (snprintf(url, sizeof url, "%.*s", (int)strcspn(page, "#"), page) >= (int)sizeof url ||
	    snprintf(g_page.file, sizeof g_page.file, "%s/page", dir) >= (int)sizeof g_page.file) return;
	/* With a header of its own, a request follows no redirect (src/net.c):
	 * a page somewhere else is not this one. */
	const net_slot was = net_slot_use(NET_SLOT_PAGE);
	g_page.asking = net_get_async_hdr(url, g_page.file, MP_PAGE_WAIT_S, "Accept: text/html");
	net_slot_use(was);
}

bool mp_page_there(void)
{
	if (!g_page.asking) return g_page.there;
	const net_slot was = net_slot_use(NET_SLOT_PAGE);
	const int got = net_async_poll();
	if (got) {
		g_page.asking = false;
		g_page.there = got == 1 && net_async_http() == 200;
		if (got == 1) unlink(g_page.file);
		fprintf(stderr, "multiplayer: the guest's page on the site: %d in %d ms\n", net_async_http(), net_async_ms());
	}
	net_slot_use(was);
	return g_page.there;
}

void mp_page_end(void)
{
	if (g_page.asking) {
		const net_slot was = net_slot_use(NET_SLOT_PAGE);
		net_async_abort();
		net_slot_use(was);
	}
	memset(&g_page, 0, sizeof g_page);
}
