/* SPDX-License-Identifier: GPL-3.0-only */
/* The Link Cable's launcher side (src/zypernet/launcher/link.c): its names, its
 * code, and its start, its end and its failures on each side, on fakes. Every
 * process, network and protocol action that it takes is one of link_ops, so the
 * fakes write each down and the checks read them back: the hotspot, the scan
 * and the join, the cable's port, ZyperNet's program, the game's connection.
 * The program itself is tools/zypernet/cable-check.py's. No SDL, no Diatom, no
 * network. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../src/hotspot.h"
#include "../src/ownnet.h"
#include "../src/wifi.h"
#include "../src/wifinow.h"
#include "../src/zypernet/launcher/link.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* ---- the fakes ------------------------------------------------------------ */

#define LOG_MAX 96
static char     g_log[LOG_MAX][320];
static int      g_nlog;
static unsigned g_clock = 1000;
static int      g_hs = HOTSPOT_STARTING;
static bool     g_core_ok = true, g_meet_ok = true, g_hotspot_ok = true, g_scan_ok = true;
static int      g_scan_state;                 /* what scan_poll says */
static const char *g_scan[8];                 /* what scan_take gives: names */
static const char *g_radio[8];                /* ...and radios, NULL for none */
static int      g_nscan;
static int      g_join;                       /* what join_poll says */
/* ZyperNet's program and the other handheld: whether it came, who it is, and how
 * long ago it was last there */
static link_met g_met = LINK_MEETING;
static char     g_met_name[LINK_NAME_MAX];
static int      g_heard;

static void say(const char *fmt, ...)
{
	va_list ap;

	if (g_nlog >= LOG_MAX) return;
	va_start(ap, fmt);
	vsnprintf(g_log[g_nlog++], sizeof g_log[0], fmt, ap);
	va_end(ap);
}

static void reset_log(void) { g_nlog = 0; }

/* How many lines of the log start with `prefix` */
static int logged(const char *prefix)
{
	int i, n = 0;

	for (i = 0; i < g_nlog; i++)
		if (!strncmp(g_log[i], prefix, strlen(prefix))) n++;
	return n;
}

/* The index of the first line that is `line`, -1 for none */
static int at(const char *line)
{
	int i;

	for (i = 0; i < g_nlog; i++)
		if (!strcmp(g_log[i], line)) return i;
	return -1;
}

static bool f_core(bool on) { say("core %s", on ? "on" : "off"); return g_core_ok; }
/* The kernel's random, as the device's op takes it: a new code each time */
static int  g_codes;
static bool g_code_ok = true;
static bool f_code(char *out, unsigned n)
{
	static const char *const CODES[] = { "4821", "0093", "7310" };

	if (!g_code_ok) return false;
	snprintf(out, n, "%s", CODES[g_codes++ % 3]);
	return true;
}
static bool f_hs_start(const char *ssid, const char *pass) { say("hotspot %s %s", ssid, pass); return g_hotspot_ok; }
static int  f_hs_poll(void) { return g_hs; }
static void f_hs_stop(void) { say("hotspot stop"); }
static bool f_scan_start(void) { say("scan"); return g_scan_ok; }
static int  f_scan_poll(void) { return g_scan_state; }
static int  f_scan_take(link_heard *out, int max)
{
	int i;

	for (i = 0; i < g_nscan && i < max; i++) {
		snprintf(out[i].ssid, LINK_SSID_MAX, "%s", g_scan[i]);
		snprintf(out[i].bssid, LINK_BSSID_MAX, "%s", g_radio[i] ? g_radio[i] : "");
	}
	return i;
}
/* The host's network's password: a join with another never associates, as
 * hostapd turns it down */
static const char *g_host_wpa = "zyperlink7310";
static bool g_wrong_pass;
static bool f_join_start(const char *ssid, const char *bssid, const char *pass)
{
	say("join %s %s", ssid, pass);
	if (bssid && *bssid) say("join radio %s", bssid);
	g_wrong_pass = strcmp(pass, g_host_wpa) != 0;
	return true;
}
static const char *g_join_addr = "10.42.1.23";
static int  f_join_poll(char *addr, unsigned n)
{
	if (g_wrong_pass) return 0;
	if (g_join > 0) snprintf(addr, n, "%s", g_join_addr);
	return g_join;
}
static void f_join_end(void) { say("join end"); }
static bool f_meet(const char *own, const char *host, const char *name, const char *game)
{
	say("meet %s%s%s as %s, %s", own, host ? " for " : "", host ? host : "", name, game);
	g_met = LINK_MEETING;
	g_heard = 0;
	return g_meet_ok;
}
static link_met f_meet_poll(char *name, unsigned namen, char *game, unsigned gamen)
{
	if (g_met == LINK_MET) {
		snprintf(name, namen, "%s", g_met_name);
		snprintf(game, gamen, "Tetris");
	}
	return g_met;
}
static int  f_heard(void) { return g_heard; }
static void f_cut(void) { say("cut"); }
/* The next g_not_here looks find no such address, as the cable's gadget before
 * its own comes */
static int  g_not_here;
static bool f_here(const char *addr)
{
	if (g_not_here > 0) {
		g_not_here--;
		say("not here %s", addr);
		return false;
	}
	return true;
}
/* The cable: the gadget, and the port asked to be the host */
static bool g_cable_up_ok = true, g_cable_host_ok = true;
/* Each handheld's own block on its cable (src/cableid.h): the test serial's
 * host at its first address, its udhcpd's lease (the joiner's) at the
 * second; and another unit's, for a host that is not that one */
#define HOST_A  "10.42.99.45"
#define LEASE_A "10.42.99.46"
#define HOST_B  "10.42.68.77"
#define LEASE_B "10.42.68.78"
static int  g_cable_net;                     /* what cable_join_poll says */
static const char *g_cable_addr = LEASE_A;   /* the joiner's lease */
static const char *g_cable_host = HOST_A;    /* its other end, as the interface says */
static bool f_cable_host_up(void) { say("cable gadget"); return g_cable_up_ok; }
static void f_cable_host_down(void) { say("cable gadget off"); }
static bool f_cable_join_start(void) { say("cable port host"); return g_cable_host_ok; }
static int  f_cable_join_poll(char *addr, unsigned n, char *host, unsigned hn)
{
	if (g_cable_net > 0) {
		snprintf(addr, n, "%s", g_cable_addr);
		snprintf(host, hn, "%s", g_cable_host);
	}
	return g_cable_net;
}
static void f_cable_join_end(void) { say("cable port end"); }
static unsigned f_now(void) { return g_clock; }
static void f_notice(link_news what, const char *peer)
{
	say("notice %s %s", what == LINK_NEWS_LINKED ? "linked" : what == LINK_NEWS_LOST ? "lost" : "left", peer);
}
/* The cable out (what cable_out says), and which end asked */
static bool g_cable_gone;
static bool f_cable_out(bool host)
{
	if (g_cable_gone) say("cable out %s", host ? "host" : "joiner");
	return g_cable_gone;
}
static const link_ops FAKE = {
	f_code, f_hs_start, f_hs_poll, f_hs_stop,
	f_scan_start, f_scan_poll, f_scan_take,
	f_join_start, f_join_poll, f_join_end,
	f_meet, f_meet_poll, f_core, f_heard, f_cut,
	f_cable_host_up, f_cable_host_down, f_cable_join_start, f_cable_join_poll, f_cable_join_end,
	f_now, f_notice, f_cable_out, f_here,
};

