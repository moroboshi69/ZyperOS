/* SPDX-License-Identifier: GPL-3.0-only */
/* How a handheld is named to another one. See handname.h. */
#include "handname.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "fileio.h"

#ifndef WLAN_ADDRESS      /* the check's own */
#define WLAN_ADDRESS "/sys/class/net/wlan0/address"
#endif

static char g_name[HANDNAME_MAX];

const char *handname(void) { return g_name; }

/* A radio's address: "aa:bb:cc:dd:ee:ff", the last two bytes hex */
static bool mac_ok(const char *mac)
{
	static const int at[4] = { 12, 13, 15, 16 };
	int k;

	if (!mac || strlen(mac) < 17 || mac[14] != ':') return false;
	for (k = 0; k < 4; k++)
		if (!isxdigit((unsigned char)mac[at[k]])) return false;
	return true;
}

bool handname_mac(const char *mac, const char *serial, char *out, unsigned n)
{
	const char *p, *end;
	unsigned len;

	if (n) out[0] = '\0';
	if (mac_ok(mac)) {
		snprintf(out, n, "%.17s", mac);
		return n > 17;
	}
	if (!serial) return false;
	/* The serial's last run of hex digits, a "0x" before it and a line
	 * end or spaces after it left out: its last four */
	if (serial[0] == '0' && (serial[1] == 'x' || serial[1] == 'X')) serial += 2;
	for (end = serial + strlen(serial); end > serial && !isxdigit((unsigned char)end[-1]); end--) { }
	for (p = end; p > serial && isxdigit((unsigned char)p[-1]); p--) { }
	len = (unsigned)(end - p);
	if (len < 4) return false;
	p = end - 4;
	snprintf(out, n, "00:00:00:00:%c%c:%c%c", tolower((unsigned char)p[0]), tolower((unsigned char)p[1]),
	         tolower((unsigned char)p[2]), tolower((unsigned char)p[3]));
	return n > 17;
}

void handname_tail(const char *mac, char out[5])
{
	if (!mac_ok(mac)) { snprintf(out, 5, "0000"); return; }
	out[0] = (char)toupper((unsigned char)mac[12]);
	out[1] = (char)toupper((unsigned char)mac[13]);
	out[2] = (char)toupper((unsigned char)mac[15]);
	out[3] = (char)toupper((unsigned char)mac[16]);
	out[4] = '\0';
}

/* A model that can go in a network's name: 1 to HANDNAME_MODEL_MAX bytes of
 * printable ASCII, `len` of them (no tab, no line end) */
static bool model_ok(const char *m, size_t len)
{
	size_t k;

	if (!m || !len || len > HANDNAME_MODEL_MAX) return false;
	for (k = 0; k < len; k++)
		if ((unsigned char)m[k] < 0x20 || (unsigned char)m[k] > 0x7e) return false;
	return true;
}

void handname_make(const char *model, const char *tail, char *out, unsigned n)
{
	if (!model_ok(model, model ? strlen(model) : 0)) model = "ZyperOS";
	snprintf(out, n, "%s %s", model, tail ? tail : "");
}

bool handname_ok(const char *name)
{
	const size_t len = name ? strlen(name) : 0;
	size_t k;

	/* "<model> 7F2A": the tail's four capitals after a space */
	if (len < 6 || len >= HANDNAME_MAX || name[len - 5] != ' ' || !model_ok(name, len - 5)) return false;
	for (k = len - 4; k < len; k++)
		if (!isxdigit((unsigned char)name[k]) || islower((unsigned char)name[k])) return false;
	return true;
}

void handname_start(const char *model, const char *on_cable)
{
	char got[32] = "", mac[32], tail[5];

	file_head(WLAN_ADDRESS, got, sizeof got);
	handname_mac(got, on_cable, mac, sizeof mac);
	handname_tail(mac, tail);
	handname_make(model, tail, g_name, sizeof g_name);
}
