/* SPDX-License-Identifier: MIT */
/* check-unzip: the reader's unzip against archives made for it
 * (zip-fixtures.py): a good one read whole and compared, each broken one
 * refused with the reason it must give, and thousands of copies with bytes
 * changed at random, which must be read or refused and never crash. Built
 * with the address and undefined-behavior sanitizers, so a read past an end
 * is a failure and not luck.
 *
 *     unzip-check FIXTURES_DIR
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/unzip.h"

#define MOST (64u << 20)

static int failures;
static long mutations;

static void fail(const char *what, const char *detail)
{
	fprintf(stderr, "check-unzip: FAIL %s: %s\n", what, detail);
	failures++;
}

static unsigned char *slurp(const char *path, size_t *n)
{
	FILE *f = fopen(path, "rb");
	unsigned char *b;
	long len;

	*n = 0;
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	len = ftell(f);
	fseek(f, 0, SEEK_SET);
	b = malloc(len > 0 ? (size_t)len : 1);
	if (b && fread(b, 1, (size_t)len, f) != (size_t)len) {
		free(b);
		b = NULL;
	}
	fclose(f);
	if (b)
		*n = (size_t)len;
	return b;
}

static const char *err_name(bk_err e)
{
	/* (in bk_err's order: one more reason there is one more name here) */
	static const char *names[] = { "OK", "NO_FILE", "READ", "NOT_A_BOOK", "DAMAGED",
		"TOO_LARGE", "LOCKED", "SCRIPT", "NO_MEMORY" };

	return (size_t)e < sizeof(names) / sizeof(names[0]) ? names[e] : "?";
}

/* Every file of a good archive, against the same file beside it */
static void case_good(const char *dir, const char *zip_name, int count)
{
	char path[1024], flat[1024];
	bk_err why;
	bk_zip *z;

	snprintf(path, sizeof(path), "%s/%s", dir, zip_name);
	z = bk_zip_open(path, &why);
	if (!z) {
		fail(zip_name, bk_err_text(why));
		return;
	}
	if (bk_zip_count(z) != count)
		fail(zip_name, "the count of its files");
	for (int i = 0; i < bk_zip_count(z); i++) {
		const char *name = bk_zip_name(z, i);
		size_t n, want_n, k = 0;
		unsigned char *got = bk_zip_read(z, i, MOST, &n, &why), *want;

		snprintf(flat, sizeof(flat), "%s/expect/", dir);
		k = strlen(flat);
		for (const char *p = name; *p && k < sizeof(flat) - 3; p++) {
			if (*p == '/') {
				flat[k++] = '_';
				flat[k++] = '_';
			} else {
				flat[k++] = *p;
			}
		}
		flat[k] = 0;
		want = slurp(flat, &want_n);
		if (!got)
			fail(name, bk_err_text(why));
		else if (!want || n != want_n || memcmp(got, want, n) != 0 || got[n] != 0
		         || bk_zip_size(z, i) != n)
			fail(name, "its bytes are not the file's");
		free(got);
		/* Its start alone: the same bytes, as many as were asked for or as it has */
		for (size_t most = 1; want && most <= 200000; most = most * 7 + 3) {
			size_t head_n = 0, right = want_n < most ? want_n : most;
			unsigned char *head = bk_zip_read_head(z, i, most, &head_n);

			if (want_n == 0 ? head_n != 0 : (!head || head_n != right || memcmp(head, want, right) != 0 || head[head_n] != 0))
				fail(name, "its start is not the file's start");
			free(head);
		}
		free(want);
	}
	bk_zip_close(z);
}

static void case_find(const char *dir, const char *zip_name, const char *ask, const char *is)
{
	char path[1024];
	bk_zip *z;
	int i;

	snprintf(path, sizeof(path), "%s/%s", dir, zip_name);
	z = bk_zip_open(path, NULL);
	if (!z) {
		fail(zip_name, "did not open");
		return;
	}
	i = bk_zip_find(z, ask);
	if (i < 0 || strcmp(bk_zip_name(z, i), is) != 0)
		fail(ask, "not found by its name in another case");
	if (bk_zip_find(z, "no/such/file") != -1 || bk_zip_name(z, -1) || bk_zip_name(z, 9999)
	    || bk_zip_read(z, 9999, MOST, NULL, NULL))
		fail(zip_name, "a file that is not there was found");
	bk_zip_close(z);
}