/* The other handheld is there: what ZyperNet's program says at its next poll */
static void comes(const char *name)
{
	g_met = LINK_MET;
	snprintf(g_met_name, sizeof g_met_name, "%s", name);
}

/* Time on, `ms` in ticks of 100 */
static void run(unsigned ms)
{
	unsigned t;

	for (t = 0; t < ms; t += 100) {
		g_clock += 100;
		link_tick(g_clock);
	}
}

/* The `i`th host chosen on the list and its code typed, as the page does */
static bool pick(int i, const char *typed)
{
	return link_join_choose(i) && link_join_pick(typed);
}

/* ---- the pure parts -------------------------------------------------------- */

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

static void offered(void)
{
	CHECK(link_offered("gambatte", true));
	CHECK(!link_offered("gambatte", false));
	CHECK(!link_offered("mgba", true));
	CHECK(!link_offered(NULL, true));
	/* The Game Boy's and the Game Boy Color's shelves offer it whichever
	 * core the game runs on (2026-11-27); a shelf without Gambatte never */
	CHECK(link_offered("mgba,gambatte", true));
	CHECK(link_offered("gambatte, mgba", true));
	CHECK(!link_offered("mgba,gambatte_x", true) && !link_offered("mgba,sameboy", true));
	CHECK(!link_offered("mgba,gambatte", false));
	CHECK(link_on_core("gambatte") && !link_on_core("mgba") && !link_on_core(NULL));
}

static void names(void)
{
	char tail[5], s[40], name[32], p1[16], p2[16];

	link_tail("00:c0:ca:b1:7f:2a", tail);
	CHECK(!strcmp(tail, "7F2A"));
	link_tail("00:c0:ca:b1:7f", tail);
	CHECK(!strcmp(tail, "0000"));
	link_tail(NULL, tail);
	CHECK(!strcmp(tail, "0000"));
	link_tail("00:c0:ca:b1:zz:2a", tail);
	CHECK(!strcmp(tail, "0000"));
	/* No adapter (the cable): the serial names it, never "Pixel 2 0000" */
	{
		char m[24];

		CHECK(link_mac_or_serial("00:c0:ca:b1:7f:2a\n", "0x1234abcd", m, sizeof m) &&
		      !strcmp(m, "00:c0:ca:b1:7f:2a"));
		CHECK(link_mac_or_serial("", "0x8a6f1C2D\n", m, sizeof m) && !strcmp(m, "00:00:00:00:1c:2d"));
		link_tail(m, tail);
		CHECK(!strcmp(tail, "1C2D"));
		CHECK(link_mac_or_serial(NULL, "b0e3f00d9c41a7e2", m, sizeof m) && !strcmp(m, "00:00:00:00:a7:e2"));
		CHECK(!link_mac_or_serial(NULL, "0x1c2", m, sizeof m) && !m[0]);
		CHECK(!link_mac_or_serial(NULL, "", m, sizeof m) && !link_mac_or_serial(NULL, NULL, m, sizeof m));
		link_use(NULL, "00:00:00:00:1c:2d");
		CHECK(!strcmp(link_self_name(), "Pixel 2 1C2D"));
		link_use(NULL, "00:c0:ca:b1:7f:2a");
	}
	/* The model in the name and in the network's, so a joiner lists a
	 * Brick as a Brick (1.1.1): "Pixel 2 7F2A" on ZyperOS-Link-Pixel 2 7F2A */
	link_name("Pixel 2", "7F2A", name, sizeof name);
	CHECK(!strcmp(name, "Pixel 2 7F2A"));
	link_ssid(name, s, sizeof s);
	CHECK(!strcmp(s, "ZyperOS-Link-Pixel 2 7F2A"));
	CHECK(link_name_of_ssid("ZyperOS-Link-Pixel 2 7F2A", name, sizeof name) && !strcmp(name, "Pixel 2 7F2A"));
	link_name("Brick", "0C11", name, sizeof name);
	CHECK(!strcmp(name, "Brick 0C11"));
	CHECK(link_name_of_ssid("ZyperOS-Link-Brick 0C11", name, sizeof name) && !strcmp(name, "Brick 0C11"));
	/* The longest model there is still fits WPA2's 32 */
	link_name("Smart Pro", "7F2A", name, sizeof name);
	link_ssid(name, s, sizeof s);
	CHECK(!strcmp(s, "ZyperOS-Link-Smart Pro 7F2A") && strlen(s) <= 32);
	CHECK(link_name_of_ssid(s, name, sizeof name) && !strcmp(name, "Smart Pro 7F2A"));
	{
		char m15[LINK_MODEL_MAX + 2];

		memset(m15, 'M', sizeof m15 - 1);
		m15[sizeof m15 - 1] = '\0';
		link_name("ABCDEFGHIJKLMN", "7F2A", name, sizeof name);
		link_ssid(name, s, sizeof s);
		CHECK(strlen(s) <= 32 && link_name_of_ssid(s, name, sizeof name));
		/* A model of none, too long or with a tab: "ZyperOS" */
		link_name(m15, "7F2A", name, sizeof name);
		CHECK(!strcmp(name, "ZyperOS 7F2A"));
		link_name(NULL, "7F2A", name, sizeof name);
		CHECK(!strcmp(name, "ZyperOS 7F2A"));
		link_name("Pix\tel", "7F2A", name, sizeof name);
		CHECK(!strcmp(name, "ZyperOS 7F2A"));
	}
	/* File Transfer's network, a home's, one with no model, a longer tail,
	 * a lower-case one, no space, a tab: no host */
	CHECK(!link_name_of_ssid("ZyperOS-7F2A", name, sizeof name));
	CHECK(!link_name_of_ssid("ZyperOS-Link-7F2A", name, sizeof name));
	CHECK(!link_name_of_ssid("ZyperOS-Link- 7F2A", name, sizeof name));
	CHECK(!link_name_of_ssid("ZyperOS-Link-Pixel 2 7F2A9", name, sizeof name));
	CHECK(!link_name_of_ssid("ZyperOS-Link-Pixel 2 7f2a", name, sizeof name));
	CHECK(!link_name_of_ssid("ZyperOS-Link-Brick7F2A", name, sizeof name));
	CHECK(!link_name_of_ssid("ZyperOS-Link-Bri\tck 7F2A", name, sizeof name));
	CHECK(!link_name_of_ssid("ZyperOS-Link-ABCDEFGHIJKLMNO 7F2A", name, sizeof name));
	CHECK(!link_name_of_ssid("Home", name, sizeof name));
	CHECK(!link_name_of_ssid(NULL, name, sizeof name));
	/* This handheld's model, said by its profile: a Brick names itself
	 * and its network so, and the Pixel 2 again after */
	link_use_model("Brick");
	CHECK(!strcmp(link_self_name(), "Brick 7F2A"));
	link_use_model("Pixel 2");
	CHECK(!strcmp(link_self_name(), "Pixel 2 7F2A"));
	/* A code as typed, as the host made it: four digits */
	CHECK(link_code_typed("4821", p1, sizeof p1) && !strcmp(p1, "4821"));
	CHECK(link_code_typed("48 21", p1, sizeof p1) && !strcmp(p1, "4821"));
	CHECK(link_code_typed("0093", p1, sizeof p1) && !strcmp(p1, "0093"));
	CHECK(!link_code_typed("482", p1, sizeof p1) && !p1[0]);
	CHECK(!link_code_typed("48210", p1, sizeof p1));
	CHECK(!link_code_typed("48a1", p1, sizeof p1));
	CHECK(!link_code_typed("", p1, sizeof p1));
	CHECK(!link_code_typed(NULL, p1, sizeof p1));
	CHECK(!link_code_typed("4821", p2, 4));
	/* The network's password from the code alone, eight characters at least
	 * as WPA2 wants, and another for every code */
	link_passphrase("4821", p1, sizeof p1);
	link_passphrase("4822", p2, sizeof p2);
	CHECK(!strcmp(p1, "zyperlink4821") && strlen(p1) >= 8 && strcmp(p1, p2));
}

