/* SPDX-License-Identifier: GPL-3.0-only */
/* What the launcher says of a port's zip that installs by itself
 * (src/portzip.c): the installer's lines read, each said once, and the words.
 *
 *     make check-portzip */
#include <stdio.h>
#include <string.h>

#include "../src/i18n.h"
#include "../src/portzip.h"

static int fails;

#define CHECK(cond, what) do { if (!(cond)) { printf("  FAIL %s\n", what); fails++; } } while (0)

static bool says(pz_line l, const char *want)
{
	char text[512];

	pz_text(&l, "1.6 GB", text, sizeof text);
	if (strcmp(text, want)) printf("  \"%s\"\n", text);
	return !strcmp(text, want);
}

int main(void)
{
	static const char TWO[] = "1\tinstalling\t0\tCeleste\n2\tinstalled\t0\tCeleste\n3\tinstalling\t0\tStar Farm\n";
	pz_line l[PZ_MAX];
	char many[4096] = "", longest[700];
	long last;
	int n;

	n = pz_parse(TWO, 0, l, &last);
	CHECK(n == 2 && last == 3 && l[0].kind == PZ_INSTALLED && !strcmp(l[0].name, "Celeste") &&
	      l[1].kind == PZ_INSTALLING && !strcmp(l[1].name, "Star Farm"),
	      "an install that ended is its end alone; the one at work is said");
	CHECK(pz_parse(TWO, 1, l, &last) == 2 && l[0].kind == PZ_INSTALLED, "its end, after its start was said");
	CHECK(pz_parse(TWO, 3, l, &last) == 0 && last == 3, "nothing twice");
	CHECK(pz_parse("", 7, l, &last) == 0 && last == 7, "an empty file");
	CHECK(pz_parse("4\tno-room\t1600000000\tCeleste", 0, l, &last) == 0 && last == 0, "a line half written waits");
	n = pz_parse("x\n5\n6\tinstalled\n7\tdanced\t0\tA\n-1\tthere\t0\tA\n8\tthere\t0\t\n9\tno-room\t1600000000\tA b\n",
	             0, l, &last);
	CHECK(n == 1 && last == 9 && l[0].kind == PZ_NO_ROOM && l[0].bytes == 1600000000ull && !strcmp(l[0].name, "A b"),
	      "lines of another kind are passed over");
	for (int i = 1; i <= 20; i++) {
		char one[32];

		snprintf(one, sizeof one, "%d\tthere\t0\tP%d\n", i, i);
		strcat(many, one);
	}
	n = pz_parse(many, 0, l, &last);
	CHECK(n == PZ_MAX && last == 20 && !strcmp(l[PZ_MAX - 1].name, "P20") && !strcmp(l[0].name, "P5"),
	      "of many, the newest");
	strcpy(longest, "1\tthere\t0\ta");
	for (int i = 0; i < 100; i++) strcat(longest, "\xe3\x82\xbc");
	strcat(longest, "\n");
	n = pz_parse(longest, 0, l, &last);
	CHECK(n == 1 && strlen(l[0].name) == 127 && (strlen(l[0].name) - 1) % 3 == 0, "a long name ends at a whole character");

	CHECK(says((pz_line){ .kind = PZ_INSTALLING, .name = "Celeste" }, "Installing Celeste"), "installing");
	CHECK(says((pz_line){ .kind = PZ_INSTALLED, .name = "Celeste" },
	           "Celeste is installed\nIt is on the Ports shelf."), "installed");
	CHECK(says((pz_line){ .kind = PZ_NO_ROOM, .bytes = 1600000000ull, .name = "Celeste" },
	           "No room for Celeste\nIt needs 1.6 GB free on the card."), "no room");
	CHECK(says((pz_line){ .kind = PZ_NOT_PORT, .name = "100%s.zip" },
	           "Cannot install 100%s.zip\nIt is not a port for PortMaster."), "not a port");
	CHECK(says((pz_line){ .kind = PZ_THERE, .name = "Celeste" },
	           "Celeste is already installed\nIts zip was not used."), "there");
	CHECK(says((pz_line){ .kind = PZ_NEED_PM, .name = "Celeste" },
	           "Install PortMaster first\nThen Celeste installs by itself."), "PortMaster first");
	printf("check-portzip: %s\n", fails ? "FAILED" : "ok");
	return fails != 0;
}
