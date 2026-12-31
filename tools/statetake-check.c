/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-statetake: a state the power went under before it had its name
 * (src/statetake.h). States made by Diatom's own code (diatom/src/statefile.c:
 * packed, the sum, the save mark), as <state>.tmp beside an older one, whole
 * and in each way the card can have a part of one, and what becomes of the
 * two. Plain C, scratch files under build-native/statetake. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include "../diatom/src/statefile.h"
#include "../src/statetake.h"

static int failures;
#define CHECK(c, what) do { if (c) printf("  ok   %s\n", what); \
	else { printf("  FAIL %s\n", what); failures++; } } while (0)

static const char *D = "build-native/statetake";
static char ST[256], TMP[300];
enum { T0 = 1766800000 };

static void put(const char *path, const uint8_t *p, size_t n, time_t t)
{
	FILE *f = fopen(path, "wb");
	struct timeval tv[2] = { { .tv_sec = t }, { .tv_sec = t } };

	if (!f || fwrite(p, 1, n, f) != n || fclose(f)) { perror(path); exit(2); }
	utimes(path, tv);
}

/* A state of `n` bytes from the core, as Diatom writes it; `sum` false: one
 * from before the sum */
static uint8_t *made(size_t n, int seed, bool sum, size_t *len)
{
	const size_t block = sum ? DIATOM_STATESUM : 0;
	uint8_t *f = calloc(1, SF_HEADER + n + block + SF_SAVEMARK);
	uint32_t r = (uint32_t)seed;
	size_t i;

	sf_header(f, "PPSSPP", "v1.20", n);
	for (i = 0; i < n; i++) {
		if (i % 4096 == 0) r = r * 1103515245u + 12345u;
		f[SF_HEADER + i] = i / 4096 % 3 ? (uint8_t)(r >> 16) : (uint8_t)(r >> (i % 24));
	}
	if (sum) memcpy(f + SF_HEADER + n, DIATOM_STATESUM_MAGIC, 4);
	memcpy(f + SF_HEADER + n + block, SF_SAVEMARK_MAGIC, 4);
	f[SF_HEADER + n + block + 4] = SF_SAVEMARK_KNOWN;
	*len = SF_HEADER + n + block + SF_SAVEMARK;
	f = sf_pack(f, len);
	sf_seal(f, *len);
	return f;
}

static bool is(const char *path, const uint8_t *p, size_t n)
{
	uint8_t *b = malloc(n + 1);
	FILE *f = fopen(path, "rb");
	size_t got = f ? fread(b, 1, n + 1, f) : 0;
	bool same = f && got == n && !memcmp(b, p, n);

	if (f) fclose(f);
	free(b);
	return same;
}

static bool gone(const char *path) { return access(path, F_OK) != 0; }

int main(void)
{
	size_t an, bn, on;
	uint8_t *a = made(300000, 7, true, &an), *b = made(3 << 20, 99, true, &bn),
	        *old = made(200000, 5, false, &on), *c = malloc(bn);
	struct stat st;

	mkdir("build-native", 0755);
	mkdir(D, 0755);
	snprintf(ST, sizeof ST, "%s/God of War (USA).iso.auto.state", D);
	snprintf(TMP, sizeof TMP, "%s.tmp", ST);
	unlink(ST);
	unlink(TMP);

	printf("a state written whole as the power went:\n");
	put(ST, a, an, T0);
	put(TMP, b, bn, T0 + 600);
	CHECK(state_take(ST), "it is taken");
	CHECK(is(ST, b, bn) && gone(TMP), "and is the game's state, the .tmp gone");
	CHECK(!stat(ST, &st) && st.st_mtime == T0 + 600, "with its own time, which Sync and the next start go by");
	CHECK(!state_take(ST) && is(ST, b, bn), "asked again there is none, and nothing changes");
	unlink(ST);
	put(TMP, b, bn, T0);
	CHECK(state_take(ST) && is(ST, b, bn) && gone(TMP), "a game's first state too, with none before it");

	printf("one the card has a part of:\n");
	put(ST, a, an, T0);
	put(TMP, b, bn - 1, T0 + 600);
	CHECK(!state_take(ST) && is(ST, a, an) && !gone(TMP), "a byte short: the old one stays, and so does the part");
	put(TMP, b, bn / 2, T0 + 600);
	CHECK(!state_take(ST) && is(ST, a, an), "half of it");
	put(TMP, b, 0, T0 + 600);
	CHECK(!state_take(ST) && is(ST, a, an), "nothing in it");
	put(TMP, b, 30, T0 + 600);
	CHECK(!state_take(ST) && is(ST, a, an), "less than a state's end");
	memcpy(c, b, bn);
	memset(c + (bn / 2 & ~(size_t)4095), 0, 4096);
	put(TMP, c, bn, T0 + 600);
	CHECK(!state_take(ST) && is(ST, a, an), "its whole length, 4 KB in the middle not written");
	memcpy(c, b, bn);
	c[bn - 1] ^= 1;
	put(TMP, c, bn, T0 + 600);
	CHECK(!state_take(ST) && is(ST, a, an), "its save mark another");
	put(TMP, old, on, T0 + 600);
	CHECK(!state_take(ST) && is(ST, a, an) && !gone(TMP), "one from before the sum, which nothing says is whole");

	printf("one that is not the newest:\n");
	put(TMP, b, bn, T0 - 60);
	CHECK(!state_take(ST) && is(ST, a, an) && !gone(TMP), "a state that came since, from another handheld, stays");
	put(TMP, b, bn, T0);
	CHECK(state_take(ST) && is(ST, b, bn), "of the same second it is the newer: it was written after it");

	printf("no such thing:\n");
	unlink(ST);
	CHECK(!state_take(ST) && gone(ST), "no state at all");
	mkdir(TMP, 0755);
	CHECK(!state_take(ST) && gone(ST), "a folder of that name");
	rmdir(TMP);
	CHECK(!state_take("") && !state_take(NULL), "no name");
	memset(c, 'x', 1200);
	c[1200] = 0;
	CHECK(!state_take((char *)c), "a name longer than a path");

	free(a); free(b); free(c); free(old);
	printf(failures ? "statetake: %d failed\n" : "ok: a whole state is taken, a part never\n", failures);
	return failures ? 1 : 0;
}