static void nets(void)
{
	CHECK(link_same_net("10.42.1.23", "10.42.1.1"));
	CHECK(!link_same_net("192.168.1.23", "10.42.1.1"));
	CHECK(!link_same_net("10.42.2.23", "10.42.1.1"));
	CHECK(!link_same_net("", "10.42.1.1") && !link_same_net(NULL, "10.42.1.1"));
	CHECK(!link_same_net("10.42.1", "10.42.1.1") && !link_same_net("10.42.1.1.5", "10.42.1.1"));
	CHECK(!link_same_net("10.42.1.256", "10.42.1.1") && !link_same_net("10.42.1.1 ", "10.42.1.1"));
}

/* ---- each side ------------------------------------------------------------- */

static void host_side(void)
{
	char pass[16];

	link_stop();
	reset_log();
	g_hs = HOTSPOT_STARTING;
	/* The code is the kernel's random, new each time it hosts under the
	 * same name, never one the name makes (the security review's finding:
	 * the first one was made from the name, so anyone could) */
	g_codes = 0;
	CHECK(link_host("Tetris"));
	CHECK(at("hotspot ZyperOS-Link-Pixel 2 7F2A zyperlink4821") == 0);
	CHECK(!strcmp(link_code(), "4821"));
	link_stop();
	CHECK(!strcmp(link_code(), ""));
	reset_log();
	CHECK(link_host("Tetris"));
	CHECK(at("hotspot ZyperOS-Link-Pixel 2 7F2A zyperlink0093") == 0);
	snprintf(pass, sizeof pass, "%s", link_code());
	CHECK(!strcmp(pass, "0093"));
	/* The radio is the link's while it hosts: nothing else listens there */
	CHECK(link_holds_radio());
	CHECK(link_private_network());
	CHECK(link_state_now() == LINK_HOST_STARTING);
	/* No program before the network is up */
	run(500);
	CHECK(logged("meet") == 0);
	g_hs = HOTSPOT_UP;
	run(100);
	/* It waits at the link's own address alone, and for nobody by name */
	CHECK(at("meet 10.42.1.1 as Pixel 2 7F2A, Tetris") >= 0);
	CHECK(link_state_now() == LINK_HOST_WAITING);
	/* Nothing to the game until the other one is there */
	run(2000);
	CHECK(logged("core") == 0 && logged("meet") == 1);
	comes("Pixel 2 0C11");
	run(100);
	CHECK(link_state_now() == LINK_LINKED);
	CHECK(logged("core") == 1 && at("core on") >= 0);
	CHECK(at("notice linked Pixel 2 0C11") > at("core on"));
	CHECK(!strcmp(link_peer_name(), "Pixel 2 0C11"));
	/* Linked for as long as the other one is heard within six seconds,
	 * whatever its game does */
	reset_log();
	run(5000);
	g_heard = 5900;
	run(1000);
	CHECK(link_state_now() == LINK_LINKED && g_nlog == 0);
	/* Six seconds of nothing is a lost link, said once, and the connection
	 * cut: a core waiting in its read on the other one is let go now, as it
	 * has no wait of its own. The game's link stays on: off, the game read
	 * 0xFF from the other one gone; on, the core holds its game at the
	 * link's end and the player chooses what next (link_lost_ask) */
	g_heard = 6000;
	run(100);
	CHECK(link_state_now() == LINK_LOST);
	CHECK(logged("core") == 0);
	CHECK(logged("notice lost Pixel 2 0C11") == 1);
	CHECK(logged("cut") == 1);
	run(3000);
	CHECK(logged("notice") == 1 && logged("cut") == 1);
	CHECK(logged("core") == 0);
	/* The stop (Keep Playing, or the game's end): the hotspot down, and
	 * the game's link off now, a Game Boy with no cable */
	reset_log();
	link_stop();
	CHECK(at("hotspot stop") >= 0);
	CHECK(logged("core") == 1 && at("core off") >= 0);
	CHECK(link_state_now() == LINK_OFF);
	/* A second stop does nothing */
	reset_log();
	link_stop();
	CHECK(g_nlog == 0);
}

