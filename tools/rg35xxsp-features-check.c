/* SPDX-License-Identifier: GPL-3.0-only */
/* The RG35XX SP's own numbers and files, where they can be held on a build
 * machine: the default brightness against the design's 10% ceiling, the
 * H616 codec's control and its windows, its own asound.conf, and the
 * packages its audio and Wi-Fi need named in its board config.
 *
 * And its headphone jack, end to end: the detect line in its device tree
 * (PI3, active high, as mainline has it) and not deleted from it, the kernel
 * making the switch an input device, jackswitch in its image and started by
 * init, jackswitch's rule for a card with a "Speaker Switch" and no
 * "Playback Mux" (plastron's package/jackswitch/src/jackswitch_rule.h, the
 * same code the daemon runs: the speaker off while headphones are in, on
 * otherwise, and held for good by zyaudio=), the launcher reading the
 * switch for the level's window and the headphones mark, and the launcher
 * no longer writing "Speaker Switch" itself.
 *
 * The launcher's codec route is checked on its PREPROCESSED source, not its
 * text: Makefile's check-rg35xxsp-features passes
 * build-native/rg35xxsp-features-launcher.i (src/device/rg35xxsp.c with the
 * device's defines), so a comment or a dead
 * #if cannot satisfy the check. The Diatom half is the same idea in
 * tools/diatom-ports-check.py, run by check-diatom-ports.
 *
 * Plain C, no SDL, no device: the unit proves the numbers sound and feel
 * right; this proves the tree carries this board's and not the Pixel 2's.
 *
 *     rg35xxsp-features-check LAUNCHER_I PROFILE_I REPO_ROOT
 *
 * Absolute paths, so the binary runs from any working directory. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/device/rg35xxsp_levels.h"
#include "../plastron/buildroot/package/jackswitch/src/jackswitch_rule.h"

static int fails, checks;

static void ck(int cond, const char *what)
{
	checks++;
	if (!cond) { printf("  FAIL %s\n", what); fails++; }
}

/* The whole file at an absolute path, or NULL with `what` failed. */
static char *slurp(const char *path, const char *what)
{
	char *buf;
	size_t n, cap = 65536;
	FILE *f = fopen(path, "r");

	if (!f) {
		printf("  FAIL %s (%s: %s)\n", what, path, strerror(errno));
		checks++;
		fails++;
		return NULL;
	}
	buf = malloc(cap);
	if (!buf) { fclose(f); return NULL; }
	n = 0;
	for (;;) {
		size_t got;

		if (n + 1 >= cap) {
			char *bigger = realloc(buf, cap * 2);

			if (!bigger) { free(buf); fclose(f); return NULL; }
			buf = bigger;
			cap *= 2;
		}
		got = fread(buf + n, 1, cap - n - 1, f);
		n += got;
		if (got == 0) break;
	}
	fclose(f);
	buf[n] = '\0';
	return buf;
}

static void contains(const char *text, const char *needle, const char *what)
{
	ck(text && strstr(text, needle) != NULL, what);
}

/* A file in the repository, named relative to its root. */
static void has_file(const char *root, const char *rel, const char *needle, const char *what)
{
	char path[4096];
	char *text;

	snprintf(path, sizeof path, "%s/%s", root, rel);
	text = slurp(path, what);
	if (text) {
		contains(text, needle, what);
		free(text);
	}
}

/* `needle` in `text`, white space aside: for a line a macro wrote, where one
 * compiler's preprocessor spaces the tokens as another's does not. */
static void contains_tokens(const char *text, const char *needle, const char *what)
{
	const char *t, *a, *b;

	for (t = text; *t; t++) {
		for (a = t, b = needle; ; ) {
			while (*a == ' ' || *a == '\t' || *a == '\r' || *a == '\n') a++;
			while (*b == ' ') b++;
			if (!*b) { ck(1, what); return; }
			if (*a != *b) break;
			a++;
			b++;
		}
	}
	ck(0, what);
}

/* `text` with its comments (C's and a device tree's: both kinds) made
 * spaces, in place, strings left as they are: what the compiler reads, so a
 * comment that quotes a line cannot stand in for the line. */
