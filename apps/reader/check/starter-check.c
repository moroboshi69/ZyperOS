/* SPDX-License-Identifier: MIT */
/* check-starter: the pack's books copied into a folder (src/starter.c):
 * every book and nothing else, a book that is there left as it is, a second
 * run copying none, and a folder that cannot be written leaving no half
 * file.
 *
 *     starter-check SCRATCH_DIR
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../src/starter.h"

static int failures;

static void put(const char *dir, const char *name, const char *text)
{
	char path[1024];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	f = fopen(path, "wb");
	fwrite(text, 1, strlen(text), f);
	fclose(f);
}

static int holds(const char *dir, const char *name, const char *text)
{
	char path[1024], got[256] = "";
	FILE *f;
	size_t n;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	if (!(f = fopen(path, "rb")))
		return text == NULL;
	n = fread(got, 1, sizeof(got) - 1, f);
	got[n] = 0;
	fclose(f);
	return text && strcmp(got, text) == 0;
}

#define EXPECT(what) do { if (!(what)) { fprintf(stderr, "check-starter: FAIL %s\n", #what); failures++; } } while (0)

int main(int argc, char **argv)
{
	char from[512], to[512], locked[512];

	if (argc != 2)
		return 2;
	snprintf(from, sizeof(from), "%s/pack", argv[1]);
	snprintf(to, sizeof(to), "%s/Books", argv[1]);
	snprintf(locked, sizeof(locked), "%s/locked", argv[1]);
	mkdir(argv[1], 0755);
	mkdir(from, 0755);
	mkdir(to, 0755);
	mkdir(locked, 0555);
	put(from, "alice.epub", "alice");
	put(from, "dom.epub", "dom");
	put(from, "notes.txt", "not a book");
	put(from, ".hidden.epub", "hidden");
	put(to, "dom.epub", "the player's own");
	EXPECT(bk_starter_copy(from, to) == 1);
	EXPECT(holds(to, "alice.epub", "alice"));
	EXPECT(holds(to, "dom.epub", "the player's own"));
	EXPECT(holds(to, "notes.txt", NULL) && holds(to, ".hidden.epub", NULL) && holds(to, "alice.epub.part", NULL));
	EXPECT(bk_starter_copy(from, to) == 0);
	/* A folder that takes no file: said, and nothing half left */
	EXPECT(bk_starter_copy(from, locked) == -1);
	EXPECT(holds(locked, "alice.epub", NULL) && holds(locked, "alice.epub.part", NULL));
	EXPECT(bk_starter_copy("/no/such/folder", to) == 0);
	if (failures)
		return 1;
	printf("check-starter: PASS (8 things held)\n");
	return 0;
}