static void host_failures(void)
{
	/* No randomness, no code: no network made */
	link_stop();
	reset_log();
	g_code_ok = false;
	CHECK(!link_host("Tetris"));
	CHECK(link_failure_now() == LINK_FAIL_NETWORK && logged("hotspot ") == 0);
	g_code_ok = true;
	link_stop();
	reset_log();
	g_hotspot_ok = false;
	CHECK(!link_host("Tetris"));
	CHECK(link_state_now() == LINK_FAILED && link_failure_now() == LINK_FAIL_NETWORK);
	link_stop();
	CHECK(at("hotspot stop") >= 0);
	g_hotspot_ok = true;

	g_hs = HOTSPOT_STARTING;
	link_host("Tetris");
	g_hs = HOTSPOT_FAILED;
	run(100);
	CHECK(link_failure_now() == LINK_FAIL_NETWORK);
	link_stop();

	/* The program does not start, or ends before anybody came */
	g_hs = HOTSPOT_UP;
	g_meet_ok = false;
	link_host("Tetris");
	run(100);
	CHECK(link_failure_now() == LINK_FAIL_NETWORK);
	g_meet_ok = true;
	link_stop();
	link_host("Tetris");
	run(100);
	g_met = LINK_UNMET;
	run(100);
	CHECK(link_failure_now() == LINK_FAIL_NETWORK && logged("core") == 0);
	link_stop();
	/* The other one's ZyperNet is another version's: it is said */
	link_host("Tetris");
	run(100);
	g_met = LINK_OTHER_VERSION;
	run(100);
	CHECK(link_failure_now() == LINK_FAIL_VERSION && logged("core") == 0);
	link_stop();

	/* The game refusing the connection: failed, the other one let go, and
	 * nothing linked said */
	link_host("Tetris");
	run(100);
	g_core_ok = false;
	reset_log();
	comes("Pixel 2 0C11");
	run(100);
	CHECK(link_failure_now() == LINK_FAIL_GAME);
	CHECK(logged("notice") == 0 && logged("cut") == 1);
	g_core_ok = true;
	link_stop();
	CHECK(logged("cut") == 1 && logged("core off") == 0);

	/* The hotspot going away while it waits, and while linked */
	link_host("Tetris");
	run(100);
	g_hs = HOTSPOT_FAILED;
	run(100);
	CHECK(link_failure_now() == LINK_FAIL_NETWORK);
	link_stop();
	g_hs = HOTSPOT_UP;
	link_host("Tetris");
	run(100);
	comes("Pixel 2 0C11");
	run(100);
	CHECK(link_state_now() == LINK_LINKED);
	reset_log();
	g_hs = HOTSPOT_FAILED;
	run(100);
	CHECK(link_state_now() == LINK_LOST && logged("cut") == 1);
	link_stop();
	g_hs = HOTSPOT_UP;

	/* The other one closed the connection: it left. The connection broke, or
	 * this handheld's address went: lost */
	link_host("Tetris");
	run(100);
	comes("Pixel 2 0C11");
	run(100);
	g_heard = LINK_CLOSED;
	run(100);
	CHECK(link_state_now() == LINK_LOST && at("notice left Pixel 2 0C11") >= 0);
	link_stop();
	link_host("Tetris");
	run(100);
	comes("Pixel 2 0C11");
	run(100);
	reset_log();
	g_heard = LINK_BROKEN;
	run(100);
	CHECK(link_state_now() == LINK_LOST && at("notice lost Pixel 2 0C11") >= 0);
	link_stop();
	/* The core read the link's end first: lost at once, as left, and once.
	 * Nothing at all when no link is on */
	link_host("Tetris");
	run(100);
	comes("Pixel 2 0C11");
	run(100);
	reset_log();
	link_ended();
	CHECK(link_state_now() == LINK_LOST && logged("notice left") == 1 && logged("cut") == 1);
	link_ended();
	run(1000);
	CHECK(logged("notice") == 1);
	link_stop();
	reset_log();
	link_ended();
	CHECK(g_nlog == 0 && link_state_now() == LINK_OFF);
}

static void join_side(void)
{
	/* A Pixel 2 and a Brick hosting, File Transfer's, a home's (this
	 * handheld's own network is never in its scan: same_name) */
	static const char *seen[] = { "Home", "ZyperOS-Link-Pixel 2 0C11", "ZyperOS-7F2A", "ZyperOS-Link-Pixel 2 0C11",
	                              "ZyperOS-Link-Brick BEEF" };
	char want[96], pass[16];
	int i;

	link_stop();
	reset_log();
	for (i = 0; i < 5; i++) g_scan[i] = seen[i];
	g_nscan = 5;
	g_scan_state = 0;
	CHECK(link_join_look("Tetris DX"));
	CHECK(link_state_now() == LINK_JOIN_LOOKING && !link_scanned());
	run(300);
	CHECK(link_host_count() == 0);
	g_scan_state = 1;
	run(100);
	/* The links' networks once each, not File Transfer's, not a home's */
	CHECK(link_scanned());
	CHECK(link_host_count() == 2);
	CHECK(!strcmp(link_host_name(0), "Pixel 2 0C11"));
	CHECK(!strcmp(link_host_name(1), "Brick BEEF"));
	/* Scanned again while it is looked at */
	reset_log();
	run(3100);
	CHECK(logged("scan") >= 1);
	CHECK(!pick(5, "7310"));
	CHECK(link_holds_radio());
	CHECK(!link_private_network());  /* scanning leaves the current Wi-Fi in place */
	/* The code as the player typed it, as the host made it */
	CHECK(pick(0, "73 10"));
	CHECK(link_private_network());
	snprintf(pass, sizeof pass, "%s", "zyperlink7310");
	snprintf(want, sizeof want, "join ZyperOS-Link-Pixel 2 0C11 %s", pass);
	CHECK(at(want) >= 0);
	CHECK(link_state_now() == LINK_JOIN_JOINING && !strcmp(link_joining_name(), "Pixel 2 0C11"));
	/* Nothing asked before an address, nor with the last network's still on */
	g_join = 0;
	reset_log();
	run(2000);
	g_join = 1;
	g_join_addr = "192.168.1.40";
	run(500);
	CHECK(logged("meet") == 0);
	CHECK(link_state_now() == LINK_JOIN_JOINING);
	g_join_addr = "10.42.1.23";
	run(100);
	CHECK(link_state_now() == LINK_JOIN_ASKING);
	/* The host's address asked, from this one's own on its network */
	CHECK(at("meet 10.42.1.23 for 10.42.1.1 as Pixel 2 7F2A, Tetris DX") >= 0);
	run(1000);
	CHECK(logged("meet") == 1 && logged("core") == 0);
	CHECK(link_state_now() == LINK_JOIN_ASKING && !strcmp(link_peer_name(), "Pixel 2 0C11"));
	comes("Pixel 2 0C11");
	run(100);
	CHECK(link_state_now() == LINK_LINKED);
	CHECK(!strcmp(link_peer_name(), "Pixel 2 0C11"));
	CHECK(logged("core") == 1 && at("core on") >= 0);
	CHECK(logged("notice linked Pixel 2 0C11") == 1);
	/* The host left: said once, and cut, the game's link on (the core holds
	 * its game) until the stop turns it off */
	reset_log();
	g_heard = LINK_CLOSED;
	run(100);
	CHECK(link_state_now() == LINK_LOST);
	CHECK(logged("notice left Pixel 2 0C11") == 1);
	CHECK(logged("core") == 0);
	CHECK(logged("cut") == 1);
	reset_log();
	link_stop();
	CHECK(at("join end") >= 0 && logged("hotspot") == 0);
	CHECK(at("core off") >= 0);
}

