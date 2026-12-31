/* SPDX-License-Identifier: GPL-3.0-only */
/* The display a picture goes on, off the device:
 *
 *     make check-outmode
 *
 * src/outmode.h's mode rule, as the launcher (SDL's modes) and
 * Diatom (the connector's DRM modes) both call them, on the lists a panel and
 * TVs give; and the RG35XX SP's HDMI port (src/device/rg35xxsp_hdmi.c, linked
 * as it is): the kernel's hotplug uevent told from every other one, and the
 * two connectors found in a stub /sys/class/drm with the card names the unit
 * has (card0 panfrost with none, card1-DSI-1 and card1-HDMI-A-1). */
#include "../src/outmode.h"
#include "../src/device/rg35xxsp_hdmi.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails;

static void ok(bool cond, const char *what)
{
	printf("  %s %s\n", cond ? "ok  " : "FAIL", what);
	if (!cond) fails++;
}

#define N(a) ((int)(sizeof a / sizeof a[0]))

static void picks(void)
{
	/* The SP's panel: one mode, taken */
	outmode panel[] = { { 640, 480, 60, true, false } };
	/* A 1080p set: its preferred first, as EDID lists it */
	outmode hd[] = { { 1920, 1080, 60, true, false }, { 1920, 1080, 50, false, false },
	                 { 1280, 720, 60, false, false }, { 720, 480, 60, false, false } };
	/* A 4K set prefers 2160p: the biggest inside 1080p60 instead, at 60 Hz
	 * over 50 and 30 between the three 1080p ones, never the interlaced */
	outmode uhd[] = { { 3840, 2160, 30, true, false }, { 1920, 1080, 30, false, false },
	                  { 1920, 1080, 50, false, false }, { 1920, 1080, 60, false, true },
	                  { 1920, 1080, 60, false, false }, { 1280, 720, 60, false, false } };
	/* A 1080p120 monitor's preferred is over the rate: its 60 */
	outmode fast[] = { { 1920, 1080, 120, true, false }, { 1920, 1080, 60, false, false } };
	/* Nothing inside the cap: its preferred, a picture over none */
	outmode only4k[] = { { 3840, 2160, 60, false, false }, { 3840, 2160, 30, true, false } };
	/* No preferred flag (SDL's list when the desktop mode is not in it) */
	outmode nopref[] = { { 1024, 768, 60, false, false }, { 1280, 720, 60, false, false },
	                     { 1280, 1024, 75, false, false } };

	ok(outmode_pick(panel, N(panel)) == 0, "the panel's one mode");
	ok(outmode_pick(hd, N(hd)) == 0, "a 1080p set's preferred 1920x1080@60");
	ok(outmode_pick(uhd, N(uhd)) == 4, "a 4K set: 1920x1080@60, progressive, not its 2160p");
	ok(outmode_pick(fast, N(fast)) == 1, "a 120 Hz monitor: its 1080p at 60");
	ok(outmode_pick(only4k, N(only4k)) == 1, "nothing inside the cap: the preferred mode");
	ok(outmode_pick(nopref, N(nopref)) == 1,
	   "no preferred: the biggest inside, 1280x720 (1280x1024 is at 75 Hz)");
	ok(outmode_pick(NULL, 0) == -1, "an empty list: none");
}

/* A panel keeps its preferred mode, whatever the cap says of it */
static void panels(void)
{
	/* An R36S clone's (rk3326-gameconsole-eeclone.dts): 60.6 Hz preferred,
	 * slower ones after it */
	outmode clone[] = { { 640, 480, 61, true, false }, { 640, 480, 50, false, false },
	                    { 640, 480, 60, false, false }, { 640, 480, 57, false, false } };
	outmode unmarked[] = { { 480, 640, 75, false, false }, { 480, 640, 60, false, false } };

	ok(outmode_drive(clone, N(clone), false) == 0, "a panel's 61 Hz preferred mode, over its 60 Hz one");
	ok(outmode_drive(clone, N(clone), true) == 2, "the same list from a TV: 60 Hz");
	ok(outmode_drive(unmarked, N(unmarked), false) == 0, "a panel with none preferred: its first");
	ok(outmode_drive(NULL, 0, false) == -1, "a panel with no modes: none");
}

/* Diatom's one call says TV for an HDMI connector alone */
static void diatom_asks(void)
{
	static char s[1 << 20];
	FILE *f = fopen("diatom/port/pixel2.c", "r");
	size_t n = f ? fread(s, 1, sizeof s - 1, f) : 0;
	const char *at, *end;

	if (f) fclose(f);
	s[n] = '\0';
	at = strstr(s, "outmode_drive(");
	end = at ? strchr(at, ';') : NULL;
	ok(end && !strstr(s, "outmode_pick(") && strstr(at, "conn->connector_type == DRM_MODE_CONNECTOR_HDMIA") &&
	   strstr(at, "conn->connector_type == DRM_MODE_CONNECTOR_HDMIA") < end,
	   "Diatom takes the TV's rule on an HDMI connector alone");
}