static void case_fail(const char *dir, const char *zip_name, const char *entry, const char *want)
{
	char path[1024];
	bk_err why = BK_OK;
	bk_zip *z;

	snprintf(path, sizeof(path), "%s/%s", dir, zip_name);
	z = bk_zip_open(path, &why);
	if (strcmp(entry, "-") == 0) {
		if (z)
			fail(zip_name, "it opened");
		else if (strcmp(err_name(why), want) != 0)
			fail(zip_name, err_name(why));
	} else if (!z) {
		fail(zip_name, "it did not open");
	} else {
		size_t n = 1;
		void *got = bk_zip_read(z, bk_zip_find(z, entry), MOST, &n, &why);

		if (got)
			fail(zip_name, "the file was read");
		else if (strcmp(err_name(why), want) != 0 || n != 0)
			fail(zip_name, err_name(why));
		free(got);
	}
	bk_zip_close(z);
}

/* A file read with a limit of `most` bytes: read whole where `fits`, and
 * otherwise too large for that limit and still a good file with no such one */
static void case_limit(const char *dir, const char *zip_name, const char *entry, size_t most, int fits)
{
	char path[1024];
	bk_err why = BK_OK;
	bk_zip *z;
	size_t n = 1;
	void *got;
	int i;

	snprintf(path, sizeof(path), "%s/%s", dir, zip_name);
	z = bk_zip_open(path, &why);
	if (!z) {
		fail(zip_name, bk_err_text(why));
		return;
	}
	i = bk_zip_find(z, entry);
	got = bk_zip_read(z, i, most, &n, &why);
	if (fits && (!got || n != bk_zip_size(z, i)))
		fail(entry, "not read within a limit it fits");
	else if (!fits && got)
		fail(entry, "read with more packed bytes than its limit allows");
	else if (!fits && (why != BK_TOO_LARGE || n != 0))
		fail(entry, err_name(why));
	free(got);
	if (!fits) {
		got = bk_zip_read(z, i, MOST, &n, &why);
		if (!got || n != bk_zip_size(z, i))
			fail(entry, "not a good file with a larger limit");
		free(got);
	}
	bk_zip_close(z);
}

static uint64_t rng;
static unsigned rnd(void)
{
	rng = rng * 6364136223846793005ull + 1442695040888963407ull;
	return (unsigned)(rng >> 33);
}

static void damage(unsigned char *b, size_t n)
{
	int hits = 1 + (int)(rnd() % 4);

	while (hits--) {
		size_t at = rnd() % n;

		switch (rnd() % 4) {
		case 0: b[at] ^= (unsigned char)(1u << (rnd() % 8)); break;
		case 1: b[at] = (unsigned char)rnd(); break;
		case 2: b[at] = 0xFF; break;
		default: b[at] = 0; break;
		}
	}
}

/* Copies of an archive with bytes changed: open, read every file. Nothing
 * is asked of the result but that it is one. Half the copies are changed
 * near the end, where the list is. */
static void case_mutate(const char *dir, const char *zip_name, int count, unsigned seed)
{
	char path[1024], tmp[1024];
	size_t n;
	unsigned char *base, *copy;

	snprintf(path, sizeof(path), "%s/%s", dir, zip_name);
	snprintf(tmp, sizeof(tmp), "%s/mutated.zip", dir);
	base = slurp(path, &n);
	copy = malloc(n ? n : 1);
	if (!base || !copy || n < 100) {
		fail(zip_name, "no archive to change");
		free(base);
		free(copy);
		return;
	}
	rng = seed;
	for (int k = 0; k < count; k++) {
		size_t len = n;
		FILE *f;
		bk_zip *z;

		memcpy(copy, base, n);
		if (k % 2)
			damage(copy + n - 1200, 1200);
		else
			damage(copy, n);
		if (k % 7 == 0)
			len = n - rnd() % 600;
		f = fopen(tmp, "wb");
		if (!f || fwrite(copy, 1, len, f) != len) {
			fail(tmp, "could not write the copy");
			if (f)
				fclose(f);
			break;
		}
		fclose(f);
		z = bk_zip_open(tmp, NULL);
		for (int i = 0; i < bk_zip_count(z); i++) {
			size_t got_n;
			unsigned char *got = bk_zip_read(z, i, 4u << 20, &got_n, NULL);

			if (got && got[got_n] != 0)
				fail(zip_name, "no 0 after a file's bytes");
			free(got);
			/* And its start alone, of a few sizes */
			got = bk_zip_read_head(z, i, 1 + rnd() % 70000, &got_n);
			if (got && got[got_n] != 0)
				fail(zip_name, "no 0 after a file's first bytes");
			free(got);
		}
		bk_zip_close(z);
		mutations++;
	}
	remove(tmp);
	free(base);
	free(copy);
}