static void join_failures(void)
{
	link_stop();
	g_scan_ok = false;
	CHECK(!link_join_look("Tetris"));
	CHECK(link_failure_now() == LINK_FAIL_NETWORK);
	link_stop();
	g_scan_ok = true;
	/* One that waited for Wi-Fi's own turn: looking all that time, and the
	 * same words when it would not start then */
	g_scan_state = 0;
	CHECK(link_join_look("Tetris"));
	run(20000);
	CHECK(link_state_now() == LINK_JOIN_LOOKING);
	g_scan_state = LINK_SCAN_REFUSED;
	run(100);
	CHECK(link_state_now() == LINK_FAILED && link_failure_now() == LINK_FAIL_NETWORK);
	link_stop();
	/* and a later one of the list's leaves the list, and is tried again */
	g_scan_state = 1;
	link_join_look("Tetris");
	run(100);
	g_scan_state = LINK_SCAN_REFUSED;
	run(10000);
	CHECK(link_state_now() == LINK_JOIN_LOOKING);
	link_stop();

	/* A scan alone owes the radio back as it was too */
	g_scan_state = 1;
	link_join_look("Tetris");
	run(100);
	reset_log();
	link_stop();
	CHECK(at("join end") >= 0);

	/* What was typed is no code: nothing joined */
	g_scan_state = 1;
	link_join_look("Tetris");
	run(100);
	reset_log();
	CHECK(!pick(0, "731"));
	CHECK(link_failure_now() == LINK_FAIL_CODE);
	CHECK(logged("join ") == 0);
	link_stop();

	/* A wrong code joins nothing: the host's network turns it down, nobody
	 * is asked, nothing goes to the game, and it fails as a join */
	link_join_look("Tetris");
	run(100);
	reset_log();
	pick(0, "1234");
	g_join = 1;
	run(30000);
	CHECK(link_failure_now() == LINK_FAIL_JOIN);
	CHECK(logged("meet") == 0 && logged("core") == 0);
	reset_log();
	link_stop();
	CHECK(at("join end") >= 0);

	/* The network never joins */
	link_join_look("Tetris");
	run(100);
	pick(0, "7310");
	g_join = 0;
	run(30000);
	CHECK(link_failure_now() == LINK_FAIL_JOIN);
	reset_log();
	link_stop();
	CHECK(at("join end") >= 0);

	/* On it, and nobody answers in ten seconds */
	link_join_look("Tetris");
	run(100);
	pick(0, "7310");
	g_join = 1;
	run(9500);
	CHECK(link_state_now() == LINK_JOIN_ASKING);
	run(700);
	CHECK(link_failure_now() == LINK_FAIL_ANSWER);
	link_stop();

	/* Its ZyperNet is another version's, or this one's would not start, or
	 * ended */
	link_join_look("Tetris");
	run(100);
	pick(0, "7310");
	run(100);
	reset_log();
	g_met = LINK_OTHER_VERSION;
	run(100);
	CHECK(link_failure_now() == LINK_FAIL_VERSION);
	CHECK(logged("core") == 0);
	link_stop();
	link_join_look("Tetris");
	run(100);
	pick(0, "7310");
	run(100);
	g_met = LINK_UNMET;
	run(100);
	CHECK(link_failure_now() == LINK_FAIL_NETWORK);
	link_stop();
	g_meet_ok = false;
	link_join_look("Tetris");
	run(100);
	pick(0, "7310");
	run(100);
	CHECK(link_failure_now() == LINK_FAIL_NETWORK);
	g_meet_ok = true;
	link_stop();
}

/* The game's end: quiet, and nothing to Diatom, whose game is gone; the
 * stop still cuts the connection, which tells the other one, and takes the
 * network down */
static void game_end_is_quiet(void)
{
	link_stop();
	g_hs = HOTSPOT_UP;
	link_host("Tetris");
	run(100);
	comes("Pixel 2 0C11");
	run(100);
	CHECK(link_state_now() == LINK_LINKED);
	reset_log();
	link_game_over();
	g_heard = LINK_CLOSED;
	run(10000);
	CHECK(g_nlog == 0);
	link_stop();
	CHECK(at("cut") == 0);
	CHECK(logged("core") == 0);
	CHECK(at("hotspot stop") >= 0);
	/* And the radio is the launcher's again */
	CHECK(!link_holds_radio());
}

/* The USB-C cable: no code, no hotspot, no scan; the host's gadget, and its
 * wait on its own cable address alone (link_use_cable_self: each unit's,
 * src/cableid.h), the joiner's port the host, its lease on the host's
 * network and the host as the other end of it, then the rest as over Wi-Fi */