static void moves(void)
{
	ok(rg35xxsp_hdmi_moves(true, false, false), "a TV that came: the picture moves");
	ok(!rg35xxsp_hdmi_moves(true, false, true), "a TV that came with files on their way: it waits");
	ok(rg35xxsp_hdmi_moves(false, true, true), "a TV that went with files on their way: at once");
	ok(!rg35xxsp_hdmi_moves(true, true, false) && !rg35xxsp_hdmi_moves(false, false, false),
	   "nothing came or went: it stays");
}

static void uevents(void)
{
	static const char hot[] = "change@/devices/platform/soc/6000000.hdmi/drm/card1\0ACTION=change\0"
	                          "DEVPATH=/devices/platform/display-engine/drm/card1\0SUBSYSTEM=drm\0"
	                          "HOTPLUG=1\0DEVNAME=dri/card1\0DEVTYPE=drm_minor\0SEQNUM=2077";
	static const char batt[] = "change@/devices/platform/axp717/power_supply/battery\0ACTION=change\0"
	                           "SUBSYSTEM=power_supply\0POWER_SUPPLY_CAPACITY=80";
	static const char lease[] = "change@/devices/virtual/drm/card1\0ACTION=change\0SUBSYSTEM=drm\0"
	                            "LEASE=1";
	static const char udevd[] = "libudev\0\xfe\xed\xca\xfe" "SUBSYSTEM=drm\0HOTPLUG=1";

	ok(rg35xxsp_hdmi_uevent_is_hotplug(hot, sizeof hot), "a DRM hotplug is one");
	ok(!rg35xxsp_hdmi_uevent_is_hotplug(batt, sizeof batt), "the battery's change is not");
	ok(!rg35xxsp_hdmi_uevent_is_hotplug(lease, sizeof lease), "a DRM change without HOTPLUG=1 is not");
	ok(!rg35xxsp_hdmi_uevent_is_hotplug(udevd, sizeof udevd), "udevd's copy is not");
	ok(!rg35xxsp_hdmi_uevent_is_hotplug("SUBSYSTEM=drm", 4), "a message cut short is not");
}

#define SYS "build-native/outmode-sys"

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");

	if (f) { fputs(text, f); fclose(f); }
}

/* The kernel's side of a probe: "detect" written, the status read again and
 * the modes listed. A plug alone does the first half only. */
static int  probes;
static const char *tv_modes;

void outmode_check_probed(const char *dir)
{
	char path[352], got[16] = "";
	FILE *f;

	probes++;
	snprintf(path, sizeof path, "%s/status", dir);
	if ((f = fopen(path, "r"))) {
		if (!fgets(got, sizeof got, f)) got[0] = '\0';
		fclose(f);
	}
	ok(!strcmp(got, "detect"), "  the port is asked with \"detect\"");
	put(path, "connected\n");
	snprintf(path, sizeof path, "%s/modes", dir);
	if (tv_modes) put(path, tv_modes);
}

/* A TV plugged in while the launcher has the display: connected, no modes */
static void plugged(void)
{
	rg35xxsp_hdmi h;

	put(SYS "/card1-DSI-1/status", "connected\n");
	put(SYS "/card1-HDMI-A-1/status", "disconnected\n");
	put(SYS "/card1-HDMI-A-1/modes", "");
	probes = 0;
	tv_modes = "1920x1080\n1280x720\n";
	ok(rg35xxsp_hdmi_open(&h) && !rg35xxsp_hdmi_tv_ready(&h) && probes == 0,
	   "nothing on the port: not probed");
	put(SYS "/card1-HDMI-A-1/status", "connected\n");
	ok(rg35xxsp_hdmi_tv_ready(&h) && probes == 1, "a TV just plugged in, its modes not read yet: ready");
	ok(rg35xxsp_hdmi_tv_ready(&h) && probes == 1, "  and not probed again");

	put(SYS "/card1-HDMI-A-1/status", "disconnected\n");
	put(SYS "/card1-HDMI-A-1/modes", "");
	ok(!rg35xxsp_hdmi_tv_ready(&h) && probes == 1, "taken out: not ready");
	tv_modes = "";
	put(SYS "/card1-HDMI-A-1/status", "connected\n");
	ok(!rg35xxsp_hdmi_tv_ready(&h) && probes == 2, "a TV with no modes at all: stay on the panel");
	for (int i = 0; i < 5; i++) (void)rg35xxsp_hdmi_tv_ready(&h);
	ok(probes == 2, "  probed once, not at every look");
	tv_modes = "1024x768\n";
	put(SYS "/card1-HDMI-A-1/status", "disconnected\n");
	ok(!rg35xxsp_hdmi_tv_ready(&h), "  out again");
	put(SYS "/card1-HDMI-A-1/status", "connected\n");
	ok(rg35xxsp_hdmi_tv_ready(&h) && probes == 3, "  and in, with one: ready");
	tv_modes = NULL;
}

