#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Board 652. A level whose gauge reads a voltage that no handheld runs on is
no reading. The launcher's plat_battery and On-Screen Stats' battery, cut out
of their files, run on battery files in a temporary directory."""
import os
import shlex
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path.cwd()
pixel = (root / 'src/device/pixel2.c').read_text()
hud = (root / 'diatom/port/hud_host.h').read_text()


def cut(text, start, what):
    """From `start` to the end of the function that it begins."""
    at = text.find(start)
    if at < 0:
        sys.exit(f'battery-floor-check: {what} is not there')
    return text[at:text.index('\n}', at) + 2] + '\n'


launcher = (cut(pixel, 'static bool level_holds(', "pixel2.c's level_holds") +
            cut(pixel, 'bool plat_battery(', "pixel2.c's plat_battery"))
launcher = launcher.replace('"/tmp/zyperos_fake_batt"', '"./fake"')
stats = cut(hud, 'static int hud_battery_pct(', "hud_host.h's hud_battery_pct")

test = r"""
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "battempty.h"
#include "charging_rule.h"

#define RK_BATTERY "."
#define HUD_BATTERY_FILE "./capacity"
#define HUD_BATTERY_UV_FILE "./voltage_avg"

static int read_int(const char *path)
{
	FILE *f = fopen(path, "r");
	int v = -1;

	if (!f) return -1;
	if (fscanf(f, "%d", &v) != 1) v = -1;
	fclose(f);
	return v;
}
static int cable;
static int charger_online(void) { return cable; }
""" + launcher + stats + r"""
static int fails, checks;

static void put(const char *name, const char *value)
{
	FILE *f;

	if (!value) { remove(name); return; }
	f = fopen(name, "w");
	if (!f || fputs(value, f) < 0 || fclose(f)) { perror(name); exit(1); }
}

/* `level` and `uv` in the gauge's files, no file for NULL: is there a level, and which */
static void is(const char *level, const char *uv, bool want, int pct, const char *what)
{
	int got = -7, both = -7, h;
	bool chg = false, ok, ok2, cab;

	put("capacity", level);
	put("voltage_avg", uv);
	for (cable = 0; cable < 2; cable++) {
		ok = plat_battery(&got, NULL);
		ok2 = plat_battery(&both, &chg);
		checks += 3;
		if (ok != want || ok2 != want || (want && (got != pct || both != pct || chg != (cable == 1)))) {
			printf("  FAIL: %s, the cable %s: a level %d (%d%%), with the cable asked %d (%d%%)\n",
			       what, cable ? "in" : "out", ok, got, ok2, both);
			fails++;
		}
		chg = !cable;
		cab = plat_battery(NULL, &chg);
		if (!cab || chg != (cable == 1)) {
			printf("  FAIL: %s: the cable %s is read as %s\n", what, cable ? "in" : "out", chg ? "in" : "out");
			fails++;
		}
		h = hud_battery_pct();
		if (h != (want ? pct : -1)) {
			printf("  FAIL: %s: On-Screen Stats has %d\n", what, h);
			fails++;
		}
	}
}

int main(void)
{
	/* An R36S's log: three of its starts */
	is("0", "1178202", false, 0, "0% at 1.18 V, which no handheld runs on");
	is("0", "1234870", false, 0, "0% at 1.23 V");
	is("0", "996040", false, 0, "0% at 1.00 V");
	is("38", "1246620", false, 0, "38% counted on the charger, at 1.25 V");
	is("0", "-1704261", false, 0, "0% at a voltage under nothing");
	is("0", "2699999", false, 0, "0% just under the floor");
	/* A battery that is empty, and others, as before */
	is("0", "2700000", true, 0, "0% at the floor");
	is("0", "3312000", true, 0, "an empty battery");
	is("2", "3450110", true, 2, "2%");
	is("55", "3812340", true, 55, "55%");
	is("55", NULL, true, 55, "a gauge with no voltage to read");
	is("55", "0", true, 55, "a driver before its first voltage");
	is(NULL, "3812340", false, 0, "no level");
	/* The level a tester writes stands in for the gauge, whatever it reads */
	put("fake", "4");
	put("capacity", "0");
	put("voltage_avg", "1178202");
	{
		int pct = -1;

		checks++;
		if (!plat_battery(&pct, NULL) || pct != 4) { printf("  FAIL: the level written for a test\n"); fails++; }
	}
	printf("battery-floor-check: %d checks, %d failed\n", checks, fails);
	return fails ? 1 : 0;
}
"""

cc = shlex.split(os.environ.get('CC', 'cc'))
with tempfile.TemporaryDirectory() as tmp:
    src = Path(tmp, 'check.c')
    src.write_text(test)
    exe = Path(tmp, 'check')
    subprocess.run([*cc, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-O1', '-g', f'-I{root / "src"}',
                    '-o', str(exe), str(src), str(root / 'src/charging_rule.c')], check=True)
    run = subprocess.run([str(exe)], cwd=tmp, text=True, capture_output=True)
    print(run.stdout, end='')
    said = run.stderr.count('is no reading')
    back = run.stderr.count('is a reading again')
    print(run.stderr if run.returncode else '', end='', file=sys.stderr)
    if said != 1 or back != 1:
        print(f'  FAIL: the log says it {said} times and that it is over {back} times, not once each')
        sys.exit(1)
    sys.exit(run.returncode)