static void cable(void)
{
	/* Which a start takes: the adapter holds the port, so it is the Wi-Fi */
	CHECK(link_medium_of(true, true) == LINK_WIFI);
	CHECK(link_medium_of(true, false) == LINK_WIFI);
	CHECK(link_medium_of(false, true) == LINK_CABLE);
	CHECK(link_medium_of(false, false) == LINK_NONE);

	/* Which end of the cable this is: the port that wants to give power, or
	 * gives it, joins; the one fed by the other's port hosts; a Pixel 2 that
	 * waits for power sees nothing (2026-11-29: two Pixel 2s, one cable) */
	CHECK(link_cable_side(true, false, false) == LINK_SIDE_GIVES);
	CHECK(link_cable_side(false, true, false) == LINK_SIDE_GIVES);
	CHECK(link_cable_side(true, true, true) == LINK_SIDE_GIVES);
	CHECK(link_cable_side(false, false, true) == LINK_SIDE_TAKES);
	CHECK(link_cable_side(false, false, false) == LINK_SIDE_NONE);
	CHECK(link_cable_choice_ok(LINK_SIDE_GIVES, false) && !link_cable_choice_ok(LINK_SIDE_GIVES, true));
	CHECK(link_cable_choice_ok(LINK_SIDE_TAKES, true) && !link_cable_choice_ok(LINK_SIDE_TAKES, false));
	CHECK(!link_cable_choice_ok(LINK_SIDE_NONE, true) && !link_cable_choice_ok(LINK_SIDE_NONE, false));

	/* Host */
	link_stop();
	reset_log();
	g_codes = 0;
	CHECK(link_host_cable("Tetris"));
	CHECK(at("cable gadget") == 0);
	CHECK(at("meet " HOST_A " as Pixel 2 7F2A, Tetris") >= 0);
	CHECK(logged("hotspot") == 0 && g_codes == 0 && !strcmp(link_code(), ""));
	CHECK(link_state_now() == LINK_HOST_WAITING && link_medium_now() == LINK_CABLE);
	CHECK(!link_holds_radio());
	run(2000);
	CHECK(logged("core") == 0 && logged("meet") == 1);
	comes("Pixel 2 0C11");
	run(100);
	CHECK(link_state_now() == LINK_LINKED);
	CHECK(at("core on") >= 0);
	/* No hotspot to lose on the cable: only the silence says it is lost */
	g_hs = HOTSPOT_FAILED;
	run(1000);
	CHECK(link_state_now() == LINK_LINKED);
	g_hs = HOTSPOT_UP;
	g_heard = 6000;
	run(100);
	CHECK(link_state_now() == LINK_LOST);
	reset_log();
	link_stop();
	CHECK(at("cable gadget off") >= 0 && logged("hotspot") == 0 && logged("join end") == 0);
	CHECK(link_medium_now() == LINK_NONE);

	/* The cable out, read on the host's end: the link lost on the next
	 * tick, not six seconds of silence later, the connection cut and the
	 * game's link left on (the core holds its game), one notice
	 * (2026-12-03: two cables pulled, each core held in its read for ten
	 * seconds) */
	reset_log();
	CHECK(link_host_cable("Tetris"));
	comes("Pixel 2 0C11");
	run(100);
	CHECK(link_state_now() == LINK_LINKED && logged("cable out") == 0);
	reset_log();
	g_cable_gone = true;
	run(100);
	CHECK(link_state_now() == LINK_LOST);
	CHECK(at("cable out host") == 0);
	CHECK(logged("core") == 0);
	CHECK(at("cut") > 0);
	CHECK(logged("notice lost Pixel 2 0C11") == 1);
	run(1000);
	CHECK(logged("notice") == 1 && logged("cut") == 1);
	g_cable_gone = false;
	link_stop();
	/* The cable is never asked about over Wi-Fi, nor before a link */
	reset_log();
	g_cable_gone = true;
	link_host("Tetris");
	run(100);
	comes("Pixel 2 0C11");
	run(1000);
	CHECK(link_state_now() == LINK_LINKED && logged("cable out") == 0);
	link_stop();
	CHECK(link_host_cable("Tetris"));
	run(1000);
	CHECK(link_state_now() == LINK_HOST_WAITING && logged("cable out") == 0);
	link_stop();
	g_cable_gone = false;

	/* Host on a gadget whose address comes after the bind (a release image
	 * that never bound it since its start has no usb0 before): looked for
	 * again while it waits, and the program started once it is there */
	reset_log();
	g_not_here = 3;
	CHECK(link_host_cable("Tetris"));
	CHECK(at("not here " HOST_A) >= 0);
	CHECK(link_state_now() == LINK_HOST_WAITING && link_failure_now() == LINK_FAIL_NONE);
	run(2000);
	CHECK(logged("not here " HOST_A) == 3 && logged("meet " HOST_A) == 1);
	comes("Pixel 2 0C11");
	run(100);
	CHECK(link_state_now() == LINK_LINKED);
	link_stop();
	/* ...and the cable said to have failed when it never comes */
	reset_log();
	g_not_here = 1000;
	CHECK(link_host_cable("Tetris"));
	run(9000);
	CHECK(link_state_now() == LINK_HOST_WAITING);
	run(1500);
	CHECK(link_failure_now() == LINK_FAIL_CABLE);
	g_not_here = 0;
	link_stop();
	/* Another unit hosts on its own address, never one fixed for all; and
	 * a handheld with none of its own cannot host on the cable */
	link_use_cable_self(HOST_B);
	reset_log();
	CHECK(link_host_cable("Tetris"));
	CHECK(logged("meet " HOST_B) == 1 && logged("meet") == 1);
	link_stop();
	link_use_cable_self(NULL);
	reset_log();
	CHECK(!link_host_cable("Tetris") && link_failure_now() == LINK_FAIL_CABLE);
	CHECK(logged("cable gadget") == 0 && logged("meet") == 0);
	link_stop();
	link_use_cable_self(HOST_A);

	/* Join */
	reset_log();
	g_cable_net = 0;
	CHECK(link_join_cable("Tetris DX"));
	CHECK(at("cable port host") == 0 && logged("scan") == 0 && logged("join ") == 0);
	CHECK(link_state_now() == LINK_JOIN_JOINING && link_medium_now() == LINK_CABLE);
	run(2000);
	CHECK(logged("meet") == 0);
	/* An address with no other end on the cable (no /30: the interface
	 * names no host), or not on the host's network, is none yet */
	g_cable_net = 1;
	g_cable_addr = "192.168.1.9";
	g_cable_host = "";
	run(500);
	CHECK(logged("meet") == 0 && link_state_now() == LINK_JOIN_JOINING);
	g_cable_host = HOST_A;
	run(500);
	CHECK(logged("meet") == 0 && link_state_now() == LINK_JOIN_JOINING);
	g_cable_addr = LEASE_A;
	run(100);
	CHECK(link_state_now() == LINK_JOIN_ASKING);
	CHECK(at("meet " LEASE_A " for " HOST_A " as Pixel 2 7F2A, Tetris DX") >= 0);
	comes("Pixel 2 0C11");
	run(100);
	CHECK(link_state_now() == LINK_LINKED);
	CHECK(at("core on") >= 0);
	/* The cable out on the joiner's end: lost at once, and cut, the
	 * game's link left on */
	reset_log();
	g_cable_gone = true;
	run(100);
	CHECK(link_state_now() == LINK_LOST && at("cable out joiner") == 0 && logged("cut") == 1 &&
	      logged("core") == 0);
	CHECK(logged("notice lost Pixel 2 0C11") == 1);
	g_cable_gone = false;
	reset_log();
	link_stop();
	CHECK(at("cable port end") >= 0 && logged("cable gadget off") == 0);

	/* Another unit's cable: the host its lease names, learned again at each
	 * join, never the last one's nor one fixed for all */
	g_cable_addr = LEASE_B;
	g_cable_host = HOST_B;
	reset_log();
	CHECK(link_join_cable("Tetris DX"));
	run(100);
	CHECK(link_state_now() == LINK_JOIN_ASKING);
	CHECK(at("meet " LEASE_B " for " HOST_B " as Pixel 2 7F2A, Tetris DX") >= 0 && logged("meet") == 1);
	comes("Pixel 2 0C11");
	run(100);
	CHECK(link_state_now() == LINK_LINKED);
	link_stop();
	/* Desk mode's stand-in host (link_use_cable_host) over the lease's, and
	 * NULL the lease's again */
	link_use_cable_host("127.0.0.1");
	g_cable_addr = "127.0.0.1";
	reset_log();
	CHECK(link_join_cable("Tetris DX"));
	run(100);
	CHECK(logged("meet 127.0.0.1 for 127.0.0.1 ") == 1 && logged("meet") == 1);
	link_stop();
	link_use_cable_host(NULL);
	g_cable_addr = LEASE_A;
	g_cable_host = HOST_A;

	/* Join first, as it must be on two Pixel 2s: no limit on the wait for
	 * the other one's Host while the port gives power, and on the cable the
	 * address can come before the Host (Developer Mode binds the gadget once
	 * fed): asked until it is there, past the Wi-Fi's ten seconds */
	g_cable_net = 0;
	CHECK(link_join_cable("Tetris DX"));
	run(60000);
	CHECK(link_state_now() == LINK_JOIN_JOINING && link_failure_now() == LINK_FAIL_NONE);
	g_cable_net = 1;
	run(100);
	CHECK(link_state_now() == LINK_JOIN_ASKING);
	run(30000);
	CHECK(link_state_now() == LINK_JOIN_ASKING);
	comes("Pixel 2 0C11");
	run(100);
	CHECK(link_state_now() == LINK_LINKED);
	link_stop();
	/* The cable out (the port gives no power any more) ends either wait */
	g_cable_net = 0;
	link_join_cable("Tetris");
	run(1000);
	g_cable_net = -1;
	run(100);
	CHECK(link_failure_now() == LINK_FAIL_CABLE);
	link_stop();
	g_cable_net = 1;
	link_join_cable("Tetris");
	run(100);
	CHECK(link_state_now() == LINK_JOIN_ASKING);
	g_cable_net = -1;
	run(100);
	CHECK(link_failure_now() == LINK_FAIL_CABLE);
	link_stop();

	/* Failures: the port may not be the host (the other end gives power:
	 * both chose Join), the gadget will not bind, no network on the cable */
	g_cable_host_ok = false;
	CHECK(!link_join_cable("Tetris"));
	CHECK(link_failure_now() == LINK_FAIL_CABLE);
	reset_log();
	link_stop();
	CHECK(at("cable port end") >= 0);
	g_cable_host_ok = true;
	g_cable_up_ok = false;
	CHECK(!link_host_cable("Tetris"));
	CHECK(link_failure_now() == LINK_FAIL_CABLE);
	link_stop();
	g_cable_up_ok = true;
	g_cable_net = 0;
	/* (Over Wi-Fi the join keeps its limit and the host its ten seconds
	 * to answer: join_failures) */
	/* And the Wi-Fi's addresses again after the cable */
	g_hs = HOTSPOT_UP;
	reset_log();
	link_host("Tetris");
	run(100);
	CHECK(logged("meet 10.42.1.1 ") == 1);
	link_stop();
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

/* Two handhelds that share a name: a host's name ends in its address's
 * last two bytes, so another Pixel 2 whose adapter also ends in 7f:2a hosts
 * as "Pixel 2 7F2A", this one's own name (every TrimUI did until 1.1.2:
 * one address on all of them). The joiner lists it and joins it. Skipping
 * its own name hid each from the other, and kept nothing out: Join stops
 * this handheld's host before it scans, so its own network is not there. */
static void same_name(void)
{
	static const char *twin[] = { "ZyperOS-Link-Pixel 2 7F2A" };
	static const char *two[] = { "ZyperOS-Link-Brick BEEF", "ZyperOS-Link-Brick BEEF" };
	const char *kept[8];
	int stop, scan, nkept = g_nscan, state = g_scan_state, hs = g_hs;

	/* join_failures goes on with join_side's scan: kept, and put back */
	memcpy(kept, g_scan, sizeof kept);
	/* Hosting, then Join: the host down before the scan starts */
	link_stop();
	reset_log();
	g_hs = HOTSPOT_UP;
	CHECK(link_host("Tetris"));
	run(100);
	g_scan[0] = twin[0];
	g_nscan = 1;
	g_scan_state = 1;
	CHECK(link_join_look("Tetris"));
	stop = at("hotspot stop");
	scan = at("scan");
	CHECK(stop >= 0 && scan > stop);
	run(100);
	CHECK(link_scanned());
	CHECK(link_host_count() == 1);
	CHECK(!strcmp(link_host_name(0), "Pixel 2 7F2A"));
	CHECK(!strcmp(link_host_name(0), link_self_name()));
	reset_log();
	CHECK(pick(0, "7310"));
	CHECK(at("join ZyperOS-Link-Pixel 2 7F2A zyperlink7310") >= 0);
	link_stop();

	/* Two hosts under one name at once, each its own radio: two rows, and
	 * each joined on its own radio, so the second is in reach too */
	g_scan[0] = two[0];
	g_scan[1] = two[1];
	g_radio[0] = "02:1a:11:f0:be:ef";
	g_radio[1] = "02:1a:11:c4:be:ef";
	g_nscan = 2;
	g_scan_state = 1;
	CHECK(link_join_look("Tetris"));
	run(100);
	CHECK(link_host_count() == 2);
	CHECK(!strcmp(link_host_name(0), "Brick BEEF") && !strcmp(link_host_name(1), "Brick BEEF"));
	reset_log();
	CHECK(pick(1, "7310"));
	CHECK(at("join ZyperOS-Link-Brick BEEF zyperlink7310") >= 0);
	CHECK(at("join radio 02:1a:11:c4:be:ef") >= 0 && logged("join radio") == 1);
	CHECK(!strcmp(link_joining_name(), "Brick BEEF"));
	link_stop();
	/* The same radio heard twice is one row */
	g_radio[1] = g_radio[0];
	CHECK(link_join_look("Tetris"));
	run(100);
	CHECK(link_host_count() == 1);
	link_stop();
	/* A scan that names no radio (desk mode's stand-in): one row a name */
	g_radio[0] = g_radio[1] = NULL;
	CHECK(link_join_look("Tetris"));
	run(100);
	CHECK(link_host_count() == 1 && !strcmp(link_host_name(0), "Brick BEEF"));
	reset_log();
	CHECK(pick(0, "7310"));
	CHECK(at("join ZyperOS-Link-Brick BEEF zyperlink7310") >= 0 && logged("join radio") == 0);
	link_stop();
	memcpy(g_scan, kept, sizeof kept);
	g_nscan = nkept;
	g_scan_state = state;
	g_hs = hs;
}

/* The list scanned again every few seconds while it is looked at, and
 * under the number pad while a code is typed: a host keeps its row, and
 * the code goes to the host chosen, wherever the scan puts it */
static void held_pick(void)
{
	static const char *a = "ZyperOS-Link-Pixel 2 0C11", *b = "ZyperOS-Link-Brick BEEF",
	                  *c = "ZyperOS-Link-Smart Pro 1C2D";
	const char *kept[8];
	int nkept = g_nscan, state = g_scan_state;

	memcpy(kept, g_scan, sizeof kept);
	link_stop();
	g_scan[0] = a; g_radio[0] = "02:00:00:00:0c:11";
	g_scan[1] = b; g_radio[1] = "02:00:00:00:be:ef";
	g_nscan = 2;
	g_scan_state = 1;
	CHECK(link_join_look("Tetris"));
	run(100);
	CHECK(link_host_count() == 2 && !strcmp(link_host_name(0), "Pixel 2 0C11") &&
	      !strcmp(link_host_name(1), "Brick BEEF"));
	/* The next scan hears the Brick stronger, and a third host: the rows
	 * stay where they were, the new one after them */
	g_scan[0] = c; g_radio[0] = "02:00:00:00:1c:2d";
	g_scan[1] = b; g_radio[1] = "02:00:00:00:be:ef";
	g_scan[2] = a; g_radio[2] = "02:00:00:00:0c:11";
	g_nscan = 3;
	run(3100);
	CHECK(link_host_count() == 3);
	CHECK(!strcmp(link_host_name(0), "Pixel 2 0C11") && !strcmp(link_host_name(1), "Brick BEEF") &&
	      !strcmp(link_host_name(2), "Smart Pro 1C2D"));
	/* One not heard leaves; the others keep their order */
	g_scan[0] = b; g_radio[0] = "02:00:00:00:be:ef";
	g_scan[1] = c; g_radio[1] = "02:00:00:00:1c:2d";
	g_nscan = 2;
	run(3100);
	CHECK(link_host_count() == 2 && !strcmp(link_host_name(0), "Brick BEEF") &&
	      !strcmp(link_host_name(1), "Smart Pro 1C2D"));
	/* The Brick chosen; while its code is typed the scans go on, the
	 * Smart Pro now first and the Brick gone from one: the code is the
	 * Brick's all the same */
	CHECK(!link_join_choose(2));
	CHECK(link_join_choose(0));
	g_scan[0] = c; g_radio[0] = "02:00:00:00:1c:2d";
	g_nscan = 1;
	run(3100);
	CHECK(!strcmp(link_host_name(0), "Smart Pro 1C2D"));
	reset_log();
	CHECK(link_join_pick("7310"));
	CHECK(at("join ZyperOS-Link-Brick BEEF zyperlink7310") >= 0 && at("join radio 02:00:00:00:be:ef") >= 0);
	CHECK(!strcmp(link_joining_name(), "Brick BEEF"));
	link_stop();
	/* The pad left with nothing typed: nothing chosen, nothing joined */
	CHECK(link_join_look("Tetris"));
	run(100);
	CHECK(link_join_choose(0) && link_join_choose(-1));
	reset_log();
	CHECK(!link_join_pick("7310"));
	CHECK(logged("join ") == 0 && link_state_now() == LINK_JOIN_LOOKING);
	/* A new Join chooses again */
	CHECK(link_join_choose(0));
	link_stop();
	CHECK(link_join_look("Tetris"));
	CHECK(!link_join_pick("7310"));
	link_stop();
	memcpy(g_scan, kept, sizeof kept);
	memset(g_radio, 0, sizeof g_radio);
	g_nscan = nkept;
	g_scan_state = state;
}

/* src/wifi.c's reading of wpa_cli's scan_results: the Wi-Fi screen's
 * list one row a name, the Link Cable's one row a radio */
static void scan_lines(void)
{
	static const char RESULTS[] =
		"bssid / frequency / signal level / flags / ssid\n"
		"a4:2b:b0:11:22:33\t2437\t-61\t[WPA2-PSK-CCMP][ESS]\tHome\n"
		"02:1a:11:f0:be:ef\t2412\t-48\t[WPA2-PSK-CCMP][ESS]\tZyperOS-Link-Brick BEEF\n"
		"a4:2b:b0:11:22:34\t5180\t-52\t[WPA2-PSK-CCMP][ESS]\tHome\n"
		"02:1a:11:c4:be:ef\t2412\t-70\t[WPA2-PSK-CCMP][ESS]\tZyperOS-Link-Brick BEEF\n"
		"02:1a:11:c4:be:ef\t2412\t-66\t[WPA2-PSK-CCMP][ESS]\tZyperOS-Link-Brick BEEF\n"
		"02:1a:11:00:7f:2a\t2412\t-40\t[WPA2-PSK-CCMP][ESS]\tZyperOS-7F2A\n"
		"0e:00:00:00:00:01\t2462\t-80\t[ESS]\t\n"
		"nonsense\t2412\t-75\t[WPA2-PSK-CCMP][ESS]\tZyperOS-Link-Pixel 2 0C11\n";
	char buf[sizeof RESULTS], known[1][WIFI_SSID_MAX] = { "Home" };
	wifi_net out[WIFI_MAX_NETS];
	int n;

	/* The Wi-Fi screen's: one row a name, the strongest radio's */
	memcpy(buf, RESULTS, sizeof buf);
	n = wifi_scan_parse(buf, known, 1, NULL, out, WIFI_MAX_NETS);
	CHECK(n == 4);
	CHECK(n == 4 && !strcmp(out[0].ssid, "ZyperOS-7F2A") && !strcmp(out[1].ssid, "ZyperOS-Link-Brick BEEF") &&
	      !strcmp(out[2].ssid, "Home") && !strcmp(out[3].ssid, "ZyperOS-Link-Pixel 2 0C11"));
	CHECK(n == 4 && out[1].signal == -48 && !strcmp(out[1].bssid, "02:1a:11:f0:be:ef"));
	CHECK(n == 4 && out[2].known && out[2].signal == -52 && !strcmp(out[2].bssid, "a4:2b:b0:11:22:34"));
	CHECK(out[2].mhz == 5180 && out[2].bands == (WIFI_24 | WIFI_5));
	CHECK(wifi_band(2412) == WIFI_24 && wifi_band(5825) == WIFI_5 &&
	      wifi_band(5955) == WIFI_6 && wifi_band(0) == 0);
	CHECK(n == 4 && !out[3].bssid[0] && out[3].secured && !out[1].known);
	/* The Link Cable's: its networks alone, one row a radio */
	memcpy(buf, RESULTS, sizeof buf);
	n = wifi_scan_parse(buf, NULL, 0, "ZyperOS-Link-", out, WIFI_MAX_NETS);
	CHECK(n == 3);
	CHECK(n == 3 && !strcmp(out[0].bssid, "02:1a:11:f0:be:ef") && out[0].signal == -48);
	CHECK(n == 3 && !strcmp(out[1].bssid, "02:1a:11:c4:be:ef") && out[1].signal == -66 &&
	      !strcmp(out[1].ssid, "ZyperOS-Link-Brick BEEF"));
	CHECK(n == 3 && !strcmp(out[2].ssid, "ZyperOS-Link-Pixel 2 0C11") && !out[2].bssid[0]);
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
	/* link.c's lines are the launcher's log; the check says only what failed */
	if (!freopen("/dev/null", "w", stderr)) return 1;
	link_use_model("Pixel 2");
	link_use(&FAKE, "00:c0:ca:b1:7f:2a");
	link_use_cable_self(HOST_A);
	CHECK(!strcmp(link_self_name(), "Pixel 2 7F2A"));
	offered();
	rejoining();
	names();
	nets();
	codes();
	host_side();
	host_failures();
	join_side();
	same_name();
	held_pick();
	scan_lines();
	join_failures();
	game_end_is_quiet();
	cable();
	if (fails) { printf("link: %d failed\n", fails); return 1; }
	printf("link: ok\n");
	return 0;
}