static void blank_comments(char *text)
{
	char *p = text;

	while (*p) {
		if (*p == '"') {
			for (p++; *p && *p != '"'; p++)
				if (*p == '\\' && p[1]) p++;
			if (*p) p++;
		} else if (p[0] == '/' && p[1] == '*') {
			while (*p && !(p[0] == '*' && p[1] == '/')) {
				if (*p != '\n') *p = ' ';
				p++;
			}
			if (*p) { p[0] = ' '; p[1] = ' '; p += 2; }
		} else if (p[0] == '/' && p[1] == '/') {
			while (*p && *p != '\n') *p++ = ' ';
		} else {
			p++;
		}
	}
}

/* A file's code, its comments blanked: `has` there, and `hasnt` (if any) not. */
static void has_code(const char *root, const char *rel, const char *has, const char *hasnt, const char *what)
{
	char path[4096];
	char *text;

	snprintf(path, sizeof path, "%s/%s", root, rel);
	text = slurp(path, what);
	if (text) {
		blank_comments(text);
		ck(strstr(text, has) != NULL && (!hasnt || strstr(text, hasnt) == NULL), what);
		free(text);
	}
}

/* A whole line of a file is `line`: a config's setting, not a comment that
 * names it, nor the same words inside a longer line. */
static void has_line(const char *root, const char *rel, const char *line, const char *what)
{
	char path[4096];
	char *text, *p;
	size_t n = strlen(line);
	int found = 0;

	snprintf(path, sizeof path, "%s/%s", root, rel);
	text = slurp(path, what);
	if (!text) return;
	for (p = text; (p = strstr(p, line)) != NULL; p += n) {
		if ((p == text || p[-1] == '\n') && (p[n] == '\n' || p[n] == '\0')) { found = 1; break; }
	}
	ck(found, what);
	free(text);
}