static void case_inflate(const char *dir, const char *name, const char *want_name, size_t size, int count, unsigned seed)
{
	char path[1024];
	size_t n, want_n;
	unsigned char *in, *want, *out = malloc(size + 1), *copy;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	in = slurp(path, &n);
	snprintf(path, sizeof(path), "%s/%s", dir, want_name);
	want = slurp(path, &want_n);
	copy = malloc(n ? n : 1);
	if (!in || !want || !out || !copy || want_n != size) {
		fail(name, "no stream to read");
	} else if (count == 0) {
		if (!bk_inflate(in, n, out, size) || memcmp(out, want, size) != 0)
			fail(name, "did not inflate to its bytes");
		/* Room for one byte fewer, one more, and a stream cut short */
		if (bk_inflate(in, n, out, size - 1) || bk_inflate(in, n, out, size + 1)
		    || bk_inflate(in, n - 1, out, size) || bk_inflate(in, 0, out, 0))
			fail(name, "a stream that does not fit was taken");
	} else {
		rng = seed;
		for (int k = 0; k < count; k++) {
			memcpy(copy, in, n);
			damage(copy, k % 3 ? n : (n < 300 ? n : 300));
			bk_inflate(copy, k % 5 ? n : n - rnd() % (n / 2), out, size);
			mutations++;
		}
	}
	free(in);
	free(want);
	free(out);
	free(copy);
}

int main(int argc, char **argv)
{
	char path[1024], line[512];
	FILE *cases;
	int n_cases = 0;

	if (argc != 2) {
		fprintf(stderr, "usage: unzip-check FIXTURES_DIR\n");
		return 2;
	}
	snprintf(path, sizeof(path), "%s/cases.txt", argv[1]);
	cases = fopen(path, "r");
	if (!cases) {
		fprintf(stderr, "check-unzip: no %s\n", path);
		return 2;
	}
	/* The CRC of the nine digits, which every description of CRC-32 gives */
	if (bk_crc32(0, "123456789", 9) != 0xCBF43926ul)
		fail("crc32", "not the known value");
	while (fgets(line, sizeof(line), cases)) {
		char kind[32] = "", a[256] = "", b[256] = "", c[256] = "";

		if (sscanf(line, "%31s %255s %255s %255s", kind, a, b, c) < 2)
			continue;
		n_cases++;
		if (strcmp(kind, "good") == 0)
			case_good(argv[1], a, atoi(b));
		else if (strcmp(kind, "find") == 0)
			case_find(argv[1], a, b, c);
		else if (strcmp(kind, "fail") == 0)
			case_fail(argv[1], a, b, c);
		else if (strcmp(kind, "fits") == 0 || strcmp(kind, "over") == 0)
			case_limit(argv[1], a, b, (size_t)atol(c), kind[0] == 'f');
		else if (strcmp(kind, "mutate") == 0)
			case_mutate(argv[1], a, atoi(b), (unsigned)atoi(c));
		else if (strcmp(kind, "inflate") == 0)
			case_inflate(argv[1], a, c[0] ? c : "raw.bin", (size_t)atol(b), 0, 0);
		else if (strcmp(kind, "inflate-mutate") == 0)
			case_inflate(argv[1], a, "raw.bin", 200000, atoi(b), (unsigned)atoi(c));
		else
			fail(kind, "a case this check does not know");
	}
	fclose(cases);
	if (failures) {
		fprintf(stderr, "check-unzip: %d failed\n", failures);
		return 1;
	}
	printf("check-unzip: PASS (%d cases, %ld changed copies)\n", n_cases, mutations);
	return 0;
}
