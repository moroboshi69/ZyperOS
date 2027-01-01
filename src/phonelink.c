/* SPDX-License-Identifier: GPL-3.0-only */
/* See phonelink.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "phonelink.h"

bool phonelink_driver(const char *driver)
{
	static const char *const OURS[] = { "rndis_host", "cdc_ncm", "cdc_ether", "ipheth" };
	size_t i;

	if (!driver) return false;
	for (i = 0; i < sizeof OURS / sizeof OURS[0]; i++)
		if (!strcmp(driver, OURS[i])) return true;
	return false;
}

int phonelink_pick(const char *const *names, const char *const *drivers, int n)
{
	int i, first = -1;

	for (i = 0; i < n; i++) {
		if (!names[i] || !phonelink_driver(drivers[i])) continue;
		if (!strcmp(names[i], PHONELINK_IF)) return i;
		if (first < 0) first = i;
	}
	return first;
}

/* The length of s with its trailing white space (sysfs ends each file in a
 * newline) left out */
bool phonelink_left(const char *resolv)
{
	static const char mark[] = " # " PHONELINK_IF;
	const char *p = resolv;

	while (p && (p = strstr(p, mark))) {
		p += sizeof mark - 1;
		if (!*p || *p == '\n') return true;
	}
	return false;
}

static size_t trimmed_len(const char *s)
{
	size_t n = strlen(s);

	while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
	return n;
}

/* s, trailing white space left out, is word */
static bool same_word(const char *s, const char *word)
{
	size_t n = trimmed_len(s);

	return n == strlen(word) && !strncmp(s, word, n);
}

bool phonelink_is_iphone(const char *vendor, const char *product_id)
{
	char *end;
	unsigned long id;

	if (!vendor || !same_word(vendor, "05ac") || !product_id || trimmed_len(product_id) != 4) return false;
	id = strtoul(product_id, &end, 16);
	return end == product_id + 4 && id >= 0x1290 && id <= 0x12bf;
}

int phonelink_answer(const char *kept, const char *plug)
{
	size_t n = plug ? strlen(plug) : 0;

	if (!kept || !n || strncmp(kept, plug, n) || kept[n] != '\n') return -1;
	return same_word(kept + n + 1, "yes") ? 1 : same_word(kept + n + 1, "no") ? 0 : -1;
}

bool phonelink_iphone_again(unsigned since, bool online)
{
	return !online && since >= PHONELINK_IPHONE_MS;
}

bool phonelink_is_handheld(const char *manufacturer)
{
	return manufacturer && same_word(manufacturer, "ZyperOS");
}

bool phonelink_new(char last[64], const char *ifname, const char *ip)
{
	char now[64];

	if (!ifname || !ifname[0] || !ip || !ip[0]) {
		last[0] = '\0';
		return false;
	}
	snprintf(now, sizeof now, "%s %s", ifname, ip);
	if (!strcmp(now, last)) return false;
	snprintf(last, 64, "%s", now);
	return true;
}

/* The interface of the default route with the lowest metric, lo and `skip`
 * (may be NULL) left out, and the phone's when its link is down; "" for none */
static void best_route(const char *route, const char *skip, bool phone_linked, char best[32])
{
	const char *line = route;
	long best_metric = -1;

	best[0] = '\0';
	while (line && *line) {
		const char *end = strchr(line, '\n');
		char row[256], ifc[32];
		unsigned long dest, gw, flags;
		long metric;
		int refs, use;
		size_t len = end ? (size_t)(end - line) : strlen(line);

		snprintf(row, sizeof row, "%.*s", (int)(len < sizeof row ? len : sizeof row - 1), line);
		line = end ? end + 1 : NULL;
		/* Iface Destination Gateway Flags RefCnt Use Metric ...; the header's
		 * words are not hex, so it never reads as a route */
		if (sscanf(row, "%31s %lx %lx %lx %d %d %ld", ifc, &dest, &gw, &flags, &refs, &use, &metric) != 7)
			continue;
		if (dest != 0 || !(flags & 1ul) || !strcmp(ifc, "lo")) continue;   /* RTF_UP */
		if (skip && !strcmp(ifc, skip)) continue;
		if (!phone_linked && !strcmp(ifc, PHONELINK_IF)) continue;
		if (best_metric < 0 || metric < best_metric) {
			best_metric = metric;
			snprintf(best, 32, "%s", ifc);
		}
	}
}

bool phonelink_way_out(bool wifi, const char *route, bool phone_linked, bool *metered)
{
	char best[32];

	best_route(route, NULL, phone_linked, best);
	if (metered) *metered = best[0] && !strcmp(best, PHONELINK_IF);
	return wifi || best[0];
}

bool phonelink_way_beside(const char *route, const char *ifname, bool phone_linked)
{
	char best[32];

	best_route(route, ifname, phone_linked, best);
	return best[0] != '\0';
}