int main(int argc, char **argv)
{
	static const int ladder[] = RG35XXSP_BRIGHT_LADDER;
	int i, n = (int)(sizeof ladder / sizeof ladder[0]);
	int want8 = RG35XXSP_BRIGHT_TOP * 8 / 100, best = 0;
	const char *launcher_i, *profile_i, *root;
	char *launch, *prof;

	if (argc != 4) {
		fprintf(stderr, "usage: rg35xxsp-features-check LAUNCHER_I PROFILE_I REPO_ROOT\n");
		return 2;
	}
	launcher_i = argv[1];
	profile_i = argv[2];
	root = argv[3];
	launch = slurp(launcher_i, "sp-features: the preprocessed launcher");
	prof = slurp(profile_i, "sp-features: the preprocessed profile");
	if (!launch || !prof) { free(launch); free(prof); return 2; }

	/* Brightness: the default is the rung nearest 8% of 2499, and at most
	 * the design's 10% */
	for (i = 1; i < n; i++)
		if (abs(ladder[i] - want8) < abs(ladder[best] - want8)) best = i;
	ck(n == 12 && ladder[0] == RG35XXSP_BRIGHT_FLOOR &&
	   ladder[n - 1] == RG35XXSP_BRIGHT_TOP,
	   "sp-features: twelve rungs, 88 to 2499");
	ck(RG35XXSP_BRIGHT_DEFAULT == best,
	   "sp-features: the default is the rung nearest 8% of the panel");
	ck(ladder[RG35XXSP_BRIGHT_DEFAULT] * 100 <= RG35XXSP_BRIGHT_TOP * 10,
	   "sp-features: the default is at most 10% of the panel");
	ck(ladder[RG35XXSP_BRIGHT_DEFAULT] == 225,
	   "sp-features: the default is rung 3, 225 of 2499 (9.0%)");

	/* The launcher, as the compiler sees it after the device's defines: the
	 * H616 codec's route. */
	contains(launch, "ctl_write(\"DAC Playback Switch\", 1)",
	         "sp-features: the launcher's route closes the DAC switch");
	contains(launch, "ctl_write(\"Line Out Playback Volume\", 31)",
	         "sp-features: the launcher's route sets the line out to 0 dB");
	contains(launch, "ctl_write(\"Line Out Playback Switch\", 1)",
	         "sp-features: the launcher's route turns the line out on");
	/* The speaker's pin is jackswitch's alone: a write of on from the
	 * launcher turned the speaker back on over headphones */
	ck(strstr(launch, "\"" JS_SPEAKER_SWITCH "\"") == NULL,
	   "sp-features: the launcher never writes the speaker's pin, which jackswitch owns");

	/* The launcher reads the jack's switch, as the compiler sees it: the
	 * level by the output's window, re-applied when a plug moves, each
	 * change logged, and the headphones mark and Audio Output from the
	 * same switch. 0x02 is SW_HEADPHONE_INSERT, as the kernel's header
	 * leaves it in the node scan's test of the switches a node reports. */
	contains_tokens(launch, "jack_fd < 0 && (((sw)[(0x02)",
	                "sp-features: the launcher finds the jack by SW_HEADPHONE_INSERT among the input nodes");
	contains(launch, "int hp = jack_present();",
	         "sp-features: the launcher reads the jack before it writes a level");
	contains(launch, "long raw = sp_gain_raw(v, hp);",
	         "sp-features: the level takes the window of the output in use");
	contains(launch, "if (!aout_should_reapply(jack_was, hp != 0, cur_vol >= 0)) return;",
	         "sp-features: the launcher's own jack poll re-applies the level when a plug goes in or out");
	contains(launch, "\"audio: headphone jack %s (the kernel's switch)\\n\"",
	         "sp-features: the launcher logs each change of the jack's switch");
	contains(launch, "plat_headphones_present(void) { return jack_present() != 0; }",
	         "sp-features: the headphones mark and Audio Output read the same switch");
	contains(launch, "void device_levels_forget(void) { jack_was = -1; }",
	         "sp-features: the jack is read again after a game drove the level");
	contains(launch, "v = rg35xxsp_volume_once(db_dev(), v);",
	         "sp-features: a volume kept on the quieter line out is moved before it is used");
	has_code(root, "tools/pkdev_rg35xxsp.c", "jack ? RG35XXSP_HP_ATT_TOP : RG35XXSP_SPK_ATT_TOP", "(void)jack;",
	         "sp-features: a port's volume keys take the window of the output in use too");

	/* Audio: the H616 codec's own control, the window inside it, the route
	 * switches, the USB control and the conservative headroom */
	ck(!strcmp(RG35XXSP_GAIN_CTL, "DAC Playback Volume"),
	   "sp-features: the level is the H616's DAC Playback Volume");
	ck(RG35XXSP_GAIN_RAW_MAX == 63,
	   "sp-features: the DAC's 0..63 range is the level's top");
	ck(RG35XXSP_SPK_ATT_TOP == 0 && RG35XXSP_SPK_ATT_BOTTOM > 0 &&
	   RG35XXSP_SPK_ATT_BOTTOM <= RG35XXSP_GAIN_RAW_MAX,
	   "sp-features: the speaker window is inside the DAC's range");
	ck(RG35XXSP_HP_ATT_TOP >= 0 && RG35XXSP_HP_ATT_BOTTOM > RG35XXSP_HP_ATT_TOP &&
	   RG35XXSP_HP_ATT_BOTTOM <= RG35XXSP_GAIN_RAW_MAX,
	   "sp-features: the headphone window is inside the DAC's range");
	/* Both ends as walked by ear on a unit with the line out at 31: a new
	 * walk changes the header and this line together. */
	ck(RG35XXSP_SPK_ATT_BOTTOM == 39 && RG35XXSP_HP_ATT_TOP == RG35XXSP_SPK_ATT_TOP &&
	   RG35XXSP_HP_ATT_BOTTOM == RG35XXSP_SPK_ATT_BOTTOM,
	   "sp-features: the speaker's and the headphones' window is the one walked on a unit");
	ck(RG35XXSP_DAC_SWITCH_EN == 1,
	   "sp-features: the DAC mixer switch is written on");
	ck(RG35XXSP_LINEOUT_VOL == 31,
	   "sp-features: the line out is at 0 dB (31), as the board's own firmware has it");
	ck(RG35XXSP_LINEOUT_EN == 1,
	   "sp-features: the line out switch is on");
	ck(RG35XXSP_VOL_DEFAULT > 0 && RG35XXSP_VOL_DEFAULT <= 20,
	   "sp-features: a new card starts at a middle volume, not silence");
	ck(RG35XXSP_HEADROOM > 0.0f && RG35XXSP_HEADROOM <= 1.0f,
	   "sp-features: the headroom is an attenuation, never a boost");

	/* The files that carry the rest on the image */
	has_file(root, "plastron/buildroot/board/rg35xxsp/rootfs-overlay/etc/asound.conf",
	         "type dmix", "sp-features: the SP has its own asound.conf with dmix");
	has_file(root, "plastron/buildroot/board/rg35xxsp/rootfs-overlay/etc/asound.conf",
	         "hw:0,0", "sp-features: its default mix is the H616 card");
	has_file(root, "plastron/buildroot/board/rg35xxsp/rootfs-overlay/etc/asound.conf",
	         "USB Playback Volume", "sp-features: its USB-C DAC keeps the software volume");
	has_file(root, "plastron/buildroot/board/rg35xxsp/dts/sun50i-h700-anbernic-rg35xxsp-zyperos.dts",
	         "debounce-interval = <300>",
	         "sp-features: the lid's bounce is debounced in the tree, not in the launcher");
	/* The way out for a tester, and a TV that plays on over a shut lid */
	has_file(root, "sd/rg35xxsp/device.sh",
	         "if [ -e \"$SDCARD/lid-off.txt\" ]; then export ZYPEROS_LID=watch; fi",
	         "sp-features: lid-off.txt on the card turns the lid's sleep off");
	has_file(root, "src/device/rg35xxsp.c", "if (out_tv && lid_closed) return LID_NO_LID;",
	         "sp-features: with the picture on a TV, a shut lid sleeps nothing");
	/* The lid's sleep: the kernel's own, the chip's watchdog stopped for it
	 * (it turned a sleep over 16 s into a restart), and the clock that wakes
	 * it to look at the battery */
	has_file(root, "plastron/buildroot/board/rg35xxsp/patches/linux/series",
	         "0054-watchdog-sunxi-stop-the-watchdog-across-a-system-sleep.patch",
	         "sp-features: the patch that stops the watchdog for a sleep is applied");
	has_file(root, "plastron/buildroot/board/rg35xxsp/patches/linux/0054-watchdog-sunxi-stop-the-watchdog-across-a-system-sleep.patch",
	         ".pm\t\t= pm_sleep_ptr(&sunxi_wdt_pm_ops)",
	         "sp-features: the watchdog's driver has its sleep");
	has_file(root, "plastron/buildroot/board/rg35xxsp/linux-rg35xxsp.config", "CONFIG_SUSPEND=y", "sp-features: the kernel sleeps");
	has_file(root, "plastron/buildroot/board/rg35xxsp/linux-rg35xxsp.config", "CONFIG_RTC_DRV_SUN6I=y",
	         "sp-features: the chip's own clock, whose alarm wakes it");

	/* The headphone jack. jackswitch's rule for this card, the code the
	 * daemon runs: which cards the speaker's pin moves the sound on, and
	 * the pin for each state of the jack */
	ck(!strcmp(JS_SPEAKER_SWITCH, "Speaker Switch"),
	   "sp-features: jackswitch's pin is the H616 card's \"Speaker Switch\"");
	ck(js_speaker_pin_card(0, 1) == 1,
	   "sp-features: a card with a Speaker Switch and no Playback Mux is moved by the speaker's pin");
	ck(js_speaker_pin_card(1, 1) == 0 && js_speaker_pin_card(1, 0) == 0,
	   "sp-features: a card with a Playback Mux is moved by its mux, whatever else it has");
	ck(js_speaker_pin_card(0, 0) == 0,
	   "sp-features: a card with neither control is not the pin's");
	ck(js_speaker_switch(NULL, 1, 0) == 1 && js_speaker_switch(NULL, 1, 1) == 0,
	   "sp-features: the speaker is on with nothing in a proven jack and off with headphones in");
	ck(js_speaker_switch(NULL, 0, 0) == 1 && js_speaker_switch(NULL, 0, 1) == 1,
	   "sp-features: a jack that is not proven never turns the speaker off");
	ck(js_speaker_switch("SPK", 1, 0) == 1 && js_speaker_switch("SPK", 1, 1) == 1,
	   "sp-features: zyaudio=SPK keeps the speaker on whatever the jack says");
	ck(js_speaker_switch("HP", 1, 0) == 0 && js_speaker_switch("HP", 1, 1) == 0,
	   "sp-features: zyaudio=HP keeps the speaker off whatever the jack says");
	/* And the daemon runs that rule, on the controls the card has */
	has_code(root, "plastron/buildroot/package/jackswitch/src/jackswitch.c",
	         "js_speaker_pin_card(has_control(ctl, \"Playback Mux\"), has_control(ctl, JS_SPEAKER_SWITCH))", NULL,
	         "sp-features: jackswitch picks the pin by the card's controls, not by a name");
	has_code(root, "plastron/buildroot/package/jackswitch/src/jackswitch.c",
	         "js_speaker_switch(NULL, proven, headphones)", NULL,
	         "sp-features: jackswitch sets the pin by the jack's switch");
	has_code(root, "plastron/buildroot/package/jackswitch/src/jackswitch.c",
	         "js_speaker_switch(fixed, 0, 0)", NULL,
	         "sp-features: jackswitch holds the pin for zyaudio= and OUTPUT=");
	has_code(root, "plastron/buildroot/package/jackswitch/src/jackswitch.c",
	         "set_switch(ctl, JS_SPEAKER_SWITCH, on)", NULL,
	         "sp-features: jackswitch writes the card's Speaker Switch");
	/* The tree gives the codec the detect line, mainline's pin and
	 * polarity, and does not delete it */
	has_code(root, "plastron/buildroot/board/rg35xxsp/dts/sun50i-h700-anbernic-rg35xxsp-zyperos.dts",
	         "hp-det-gpios = <&pio 8 3 GPIO_ACTIVE_HIGH>;", "/delete-property/ hp-det-gpios",
	         "sp-features: the codec's headphone switch is PI3 active high, and not deleted");
	has_code(root, "plastron/buildroot/board/rg35xxsp/dts/sun50i-h700-anbernic-rg35xxsp-zyperos.dts",
	         "\tzyperos,jack-proven;", NULL,
	         "sp-features: its tree says its jack is proven, which jackswitch asks for");
	/* The v2 panel's tree is this one with another panel: it takes neither
	 * line back */
	has_code(root, "plastron/buildroot/board/rg35xxsp/dts/sun50i-h700-anbernic-rg35xxsp-v2panel-zyperos.dts",
	         "#include \"sun50i-h700-anbernic-rg35xxsp-zyperos.dts\"", "hp-det-gpios",
	         "sp-features: the v2 panel's tree has the codec's headphone switch as it is");
	has_code(root, "plastron/buildroot/board/rg35xxsp/dts/sun50i-h700-anbernic-rg35xxsp-v2panel-zyperos.dts",
	         "#include \"sun50i-h700-anbernic-rg35xxsp-zyperos.dts\"", "jack-proven",
	         "sp-features: and says its jack is proven");
	has_line(root, "plastron/buildroot/board/rg35xxsp/linux-rg35xxsp.config",
	         "CONFIG_SND_JACK_INPUT_DEV=y", "sp-features: the kernel makes the jack an input device");
	has_line(root, "plastron/buildroot/configs/rg35xxsp_defconfig",
	         "BR2_PACKAGE_JACKSWITCH=y", "sp-features: the image carries jackswitch");
	has_line(root, "plastron/buildroot/board/zyperos/rootfs-overlay/etc/inittab",
	         "::respawn:/usr/sbin/jackswitch", "sp-features: init starts jackswitch");
	has_file(root, "plastron/buildroot/board/rg35xxsp/rg35xxsp.config",
	         "BR2_PACKAGE_HOSTAPD=y", "sp-features: the board config carries hostapd");
	has_file(root, "plastron/buildroot/board/rg35xxsp/rg35xxsp.config",
	         "BR2_PACKAGE_WPA_SUPPLICANT=y", "sp-features: the board config carries wpa_supplicant");
	has_file(root, "plastron/buildroot/board/rg35xxsp/rg35xxsp.config",
	         "BR2_PACKAGE_ALSA_LIB=y", "sp-features: the board config carries alsa-lib");
	has_file(root, "plastron/buildroot/board/rg35xxsp/rg35xxsp.config",
	         "BR2_PACKAGE_DROPBEAR=y", "sp-features: the board config carries dropbear");

	free(launch);
	free(prof);
	if (fails) {
		printf("sp-features: %d of %d checks failed\n", fails, checks);
		return 1;
	}
	printf("sp-features: %d checks passed\n", checks);
	return 0;
}
