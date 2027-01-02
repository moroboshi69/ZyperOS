/* SPDX-License-Identifier: GPL-3.0-only */
/* What two handhelds know each other by: a handheld's name (src/handname.c), the
 * code of a network that one makes for the other and the password made from it
 * (src/ownnet_code.c), and what wpa_cli says of the networks around
 * (src/wifi.c). No radio, no launcher. */
#include <stdio.h>
#include <string.h>

#include "../src/handname.h"
#include "../src/ownnet.h"
#include "../src/wifi.h"
#include "../src/wifinow.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* This handheld's radio: its address in a file, as the kernel has it */
static void address(const char *mac)
{
	FILE *f = fopen(WLAN_ADDRESS, "w");

	CHECK(f != NULL);
	if (!f) return;
	fputs(mac, f);
	fclose(f);
}

/* The supplicant on its way back after a drop (src/wifi.h's
 * wifi_rejoin_parse), as an R36S's drop of 4 s had it (2026-12-18) */
static bool rejoin(const char *status, const char *scan, const char *nets)
{
	char sc[2048], ne[1024];

	snprintf(sc, sizeof sc, "%s", scan);
	snprintf(ne, sizeof ne, "%s", nets);
	return wifi_rejoin_parse(status, sc, ne, NULL);
}

/* Network 0 kept to 5 GHz, as the Wi-Fi screen's band picker saves it */
static int kept_to_5(const char *id) { return strcmp(id, "0") ? 0 : wifi_list_bands("5180 5240\n"); }

static void rejoining(void)
{
	const char *scan = "bssid / frequency / signal level / flags / ssid\n"
	                   "78:3e:a1:c2:44:d9\t2412\t-45\t[WPA2-PSK-CCMP][ESS]\tHome\n"
	                   "11:22:33:44:55:66\t2437\t-70\t[WPA2-PSK-CCMP][ESS]\tNeighbour\n";
	const char *nets = "network id / ssid / bssid / flags\n0\tHome\tany\t\n";

	/* scanning or just dropped, its own network heard: on its way back */
	CHECK(rejoin("wpa_state=SCANNING\n", scan, nets));
	CHECK(rejoin("bssid=00\nwpa_state=DISCONNECTED\n", scan, nets));
	/* the joining steps, and joined with no address yet */
	CHECK(rejoin("wpa_state=ASSOCIATING\n", "", ""));
	CHECK(rejoin("wpa_state=4WAY_HANDSHAKE\n", "", ""));
	CHECK(rejoin("wpa_state=COMPLETED\nssid=Home\n", "", ""));
	/* joined with an address: back already, nothing to wait for */
	CHECK(!rejoin("wpa_state=COMPLETED\nssid=Home\nip_address=192.168.1.20\n", scan, nets));
	/* away from home: no network it holds is heard */
	CHECK(!rejoin("wpa_state=SCANNING\n", "bssid / frequency / signal level / flags / ssid\n"
	              "11:22:33:44:55:66\t2437\t-70\t[WPA2-PSK-CCMP][ESS]\tNeighbour\n", nets));
	/* its network turned off for a wrong key, or by the player: no way back */
	CHECK(!rejoin("wpa_state=SCANNING\n", scan, "network id / ssid / bssid / flags\n0\tHome\tany\t[TEMP-DISABLED]\n"));
	CHECK(!rejoin("wpa_state=SCANNING\n", scan, "network id / ssid / bssid / flags\n0\tHome\tany\t[DISABLED]\n"));
	/* no network saved, the radio off, or no answer */
	CHECK(!rejoin("wpa_state=SCANNING\n", scan, "network id / ssid / bssid / flags\n"));
	CHECK(!rejoin("wpa_state=INACTIVE\n", scan, nets));
	CHECK(!rejoin("wpa_state=INTERFACE_DISABLED\n", scan, nets));
	CHECK(!wifi_rejoin_parse(NULL, NULL, NULL, NULL));
	/* kept to 5 GHz and heard on 2.4 GHz alone: it never joins there, so
	 * nothing waits for it. Heard on 5 GHz too, or another network it
	 * holds heard: on its way back */
	{
		char sc[512], ne[256];

		snprintf(sc, sizeof sc, "%s", scan);
		snprintf(ne, sizeof ne, "%s", nets);
		CHECK(!wifi_rejoin_parse("wpa_state=SCANNING\n", sc, ne, kept_to_5));
		snprintf(sc, sizeof sc, "%s78:3e:a1:c2:44:da\t5180\t-60\t[WPA2-PSK-CCMP][ESS]\tHome\n", scan);
		snprintf(ne, sizeof ne, "%s", nets);
		CHECK(wifi_rejoin_parse("wpa_state=SCANNING\n", sc, ne, kept_to_5));
		snprintf(sc, sizeof sc, "%s", scan);
		snprintf(ne, sizeof ne, "%s1\tNeighbour\tany\t\n", nets);
		CHECK(wifi_rejoin_parse("wpa_state=SCANNING\n", sc, ne, kept_to_5));
	}
	CHECK(!wifi_list_bands("0\n") && !wifi_list_bands("FAIL\n") && !wifi_list_bands(""));
	CHECK(wifi_list_bands("2412 2437") == WIFI_24 && wifi_list_bands("2412 5180\n") == (WIFI_24 | WIFI_5));
	/* An access point whose security changed is heard and never joined, and
	 * one that gives no address stays there: on its way back by its state,
	 * for ever, so the wait for it ends */
	{
		unsigned since = 0;

		CHECK(rejoin("wpa_state=SCANNING\n", "bssid / frequency / signal level / flags / ssid\n"
		             "78:3e:a1:c2:44:d9\t2412\t-45\t[WPA3-SAE-CCMP][ESS]\tHome\n", nets));
		CHECK(wifi_join_waits(&since, true, 0) && wifi_join_waits(&since, true, 4000));
		CHECK(wifi_join_waits(&since, true, WIFI_JOIN_WAIT_MS));
		CHECK(!wifi_join_waits(&since, true, WIFI_JOIN_WAIT_MS + 1));
		CHECK(!wifi_join_waits(&since, true, 3 * WIFI_JOIN_WAIT_MS));
		/* joined: a drop later is waited for afresh */
		CHECK(!wifi_join_waits(&since, false, 90000) && wifi_join_waits(&since, true, 91000));
	}
}

