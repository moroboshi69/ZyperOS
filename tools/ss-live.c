/* SPDX-License-Identifier: GPL-3.0-only */
/* The real ScreenScraper, asked by hand:
 *
 *     make ss-live
 *
 * A sign-in, the account read back, and two lookups, with the developer pair
 * and the account (SS_USER, SS_PASS) of .screenscraper.env: the working
 * copy's, else ~/'s. Nothing is printed of either, and the password is wiped
 * from memory here as well as in the module. No check runs this: it needs a
 * network and an account, and check-ss (tools/ss-check.c) asks the same with
 * a made-up pair and a stand-in for the server.
 */
#include "../src/ss.h"

#include "../src/db.h"
#include "../src/ssfetch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails;

static void ck(int cond, const char *what)
{
	if (!cond) { printf("  FAIL %s\n", what); fails++; }
}

/* This run's databases, named for the process. Set in main. */
static char DEV[64], LIB[64];

static void scrub(void)
{
	const char *suffix[] = { "", "-wal", "-shm" };
	char p[256];
	size_t i;

	for (i = 0; i < sizeof suffix / sizeof suffix[0]; i++) {
		snprintf(p, sizeof p, "%s%s", DEV, suffix[i]); unlink(p);
		snprintf(p, sizeof p, "%s%s", LIB, suffix[i]); unlink(p);
	}
}

/* One value out of .screenscraper.env: the working copy's (gitignored, and where
 * the Makefile reads the developer pair from) if there is one, else ~/'s. make
 * runs this from the repository root. Absent is not a failure. */
static bool env_value(const char *key, char *out, size_t n)
{
	char path[512], line[512];
	const char *home = getenv("HOME");
	FILE *f;
	size_t klen = strlen(key);

	out[0] = '\0';
	f = fopen(".screenscraper.env", "r");
	if (!f && home) {
		snprintf(path, sizeof path, "%s/.screenscraper.env", home);
		f = fopen(path, "r");
	}
	if (!f) return false;
	while (fgets(line, sizeof line, f)) {
		char *nl = strchr(line, '\n');

		if (nl) *nl = '\0';
		if (strncmp(line, key, klen) == 0 && line[klen] == '=') {
			snprintf(out, n, "%s", line + klen + 1);
			break;
		}
	}
	fclose(f);
	memset(line, 0, sizeof line);
	return out[0] != '\0';
}

int main(void)
{
	char user[SS_USER_MAX], pass[SS_PASS_MAX], err[160] = "";

	if (!ss_have_dev()) {
		printf("ss-live: this build has no developer pair (.screenscraper.env)\n");
		return 1;
	}
	if (!env_value("SS_USER", user, sizeof user) || !env_value("SS_PASS", pass, sizeof pass)) {
		printf("ss-live: no SS_USER and SS_PASS in .screenscraper.env\n");
		return 1;
	}
	snprintf(DEV, sizeof DEV, "/tmp/zyperos-ss-live-%ld-device.db", (long)getpid());
	snprintf(LIB, sizeof LIB, "/tmp/zyperos-ss-live-%ld-library.db", (long)getpid());
	scrub();
	if (!db_init(DEV, LIB, NULL)) {
		memset(pass, 0, sizeof pass);
		printf("ss-live: no database\n");
		return 1;
	}

	printf("the live sign-in:\n");
	if (!ss_sign_in(user, pass, err, sizeof err)) {
		printf("  did not sign in: %s\n", err);
		fails++;
	} else {
		ck(ss_signed_in(), "signed in");
		ck(strcmp(ss_user(), user) == 0, "under the account that was given");

		/* The point of storing it: a handheld that has been off still knows
		 * the account, because there is no token to re-ask for. */
		ss_creds_clear();
		ck(!ss_signed_in(), "clearing really clears it");
		ck(ss_creds_load(), "and it comes back from the database");
		ck(strcmp(ss_user(), user) == 0, "still the same account");

		/* And the whole round trip, against a game whose checksum this card
		 * has had an answer for since 2026-09-15. */
		{
			ss_result r;

			if (!ss_lookup("Genesis", "Gunstar Heroes (USA).zip",
			               0x1F3C05A1u, &r)) {
				ck(0, "the lookup did not answer");
			} else {
				ck(r.found, "a real lookup finds a real game");
				ck(r.name[0] != '\0', "and it has a name");
				ck(r.meta.year[0] != '\0', "and a year");
				ck(r.meta.synopsis[0] != '\0', "and prose");
				ck(r.art[0] != '\0', "and a cover to fetch");
				printf("  looked up %s (%s), %d characters, cover %s\n",
				       r.name, r.meta.year, (int)strlen(r.meta.synopsis),
				       r.art_region);
			}
			/* The retry, against the checksum that started it: this one is
			 * filed upstream under the first Kid Niki, and asking by name
			 * gets the right game. Three of this card's four wrong answers
			 * come back this way. */
			if (ss_lookup("NES", "Kid Niki 2 (Japan) (Translated).zip",
			              0xEFAD8ECEu, &r) && r.found) {
				ck(r.name_ok, "a flagged checksum answer is retried by name");
				ck(strstr(r.name, "Yancha Maru 2") != NULL,
				   "and the retry is the right game");
				printf("  retried by name: %s\n", r.name);
			}
		}
		/* Said out loud, because every assertion above is silent when it
		 * passes and a silent section reads exactly like a skipped one. The
		 * account name is not printed: it is half of a credential. */
		printf("  signed in, stored, and read back after a clear\n");
	}
	memset(pass, 0, sizeof pass);

	db_shutdown();
	scrub();
	if (fails) { printf("\n%d failed\n", fails); return 1; }
	printf("\nok: ScreenScraper answers\n");
	return 0;
}