static void connectors(void)
{
	rg35xxsp_hdmi h;

	mkdir("build-native", 0755);
	mkdir(SYS, 0755);
	mkdir(SYS "/card0", 0755);                 /* panfrost: no connectors */
	mkdir(SYS "/card1", 0755);
	mkdir(SYS "/card1-DSI-1", 0755);
	mkdir(SYS "/card1-HDMI-A-1", 0755);
	mkdir(SYS "/renderD128", 0755);
	put(SYS "/card1-DSI-1/status", "connected\n");
	put(SYS "/card1-HDMI-A-1/status", "disconnected\n");
	unlink(SYS "/card1-HDMI-A-1/modes");

	ok(rg35xxsp_hdmi_open(&h), "the HDMI connector is found");
	ok(!strcmp(h.hdmi, SYS "/card1-HDMI-A-1"), "  it is card1-HDMI-A-1");
	ok(!strcmp(h.panel, SYS "/card1-DSI-1"), "  and the panel card1-DSI-1, on its card");
	ok(!strcmp(h.card, "/dev/dri/card1"), "the primary DRM card, not the GPU");
	ok(!rg35xxsp_hdmi_tv_ready(&h) && !rg35xxsp_hdmi_panel_off(&h), "nothing on the port: the panel");
	put(SYS "/card1-HDMI-A-1/status", "connected\n");
	put(SYS "/card1-DSI-1/status", "connected\n");
	ok(!rg35xxsp_hdmi_tv_ready(&h), "a connected TV with no modes file: stay on the panel");
	put(SYS "/card1-HDMI-A-1/modes", "");
	ok(!rg35xxsp_hdmi_tv_ready(&h), "a connected TV listing no modes: stay on the panel");
	put(SYS "/card1-HDMI-A-1/modes", "\n");
	ok(!rg35xxsp_hdmi_tv_ready(&h), "an empty mode line is not a mode");
	put(SYS "/card1-HDMI-A-1/modes", " \t\r\n");
	ok(!rg35xxsp_hdmi_tv_ready(&h), "whitespace alone is not a mode");
	put(SYS "/card1-HDMI-A-1/modes", "1024x768");
	ok(!rg35xxsp_hdmi_tv_ready(&h), "an incomplete mode line is not a mode");
	put(SYS "/card1-HDMI-A-1/modes", "1024x768\n");
	ok(rg35xxsp_hdmi_tv_ready(&h), "a TV with a mode but no EDID: available");
	put(SYS "/card1-DSI-1/status", "disconnected\n");
	ok(rg35xxsp_hdmi_tv_ready(&h) && rg35xxsp_hdmi_panel_off(&h), "a TV, the panel forced off: the TV");
	put(SYS "/card1-HDMI-A-1/status", "disconnected\n");
	ok(!rg35xxsp_hdmi_tv_ready(&h) && rg35xxsp_hdmi_panel_off(&h),
	   "TV gone before the launcher starts: cable and selected output disagree");
	put(SYS "/card1-HDMI-A-1/status", "unknown\n");
	ok(!rg35xxsp_hdmi_tv_ready(&h), "\"unknown\" is not a TV");
}

static void rasters(void)
{
	rg35xxsp_raster r = { 1920, 1080, 0 };

	ok(!rg35xxsp_raster_read(-1, 640, 480, &r) && r.w == 1920 && r.h == 1080,
	   "failed output size query does not invent a size");
	ok(!rg35xxsp_raster_read(0, 0, 480, &r) && !rg35xxsp_raster_read(0, 640, -1, &r),
	   "empty/negative raster refused");
	ok(!rg35xxsp_raster_read(0, INT_MAX, 480, &r), "raster with overflowing byte pitch refused");
	ok(rg35xxsp_raster_read(0, 640, 480, &r) && r.w == 640 && r.h == 480 && r.turn == 0,
	   "actual smaller landscape raster replaces the requested one");
	ok(rg35xxsp_raster_read(0, 480, 640, &r) && r.w == 480 && r.h == 640 && r.turn == -90,
	   "actual portrait raster supplies the turn for a landscape still");
}

int main(void)
{
	puts("outmode: the mode a display is driven at");
	picks();
	panels();
	diatom_asks();
	puts("rg35xxsp hdmi: the kernel's hotplug");
	uevents();
	puts("rg35xxsp hdmi: the connectors in sysfs");
	connectors();
	puts("rg35xxsp hdmi: a TV plugged in while the launcher runs");
	plugged();
	moves();
	puts("rg35xxsp: effective renderer raster");
	rasters();
	if (fails) { printf("outmode: %d failed\n", fails); return 1; }
	puts("ok: the picture's display and its mode");
	return 0;
}