static void names(void)
{
	char tail[5], name[32], m15[HANDNAME_MODEL_MAX + 2];

	handname_tail("00:c0:ca:b1:7f:2a", tail);
	CHECK(!strcmp(tail, "7F2A"));
	handname_tail("00:c0:ca:b1:7f", tail);
	CHECK(!strcmp(tail, "0000"));
	handname_tail(NULL, tail);
	CHECK(!strcmp(tail, "0000"));
	handname_tail("00:c0:ca:b1:zz:2a", tail);
	CHECK(!strcmp(tail, "0000"));
	/* No adapter (the cable): the serial names it, never "Pixel 2 0000" */
	{
		char m[24];

		CHECK(handname_mac("00:c0:ca:b1:7f:2a\n", "0x1234abcd", m, sizeof m) &&
		      !strcmp(m, "00:c0:ca:b1:7f:2a"));
		CHECK(handname_mac("", "0x8a6f1C2D\n", m, sizeof m) && !strcmp(m, "00:00:00:00:1c:2d"));
		handname_tail(m, tail);
		CHECK(!strcmp(tail, "1C2D"));
		CHECK(handname_mac(NULL, "b0e3f00d9c41a7e2", m, sizeof m) && !strcmp(m, "00:00:00:00:a7:e2"));
		CHECK(!handname_mac(NULL, "0x1c2", m, sizeof m) && !m[0]);
		CHECK(!handname_mac(NULL, "", m, sizeof m) && !handname_mac(NULL, NULL, m, sizeof m));
	}
	handname_make("Pixel 2", "7F2A", name, sizeof name);
	CHECK(!strcmp(name, "Pixel 2 7F2A") && handname_ok(name));
	handname_make("R36H Pro Max", "0C11", name, sizeof name);
	CHECK(!strcmp(name, "R36H Pro Max 0C11") && handname_ok(name));
	/* The longest model there is, in a name that fits where names are kept */
	handname_make("ABCDEFGHIJKLMN", "7F2A", name, sizeof name);
	CHECK(handname_ok(name) && strlen(name) < HANDNAME_MAX);
	/* A model of none, too long or with a tab: "ZyperOS" */
	memset(m15, 'M', sizeof m15 - 1);
	m15[sizeof m15 - 1] = '\0';
	handname_make(m15, "7F2A", name, sizeof name);
	CHECK(!strcmp(name, "ZyperOS 7F2A"));
	handname_make(NULL, "7F2A", name, sizeof name);
	CHECK(!strcmp(name, "ZyperOS 7F2A"));
	handname_make("Pix\tel", "7F2A", name, sizeof name);
	CHECK(!strcmp(name, "ZyperOS 7F2A"));
	/* No model, a longer tail, a lower-case one, no space, a tab, a model
	 * too long: no handheld's */
	CHECK(!handname_ok("7F2A") && !handname_ok(" 7F2A") && !handname_ok("") && !handname_ok(NULL));
	CHECK(!handname_ok("Pixel 2 7F2A9") && !handname_ok("Pixel 2 7f2a") && !handname_ok("Brick7F2A"));
	CHECK(!handname_ok("Bri\tck 7F2A") && !handname_ok("ABCDEFGHIJKLMNO 7F2A") && !handname_ok("Home"));
	/* This handheld's own, as its profile and its radio say it */
	address("00:c0:ca:b1:7f:2a\n");
	handname_start("Pixel 2", "pixel2-4f2a");
	CHECK(!strcmp(handname(), "Pixel 2 7F2A"));
	remove(WLAN_ADDRESS);         /* no adapter: the end of its name on the cable */
	handname_start("Pixel 2", "pixel2-4f2a");
	CHECK(!strcmp(handname(), "Pixel 2 4F2A"));
}

