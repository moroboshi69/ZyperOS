/* SPDX-License-Identifier: GPL-3.0-only */
/* The free games' list as the launcher reads it (src/starter.h): only the
 * games that are on the card at their listed size, no path out of Roms/,
 * and a rename that keeps the game on the list. */
#include "../src/starter.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");

	if (!f) { perror(path); exit(1); }
	fputs(text, f);
	fclose(f);
}

int main(void)
{
	char dir[] = "/tmp/starter-check.XXXXXX", p[512], roms[256], list[256];

	if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
	snprintf(roms, sizeof roms, "%s/Roms", dir);
	snprintf(list, sizeof list, "%s/starter.txt", dir);
	mkdir(roms, 0755);
	snprintf(p, sizeof p, "%s/NES", roms); mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/NES/One.nes", roms); put(p, "12345");
	snprintf(p, sizeof p, "%s/NES/Other.nes", roms); put(p, "123456789");      /* not the listed size */
	snprintf(p, sizeof p, "%s/out.nes", dir); put(p, "12345");
	put(list, "# a comment\n"
	          "game|NES|One.nes|5|aa|An Author|MIT|https://example.org/one|One.txt\n"
	          "video|NES|One.mp4|5|ff\n"
	          "game|NES|Other.nes|5|bb|B|MIT|https://example.org/other\n"
	          "game|NES|Gone.nes|5|cc|C|MIT|https://example.org/gone\n"
	          "game|..|out.nes|5|dd|D|MIT|https://example.org/out\n"
	          "game|NES|../out.nes|5|ee|E|MIT|https://example.org/out\n"
	          "game|NES|short\n");
	CHECK(starter_read("/nonexistent/starter.txt", roms) == 0);
	CHECK(starter_read(list, roms) == 1);
	CHECK(starter_count() == 1 && starter_at(0) && !starter_at(1));
	CHECK(starter_find("NES", "One.nes") && !strcmp(starter_find("NES", "One.nes")->author, "An Author"));
	CHECK(starter_find("NES", "One.nes")->bytes == 5);
	CHECK(!starter_find("NES", "Other.nes") && !starter_find("NES", "Gone.nes") && !starter_find("GB", "One.nes"));
	/* Its license, and its notice up to the rule above the whole text */
	{
		char out[STARTER_NOTICE_MAX], lic[256];
		const starter_game *g = starter_find("NES", "One.nes");
		starter_game bad = *g;

		snprintf(lic, sizeof lic, "%s/Licenses", dir);
		CHECK(!strcmp(g->license, "MIT") && !strcmp(g->notice, "One.txt"));
		CHECK(!starter_notice(lic, g, out, sizeof out));
		mkdir(lic, 0755);
		snprintf(p, sizeof p, "%s/Free Games", lic); mkdir(p, 0755);
		snprintf(p, sizeof p, "%s/Free Games/One.txt", lic); put(p, "One, by An Author\n\n--------\nMIT, whole");
		CHECK(starter_notice(lic, g, out, sizeof out) && !strcmp(out, "One, by An Author\n"));
		CHECK(!starter_notice(lic, NULL, out, sizeof out));
		/* The card's own copy, or a player's file of the same name and size */
		snprintf(bad.sha256, sizeof bad.sha256, "%s", "5994471abb01112afcc18159f6cc74b4f511b99806da59b3caf5a9c173cacfc5");
		snprintf(p, sizeof p, "%s/NES/One.nes", roms);
		CHECK(starter_same(p, &bad) == 1 && starter_same(p, g) == 0);
		put(p, "54321");
		CHECK(starter_same(p, &bad) == 0);
		put(p, "12345");
		CHECK(starter_same("/nonexistent", &bad) == -1);
	}
	/* Renamed on the card and on the list: still one of them */
	CHECK(!starter_rename(list, "NES", "Nope.nes", "X.nes"));
	CHECK(!starter_rename(list, "NES", "One.nes", "A|B.nes"));
	snprintf(p, sizeof p, "%s/NES/One.nes", roms);
	{
		char to[512];

		snprintf(to, sizeof to, "%s/NES/First.nes", roms);
		CHECK(rename(p, to) == 0);
	}
	CHECK(starter_read(list, roms) == 0);
	CHECK(starter_rename(list, "NES", "One.nes", "First.nes"));
	CHECK(starter_read(list, roms) == 1 && starter_find("NES", "First.nes"));
	CHECK(!strcmp(starter_find("NES", "First.nes")->author, "An Author"));
	/* To the longest name Rename takes (gamern.h's GR_NAME_MAX, and .nes) */
	{
		char from[512], to[512], name[176];

		memset(name, 'n', 160);
		snprintf(name + 160, sizeof name - 160, ".nes");
		snprintf(from, sizeof from, "%s/NES/First.nes", roms);
		snprintf(to, sizeof to, "%s/NES/%s", roms, name);
		CHECK(rename(from, to) == 0);
		CHECK(starter_rename(list, "NES", "First.nes", name));
		CHECK(starter_read(list, roms) == 1 && starter_find("NES", name));
		/* The player's own by its sum: off the list, the other lines kept */
		CHECK(!starter_forget(list, "NES", "Nope.nes"));
		CHECK(starter_forget(list, "NES", name) && starter_read(list, roms) == 0);
		{
			char text[2048];
			FILE *f = fopen(list, "r");
			size_t got = f ? fread(text, 1, sizeof text - 1, f) : 0;

			text[got] = '\0';
			if (f) fclose(f);
			CHECK(!strstr(text, name) && strstr(text, "game|NES|Other.nes|") && strstr(text, "video|NES|One.mp4|"));
		}
	}
	snprintf(p, sizeof p, "rm -rf '%s'", dir);
	if (system(p)) failures++;
	printf(failures ? "starter list: %d failed\n" : "starter list: ok\n", failures);
	return failures ? 1 : 0;
}