static void typed(void)
{
	char p1[16], p2[16];

	/* A code as typed, as the host made it: four digits */
	CHECK(ownnet_code_typed("4821", p1, sizeof p1) && !strcmp(p1, "4821"));
	CHECK(ownnet_code_typed("48 21", p1, sizeof p1) && !strcmp(p1, "4821"));
	CHECK(ownnet_code_typed("0093", p1, sizeof p1) && !strcmp(p1, "0093"));
	CHECK(!ownnet_code_typed("482", p1, sizeof p1) && !p1[0]);
	CHECK(!ownnet_code_typed("48210", p1, sizeof p1));
	CHECK(!ownnet_code_typed("48a1", p1, sizeof p1));
	CHECK(!ownnet_code_typed("", p1, sizeof p1));
	CHECK(!ownnet_code_typed(NULL, p1, sizeof p1));
	CHECK(!ownnet_code_typed("4821", p2, 4));
	/* The network's password from the code alone, eight characters at least
	 * as WPA2 wants, and another for every code */
	ownnet_pass("4821", p1, sizeof p1);
	ownnet_pass("4822", p2, sizeof p2);
	CHECK(!strcmp(p1, "zyperlink4821") && strlen(p1) >= 8 && strcmp(p1, p2));
}

static void nets(void)
{
	CHECK(ownnet_same("10.42.1.23", "10.42.1.1"));
	CHECK(!ownnet_same("192.168.1.23", "10.42.1.1"));
	CHECK(!ownnet_same("10.42.2.23", "10.42.1.1"));
	CHECK(!ownnet_same("", "10.42.1.1") && !ownnet_same(NULL, "10.42.1.1"));
	CHECK(!ownnet_same("10.42.1", "10.42.1.1") && !ownnet_same("10.42.1.1.5", "10.42.1.1"));
	CHECK(!ownnet_same("10.42.1.256", "10.42.1.1") && !ownnet_same("10.42.1.1 ", "10.42.1.1"));
}

/* The real codes: four digits each, and every first digit about as often as the
 * others (each 10% of 20000 draws, within 1.5%) */
static void codes(void)
{
	int first[10] = { 0 }, k, d, same = 0;
	char c[8], last[8] = "";

	for (k = 0; k < 20000; k++) {
		CHECK(ownnet_code(c, sizeof c));
		CHECK(strlen(c) == 4 && strspn(c, "0123456789") == 4);
		first[c[0] - '0']++;
		if (!strcmp(c, last)) same++;
		snprintf(last, sizeof last, "%s", c);
	}
	for (d = 0; d < 10; d++) CHECK(first[d] > 1700 && first[d] < 2300);
	CHECK(same < 20);
	CHECK(!ownnet_code(c, 4));
}

/* src/wifi.c's reading of wpa_cli's scan_results: the Wi-Fi screen's
 * list one row a name, the Link Cable's one row a radio */
static void scan_lines(void)
{
	static const char RESULTS[] =
		"bssid / frequency / signal level / flags / ssid\n"
		"a4:2b:b0:11:22:33\t2437\t-61\t[WPA2-PSK-CCMP][ESS]\tHome\n"
		"02:1a:11:f0:be:ef\t2412\t-48\t[WPA2-PSK-CCMP][ESS]\tZyperOS-Share-Brick BEEF\n"
		"a4:2b:b0:11:22:34\t5180\t-52\t[WPA2-PSK-CCMP][ESS]\tHome\n"
		"02:1a:11:c4:be:ef\t2412\t-70\t[WPA2-PSK-CCMP][ESS]\tZyperOS-Share-Brick BEEF\n"
		"02:1a:11:c4:be:ef\t2412\t-66\t[WPA2-PSK-CCMP][ESS]\tZyperOS-Share-Brick BEEF\n"
		"02:1a:11:00:7f:2a\t2412\t-40\t[WPA2-PSK-CCMP][ESS]\tZyperOS-7F2A\n"
		"0e:00:00:00:00:01\t2462\t-80\t[ESS]\t\n"
		"nonsense\t2412\t-75\t[WPA2-PSK-CCMP][ESS]\tZyperOS-Share-Pixel 2 0C11\n";
	char buf[sizeof RESULTS], known[1][WIFI_SSID_MAX] = { "Home" };
	wifi_net out[WIFI_MAX_NETS];
	int n;

	/* The Wi-Fi screen's: one row a name, the strongest radio's */
	memcpy(buf, RESULTS, sizeof buf);
	n = wifi_scan_parse(buf, known, 1, NULL, out, WIFI_MAX_NETS);
	CHECK(n == 4);
	CHECK(n == 4 && !strcmp(out[0].ssid, "ZyperOS-7F2A") && !strcmp(out[1].ssid, "ZyperOS-Share-Brick BEEF") &&
	      !strcmp(out[2].ssid, "Home") && !strcmp(out[3].ssid, "ZyperOS-Share-Pixel 2 0C11"));
	CHECK(n == 4 && out[1].signal == -48 && !strcmp(out[1].bssid, "02:1a:11:f0:be:ef"));
	CHECK(n == 4 && out[2].known && out[2].signal == -52 && !strcmp(out[2].bssid, "a4:2b:b0:11:22:34"));
	CHECK(out[2].mhz == 5180 && out[2].bands == (WIFI_24 | WIFI_5));
	CHECK(wifi_band(2412) == WIFI_24 && wifi_band(5825) == WIFI_5 &&
	      wifi_band(5955) == WIFI_6 && wifi_band(0) == 0);
	CHECK(n == 4 && !out[3].bssid[0] && out[3].secured && !out[1].known);
	/* Share Games' and a match's: its networks alone, one row a radio */
	memcpy(buf, RESULTS, sizeof buf);
	n = wifi_scan_parse(buf, NULL, 0, "ZyperOS-Share-", out, WIFI_MAX_NETS);
	CHECK(n == 3);
	CHECK(n == 3 && !strcmp(out[0].bssid, "02:1a:11:f0:be:ef") && out[0].signal == -48);
	CHECK(n == 3 && !strcmp(out[1].bssid, "02:1a:11:c4:be:ef") && out[1].signal == -66 &&
	      !strcmp(out[1].ssid, "ZyperOS-Share-Brick BEEF"));
	CHECK(n == 3 && !strcmp(out[2].ssid, "ZyperOS-Share-Pixel 2 0C11") && !out[2].bssid[0]);
	{
		char mixed[] =
			"02:00:00:00:00:01\t2437\t-50\t[ESS]\tMixed\n"
			"02:00:00:00:00:02\t5240\t-34\t[WPA2-PSK-CCMP][ESS]\tMixed\n"
			"02:00:00:00:00:03\t5200\t-36\t[ESS]\tOnly5\n";
		char freqs[256], caps[] = "Mode[G] Channels:\n 1 = 2412 MHz\nMode[A] Channels:\n"
			" 36 = 5180 MHz\n 52 = 5260 MHz (NO_IR) (DFS)\n 1 = 5955 MHz\n";
		CHECK(wifi_scan_parse(mixed, NULL, 0, NULL, out, WIFI_MAX_NETS) == 2);
		CHECK(out[0].secured && out[0].signal == -34 && out[0].mhz == 5240 &&
		      out[0].bands == WIFI_5 && !strcmp(out[0].bssid, "02:00:00:00:00:02"));
		CHECK(!out[1].secured && out[1].bands == WIFI_5);
		CHECK(wifi_freq_list(caps, WIFI_24, freqs, sizeof freqs) && !strcmp(freqs, "2412"));
		CHECK(wifi_freq_list(caps, WIFI_5, freqs, sizeof freqs) && !strcmp(freqs, "5180 5260"));
		CHECK(!wifi_freq_list(" 1 = 2412 MHz\n", WIFI_5, freqs, sizeof freqs));
		CHECK(!wifi_freq_list(" 36 = 5180 MHz\n", WIFI_24, freqs, sizeof freqs));
		CHECK(!wifi_freq_list(caps, WIFI_5, freqs, 5));
		CHECK(!wifi_freq_list(caps, WIFI_AUTO, freqs, sizeof freqs));
	}
	/* An address read whole, or not at all */
	CHECK(wifi_bssid_ok("02:1a:11:f0:be:ef") && wifi_bssid_ok("02:1A:11:F0:BE:EF"));
	CHECK(!wifi_bssid_ok("02:1a:11:f0:be") && !wifi_bssid_ok("02-1a-11-f0-be-ef") &&
	      !wifi_bssid_ok("02:1a:11:f0:be:eg") && !wifi_bssid_ok("02:1a:11:f0:be:ef0") && !wifi_bssid_ok(NULL));
}

int main(void)
{
	rejoining();
	names();
	typed();
	nets();
	codes();
	scan_lines();
	if (fails) { printf("ownnet: %d failed\n", fails); return 1; }
	printf("ownnet: ok\n");
	return 0;
}
