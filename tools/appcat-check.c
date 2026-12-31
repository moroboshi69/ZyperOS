/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-appcat, and the handheld's reader of the app store's list as
 * a command, for the catalog's robot (the zyperos-apps repository), which
 * builds this file by this repository's own rule and asks it everything it
 * wants to know of a list. The catalog has no reader of its own to keep in
 * step: what this says of a list is what a handheld makes of it.
 *
 *     appcat-check                           the check
 *     appcat-check FILE KEYS [LEVEL]         FILE as a handheld of API level
 *                                            LEVEL (1) takes it off the
 *                                            network: its signature against
 *                                            the keys in KEYS, then its lines
 *     appcat-check --lines FILE [LEVEL]      FILE's lines alone, held to
 *                                            every rule but the signature:
 *                                            for a list before it is signed
 *     appcat-check --keep KEPT NEW KEYS [LEVEL]
 *                                            whether a handheld whose card
 *                                            keeps KEPT would keep NEW in
 *                                            its place
 *
 * What it prints is an interface: the catalog's tools read it, so a line's
 * form changes only with them.
 *
 * The first line is the verdict, and the exit status says the same:
 *
 *     OK: <n> apps, seq <seq>, API level <level>, signed by key <key id>
 *             FILE KEYS: a key in KEYS signed these bytes, and they are a
 *             list by every rule. 0.
 *     UNSIGNED: <n> apps, seq <seq>, API level <level>, no signature checked
 *             --lines: the lines are a list's by every rule. Nothing was
 *             verified, whether FILE has a sign line or not, and no word of
 *             this line is a verified list's: it never starts with "OK". 0.
 *     KEPT: <n> apps, seq <seq>, API level <level>, signed by key <key id>
 *             --keep: appcat_keep kept NEW (its signature, its lines, and
 *             a seq not lower than KEPT's). 0.
 *     anything else
 *             The reader's reason, one line, and 1: for --keep, why NEW is
 *             not kept ("... is lower than the kept list's ..."). A wrong
 *             use is 2, with the usage on stderr and nothing on stdout.
 *
 * After a verdict of the first three kinds, one line for each thing the
 * list holds (NEW's, for --keep), in the list's order, apps first:
 *
 *     app <id> <build> offered
 *     app <id> <build> stopped <reason>
 *     left <id>
 *     stop <id> <build> <reason>
 *
 * "stopped" is a record whose own build a stop line covers, with that
 * line's reason: the list has it and no handheld offers it. "offered" is
 * every other record (whether one handheld shows it is also its level and
 * what it has: appcat_fits). A reason is the rest of its line and may hold
 * spaces; an id and a build never do. A line that starts with another word
 * is a later version's: read past it.
 *
 * Both file commands refuse what a handheld would read past, a line whose
 * keyword it does not know: here the reader is as new as any line there is,
 * so that is a keyword spelled wrong. --keep does not: it answers for a
 * handheld, which reads past it.
 *
 * --lines reads a list that has no sign line yet with a stand-in for one,
 * of a sign line's exact length, so a list that would pass 2 MiB once
 * signed is refused before it is. The reader itself (src/appcat.c) is not
 * asked to take an unsigned list, and never does.
 *
 * --keep is appcat_keep itself, on a card made for the question in a
 * scratch folder ($TMPDIR, or /tmp) and removed after: KEPT's bytes are put
 * where a card keeps a list, as they are, and NEW is given as off the
 * network. So a KEPT that does not verify is no floor, as on a card, and
 * "-" for KEPT is a card that keeps none.
 *
 * The check holds the handheld's reader of the app store's list
 * (src/appcat.h) to its header. Its keys are made here, in the check's own
 * folder under build-native, new at every run: nobody's image trusts them.
 *
 * 1. A list it reads: the contract's own example (docs/apps.md) made whole,
 *    with a runtime's game, a stopped app's safe version, a shared runtime,
 *    a left line, a stop line and a line of a later level, signed and
 *    verified, every field compared.
 * 2. The signature: every byte of the signed list changed in turn, a list
 *    signed by a key the image lacks, another key's signature under a
 *    trusted key's id, a key file that holds another key, the same signature
 *    spelled another way, no sign line, text after it, and System Update's
 *    folder of keys, by each of its names.
 * 3. Lists it refuses, each signed (so only its lines are wrong) and each
 *    with the words of its reason: the first three lines, a record's rules,
 *    the lines outside a record, the end count, the bytes.
 * 4. Every limit at its edge: read at it, refused a step over.
 * 5. What the store and an install ask: an app by its id, a runtime, left,
 *    an update, what fits a handheld, and a stop line that names a build
 *    above, below and equal to the one asked about and the one offered.
 * 6. The kept copy: kept only when it verified, read whole and is not older
 *    than the one kept; read back with its signature checked again; a kept
 *    file changed on the card; a block too small.
 * 7. Four thousand changed copies of the signed list, by the same steps
 *    every run: bits turned, bytes put in and taken out, lines cut, doubled,
 *    moved and removed, the file cut short and doubled. Each is given in a
 *    block of exactly its size with no NUL after it, the arena and the
 *    reason's block exact too, so under the address sanitizer a read or a
 *    write one byte past any of them fails. None verifies; what is read
 *    holds every rule; what is refused leaves nothing and has a reason; and
 *    none is kept.
 * 8. The command: each of its three questions, the lines it prints for
 *    them, and that a list read with --lines is never said to be OK. */
#include "appcat.h"
#include "signed/listsign.h"

#include <dirent.h>
#include <errno.h>
#include <ftw.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <openssl/evp.h>
#include <openssl/pem.h>

static int fails;

static void check(int ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}

/* ---- the check's folder, its keys and its lists ---------------------------------- */

#define T        "build-native/appcat-check.d"
#define KEYS     T "/keys"            /* what the image trusts */
#define ELSE     T "/else"            /* a key the image lacks */
#define SWAPPED  T "/swapped"         /* the trusted key's name on another key */
#define STORE    T "/card/Apps/.store"

static EVP_PKEY *KEY, *OTHER;
static char KEY_ID[LISTSIGN_KEYID + 1], OTHER_ID[LISTSIGN_KEYID + 1];

static int write_file(const char *path, const char *text, size_t n)
{
	FILE *f = fopen(path, "wb");
	int ok = f && fwrite(text, 1, n, f) == n;

	if (f) ok = fclose(f) == 0 && ok;
	return ok;
}

static int file_is(const char *path, const char *text, size_t n)
{
	static char got[APPCAT_FILE_MAX + 1];
	FILE *f = fopen(path, "rb");
	size_t r;

	if (!f) return 0;
	r = fread(got, 1, sizeof got, f);
	fclose(f);
	return r == n && !memcmp(got, text, n);
}

static int put_key(EVP_PKEY *k, const char *path)
{
	FILE *f = fopen(path, "w");
	int ok = f && PEM_write_PUBKEY(f, k) == 1;

	if (f) ok = fclose(f) == 0 && ok;
	return ok;
}

/* A new Ed25519 key, its public half in dir as <its id>.pem */
static EVP_PKEY *new_key(const char *dir, char id[LISTSIGN_KEYID + 1])
{
	EVP_PKEY_CTX *c = EVP_PKEY_CTX_new_id(EVP_PKEY_ED25519, NULL);
	char tmp[256], path[256];
	EVP_PKEY *k = NULL;

	if (!c || EVP_PKEY_keygen_init(c) != 1 || EVP_PKEY_keygen(c, &k) != 1) k = NULL;
	EVP_PKEY_CTX_free(c);
	if (!k) return NULL;
	snprintf(tmp, sizeof tmp, "%s/new", dir);
	if (!put_key(k, tmp) || !listsign_key_id(tmp, id)) return NULL;
	snprintf(path, sizeof path, "%s/%s.pem", dir, id);
	return rename(tmp, path) ? NULL : k;
}

/* The n bytes at buf signed by k under the id: the sign line put after
 * them, and the whole's length */
static size_t sign_as(char *buf, size_t n, EVP_PKEY *k, const char *id)
{
	unsigned char sig[LISTSIGN_SIG];
	char b64[LISTSIGN_B64 + 1];
	EVP_MD_CTX *ctx = EVP_MD_CTX_new();
	size_t sn = sizeof sig;

	if (!ctx || EVP_DigestSignInit(ctx, NULL, NULL, NULL, k) != 1 ||
	    EVP_DigestSign(ctx, sig, &sn, (const unsigned char *)buf, n) != 1 || sn != sizeof sig) {
		printf("  FAIL the check could not sign\n");
		exit(1);
	}
	EVP_MD_CTX_free(ctx);
	listsign_sig_to_b64(sig, b64);
	return n + (size_t)snprintf(buf + n, 5 + LISTSIGN_KEYID + 1 + LISTSIGN_B64 + 2, "sign %s %s\n", id, b64);
}

static size_t sign(char *buf, size_t n)
{
	return sign_as(buf, n, KEY, KEY_ID);
}

#define X8(s) s s s s s s s s
#define SHA_PACK   X8("9f2c7b1e")
#define SHA_ICON   X8("0a1b2c3d")
#define SHA_SHOT1  X8("11aa22bb")
#define SHA_SHOT2  X8("33cc44dd")
#define SHA_GAME   X8("5e6f7a8b")
#define SHA_MOSS   X8("c0ffee00")
#define SHA_GODOT  X8("0d0d0d07")
#define AT "https://apps.example.org/releases/download/"

#define HEAD "zyper-catalog 1\nseq 1842\napi 1\n"
/* docs/apps.md's example, its hashes and addresses written out */
#define BLOCK_DROP \
	"app block-drop 32 3.2.0\n" \
	"name Block Drop\n" \
	"by kaori\n" \
	"kind games\n" \
	"what Puzzle game\n" \
	"line Falling blocks, forty lines, one more try.\n" \
	"asks rumble When a line clears\n" \
	"asks lights They count your lines\n" \
	"runtime native\n" \
	"size 1887436 2201000\n" \
	"sha256 " SHA_PACK "\n" \
	"url " AT "c1842/block-drop-32.zyper\n" \
	"icon " SHA_ICON " 2114 " AT "c1842/block-drop-32.icon.png\n" \
	"shot " SHA_SHOT1 " 48211 " AT "c1842/block-drop-32.1.png\n" \
	"shot " SHA_SHOT2 " 51877 " AT "c1842/block-drop-32.2.png\n" \
	"tested pixel2 brick r36s\n" \
	"license GPL-3.0-or-later\n" \
	"source https://git.example.org/kaori/block-drop\n" \
	"board 345\n" \
	"end-app\n"
/* A runtime's game, its words not English, with a card folder, two needs
 * and a key of a later level */
#define LEITOR \
	"app leitor 107 2.0-rc.1+b7\n" \
	"url " AT "c1840/leitor-107.zyper\n" \
	"sha256 " SHA_GAME "\n" \
	"size 734003 734003\n" \
	"runtime godot-4\n" \
	"api 1\n" \
	"line L\xc3\xaa mang\xc3\xa1s e quadrinhos do cart\xc3\xa3o.\n" \
	"what Leitor\n" \
	"kind apps\n" \
	"by \xe9\xa6\x99\xe7\xb9\x94\n" \
	"name Leitor de Mang\xc3\xa1\n" \
	"folder Comic Books\n" \
	"needs stick\n" \
	"needs touch-2\n" \
	"achievements 12\n" \
	"asks internet Para baixar cap\xc3\xadtulos novos\n" \
	"end-app\n"
/* The least a record has; the safe version of an app whose build 9 is stopped */
#define MOSS \
	"app moss-quest 12 1.4.0\n" \
	"name Moss Quest\n" \
	"by ren\n" \
	"kind games\n" \
	"what Adventure\n" \
	"line A small walk in a big wood.\n" \
	"runtime native\n" \
	"size 5120000 5120000\n" \
	"sha256 " SHA_MOSS "\n" \
	"url " AT "c1838/moss-quest-12.zyper\n" \
	"end-app\n"
#define STOP "stop moss-quest 9 It sent data it did not say it would.\n"
#define REST \
	"runtime godot-4 " SHA_GODOT " 41234567 " AT "c1700/godot-4.zyrt\n" \
	"left dice-tray\n" \
	STOP \
	"mirror https://mirror.example.net/apps\n"
#define END "end 3\n"
#define GOOD HEAD BLOCK_DROP LEITOR MOSS REST END

/* Room for any list a test makes, and its sign line */
static char BUF[APPCAT_FILE_MAX + 4096];
static _Alignas(16) char ARENA[APPCAT_ARENA_MAX];

/* GOOD into buf with the first `from` made `to`, and signed: its length.
 * A `from` that is not there is the check's own mistake. */
static size_t variant(char *buf, const char *from, const char *to)
{
	const char *at = from ? strstr(GOOD, from) : NULL;
	size_t n;

	if (from && !at) {
		printf("  FAIL the check's own list has no \"%s\"\n", from);
		exit(1);
	}
	if (!from) {
		memcpy(buf, GOOD, sizeof GOOD - 1);
		return sign(buf, sizeof GOOD - 1);
	}
	n = (size_t)(at - GOOD);
	memcpy(buf, GOOD, n);
	memcpy(buf + n, to, strlen(to));
	n += strlen(to);
	memcpy(buf + n, at + strlen(from), sizeof GOOD - 1 - (size_t)(at - GOOD) - strlen(from));
	n += sizeof GOOD - 1 - (size_t)(at - GOOD) - strlen(from);
	return sign(buf, n);
}

static int line_of(const char *text, const char *what)
{
	const char *at = strstr(text, what), *p;
	int line = 1;

	for (p = text; at && p < at; p++)
		if (*p == '\n') line++;
	return at ? line : 0;
}

static const appcat ZERO;

/* ---- 1. a list it reads -------------------------------------------------------------- */

static const char *str(const char *s) { return s ? s : ""; }

#define STR(f)                                                                      \
	do {                                                                            \
		if (!got->f || strcmp(got->f, str(want->f))) {                              \
			printf("       %s: \"%s\", not \"%s\"\n", #f, str(got->f), str(want->f)); \
			same = 0;                                                               \
		}                                                                           \
	} while (0)
#define NUM(f)                                                                      \
	do {                                                                            \
		if (got->f != want->f) {                                                    \
			printf("       %s: %ld, not %ld\n", #f, (long)got->f, (long)want->f);   \
			same = 0;                                                               \
		}                                                                           \
	} while (0)

static int same_app(const appcat_app *got, const appcat_app *want)
{
	int same = 1, i;

	STR(id); NUM(build); STR(version); STR(name); STR(by); STR(kind); STR(what); STR(line); NUM(api); STR(runtime);
	NUM(nasks);
	for (i = 0; i < ZYPACK_ASKS; i++) { STR(asks[i].what); STR(asks[i].reason); }
	STR(folder);
	NUM(nneeds);
	for (i = 0; i < ZYPACK_NEEDS; i++) STR(needs[i]);
	NUM(size); NUM(on_card); STR(sha256); STR(url);
	STR(icon.sha256); NUM(icon.size); STR(icon.url);
	NUM(nshots);
	for (i = 0; i < APPCAT_SHOTS; i++) { STR(shots[i].sha256); NUM(shots[i].size); STR(shots[i].url); }
	NUM(ntested);
	for (i = 0; i < APPCAT_TESTED; i++) STR(tested[i]);
	STR(license); STR(source); NUM(board); NUM(stopped); NUM(unknown);
	return same;
}

static const appcat_app WANT[3] = {
	{ .id = "block-drop", .build = 32, .version = "3.2.0", .name = "Block Drop", .by = "kaori", .kind = "games",
	  .what = "Puzzle game", .line = "Falling blocks, forty lines, one more try.", .api = 1, .runtime = "native",
	  .asks = { { "rumble", "When a line clears" }, { "lights", "They count your lines" } }, .nasks = 2,
	  .size = 1887436, .on_card = 2201000, .sha256 = SHA_PACK, .url = AT "c1842/block-drop-32.zyper",
	  .icon = { SHA_ICON, 2114, AT "c1842/block-drop-32.icon.png" },
	  .shots = { { SHA_SHOT1, 48211, AT "c1842/block-drop-32.1.png" },
	             { SHA_SHOT2, 51877, AT "c1842/block-drop-32.2.png" } },
	  .nshots = 2, .tested = { "pixel2", "brick", "r36s" }, .ntested = 3,
	  .license = "GPL-3.0-or-later", .source = "https://git.example.org/kaori/block-drop", .board = 345 },
	{ .id = "leitor", .build = 107, .version = "2.0-rc.1+b7", .name = "Leitor de Mang\xc3\xa1",
	  .by = "\xe9\xa6\x99\xe7\xb9\x94", .kind = "apps", .what = "Leitor",
	  .line = "L\xc3\xaa mang\xc3\xa1s e quadrinhos do cart\xc3\xa3o.", .api = 1, .runtime = "godot-4",
	  .asks = { { "internet", "Para baixar cap\xc3\xadtulos novos" } }, .nasks = 1,
	  .folder = "Comic Books", .needs = { "stick", "touch-2" }, .nneeds = 2,
	  .size = 734003, .on_card = 734003, .sha256 = SHA_GAME, .url = AT "c1840/leitor-107.zyper", .unknown = 1 },
	{ .id = "moss-quest", .build = 12, .version = "1.4.0", .name = "Moss Quest", .by = "ren", .kind = "games",
	  .what = "Adventure", .line = "A small walk in a big wood.", .api = 1, .runtime = "native",
	  .size = 5120000, .on_card = 5120000, .sha256 = SHA_MOSS, .url = AT "c1838/moss-quest-12.zyper" },
};

/* The whole of GOOD as a list read: every field of it */
static int same_good(const appcat *cat)
{
	int same = 1, i;

	if (cat->format != 1 || cat->seq != 1842 || cat->api != 1 || cat->napps != 3 || cat->nruntimes != 1 ||
	    cat->nleft != 1 || cat->nstops != 1 || cat->unknown != 1 || strcmp(cat->keyid, KEY_ID) ||
	    cat->unknown_line != line_of(GOOD, "achievements 12")) {
		printf("       the list's own: format %d seq %lld api %d, %d apps, %d runtimes, %d left, %d stops, "
		       "%d read past (first on line %d), key %s\n", cat->format, cat->seq, cat->api, cat->napps,
		       cat->nruntimes, cat->nleft, cat->nstops, cat->unknown, cat->unknown_line, cat->keyid);
		return 0;
	}
	for (i = 0; i < 3; i++) same = same_app(&cat->apps[i], &WANT[i]) && same;
	if (strcmp(cat->runtimes[0].name, "godot-4") || strcmp(cat->runtimes[0].file.sha256, SHA_GODOT) ||
	    cat->runtimes[0].file.size != 41234567 || strcmp(cat->runtimes[0].file.url, AT "c1700/godot-4.zyrt")) same = 0;
	if (strcmp(cat->left[0], "dice-tray")) same = 0;
	if (strcmp(cat->stops[0].id, "moss-quest") || cat->stops[0].build != 9 ||
	    strcmp(cat->stops[0].reason, "It sent data it did not say it would.")) same = 0;
	return same;
}

static void reads(void)
{
	char why[APPCAT_WHY_MAX];
	appcat cat;
	size_t n = variant(BUF, NULL, NULL);
	appcat_result v, p;

	printf("a list it reads\n");
	check(appcat_has_key(KEYS), "the image has a key of the store's: there is a store");
	v = appcat_verify(BUF, n, KEYS, why, sizeof why);
	if (v != APPCAT_OK) printf("       not verified: %s\n", why);
	check(v == APPCAT_OK && why[0] == '\0', "the contract's example made whole, signed with a key made here: it verifies");
	p = appcat_parse(BUF, n, 1, ARENA, sizeof ARENA, &cat, why, sizeof why);
	if (p != APPCAT_OK) printf("       refused: %s\n", why);
	check(p == APPCAT_OK && why[0] == '\0' && same_good(&cat),
	      "every field of it: three records, a shared runtime, a left line, a stop line");
	check(p == APPCAT_OK && cat.apps[1].unknown == 1 && cat.unknown == 1,
	      "a record's key of a later level is read past and counted, and a line of one outside a record");
	p = appcat_parse(BUF, n, 1, ARENA, appcat_arena(BUF, n), &cat, why, sizeof why);
	check(p == APPCAT_OK && same_good(&cat), "the same in a block of appcat_arena's size, and no more");
	check(appcat_seq(BUF, n, 1) == 1842 && appcat_seq(BUF, n, 2) == 0 && appcat_seq(BUF, 20, 1) == 0 &&
	      appcat_seq("zyper-catalog 2\nseq 9\napi 1\n", 28, 1) == 0 && appcat_seq("seq 9\n", 6, 1) == 0 &&
	      appcat_seq("zyper-catalog 1\nseq 9\0\napi 1\n", 29, 1) == 0 && appcat_seq(NULL, 0, 1) == 0,
	      "its seq from its first three lines alone; none for another level's, another format's, or a text cut short");
	n = (size_t)(strstr(BUF, "\nsign ") + 1 - BUF);
	memcpy(ARENA, BUF, n + 111);
	p = appcat_parse_in(ARENA, n + 111, sizeof ARENA, 1, &cat, why, sizeof why);
	check(p == APPCAT_OK && same_good(&cat) && cat.apps[0].id > ARENA && cat.apps[0].id < ARENA + n,
	      "read where it lies, for the reader of a file: its strings are the block's own bytes");
	memcpy(BUF, HEAD "end 0\n", sizeof HEAD "end 0\n" - 1);
	n = sign(BUF, sizeof HEAD "end 0\n" - 1);
	p = appcat_parse(BUF, n, 1, ARENA, sizeof ARENA, &cat, why, sizeof why);
	check(appcat_verify(BUF, n, KEYS, NULL, 0) == APPCAT_OK && p == APPCAT_OK && cat.napps == 0 && cat.seq == 1842,
	      "a list with no app yet: end 0");
}

/* ---- 2. the signature ------------------------------------------------------------------ */

static int has(const char *why, const char *w1, const char *w2)
{
	return (!w1 || strstr(why, w1)) && (!w2 || strstr(why, w2));
}

static void not_verified(const char *text, size_t n, const char *keys, appcat_result want,
                         const char *w1, const char *w2, const char *what)
{
	char why[APPCAT_WHY_MAX];
	appcat_result got = appcat_verify(text, n, keys, why, sizeof why);
	int ok = got == want && has(why, w1, w2) && strstr(why, "apps list: ") == why;

	if (!ok) printf("       result %d, \"%s\"\n", (int)got, why);
	check(ok, what);
}

static void signature(void)
{
	static char good[sizeof GOOD + 256], buf[2 * sizeof GOOD + 512];
	size_t n = variant(good, NULL, NULL), body = sizeof GOOD - 1, i, passed = 0;
	char path[256];

	printf("the signature\n");
	for (i = 0; i < n; i++) {
		memcpy(buf, good, n);
		buf[i] = (char)(buf[i] ^ (1 << (i % 8)));
		if (appcat_verify(buf, n, KEYS, NULL, 0) == APPCAT_OK) passed++;
	}
	if (passed) printf("       %lu of %lu changed lists verified\n", (unsigned long)passed, (unsigned long)n);
	check(!passed, "a bit turned in each byte of the signed list in turn, the sign line's too: none verifies");

	memcpy(buf, GOOD, body);
	n = sign_as(buf, body, OTHER, OTHER_ID);
	not_verified(buf, n, KEYS, APPCAT_UNTRUSTED, "signed with key", "which this ZyperOS does not have",
	             "signed by a key the image lacks");
	check(appcat_verify(buf, n, ELSE, NULL, 0) == APPCAT_OK, "...which verifies where that key is trusted");
	n = sign_as(buf, body, OTHER, KEY_ID);
	not_verified(buf, n, KEYS, APPCAT_UNTRUSTED, "the signature does not match", NULL,
	             "another key's signature under the trusted key's id");
	not_verified(buf, n, SWAPPED, APPCAT_UNTRUSTED, "holds another key", NULL,
	             "a key file with the trusted key's name and another key inside");

	n = variant(buf, NULL, NULL);
	/* The 86th character carries four bits nobody reads: B is A with one set */
	buf[n - 4] = (char)(buf[n - 4] + 1);
	not_verified(buf, n, KEYS, APPCAT_BAD, "no sign line", NULL,
	             "the same signature spelled another way in base64: not the bytes that were signed for");
	not_verified(GOOD, body, KEYS, APPCAT_BAD, "no sign line", "not signed", "a list with no sign line");
	n = variant(buf, NULL, NULL);
	memcpy(buf + n, "left block-drop\n", 16);
	not_verified(buf, n + 16, KEYS, APPCAT_BAD, "no sign line", NULL, "a line after the sign line");
	n = variant(buf, NULL, NULL);
	memcpy(buf + n, buf + n - 111, 111);
	not_verified(buf, n + 111, KEYS, APPCAT_UNTRUSTED, "does not match", NULL, "the sign line twice");
	n = variant(buf, NULL, NULL);
	not_verified(buf, n - 1, KEYS, APPCAT_BAD, "cut short", NULL, "the last newline cut off");
	not_verified(buf, 0, KEYS, APPCAT_BAD, "it is empty", NULL, "no bytes at all");

	/* System Update's keys, with the very key that signed the list in them */
	n = variant(buf, NULL, NULL);
	not_verified(buf, n, T "/update-keys", APPCAT_BAD, "System Update's", "never the update keys",
	             "System Update's folder of keys as the store's (update-keys): refused before a key is read");
	not_verified(buf, n, T "/update-keys/", APPCAT_BAD, "System Update's", NULL, "...with a slash after it");
	not_verified(buf, n, T "/update/keys", APPCAT_BAD, "System Update's", NULL,
	             "...and by its name in the repository (update/keys)");
	not_verified(buf, n, "", APPCAT_BAD, "no folder", NULL, "no folder of keys named");
	check(!appcat_has_key(T "/update-keys") && !appcat_has_key(T "/update/keys"),
	      "System Update's folder is no key of the store's, whatever is in it");
	check(!appcat_has_key(T "/empty") && !appcat_has_key(T "/not-there"),
	      "a folder with no key, and none at all: an image with no store");
	snprintf(path, sizeof path, T "/misnamed/%s.pem", KEY_ID);
	check(!appcat_has_key(SWAPPED) && appcat_has_key(ELSE),
	      "a key file that holds another key is none; a key under its own id is one");
}

/* ---- 3. lists it refuses ----------------------------------------------------------------- */

/* A signed list (so only its lines are wrong) that the reader refuses, with
 * these words in its reason, and nothing of it left */
static void refused_at(const char *text, size_t n, int level, appcat_result want,
                       const char *w1, const char *w2, const char *what)
{
	char why[APPCAT_WHY_MAX];
	appcat cat;
	appcat_result v = appcat_verify(text, n, KEYS, NULL, 0);
	appcat_result got = appcat_parse(text, n, level, ARENA, sizeof ARENA, &cat, why, sizeof why);
	int ok = v == APPCAT_OK && got == want && has(why, w1, w2) && strstr(why, "apps list") == why &&
	         !memcmp(&cat, &ZERO, sizeof cat);

	if (!ok) printf("       signature %d, result %d, \"%s\"\n", (int)v, (int)got, why);
	check(ok, what);
}

static void refused(const char *from, const char *to, const char *w1, const char *w2, const char *what)
{
	size_t n = variant(BUF, from, to);

	refused_at(BUF, n, 1, APPCAT_BAD, w1, w2, what);
}

static int read_ok(const char *from, const char *to, appcat *cat)
{
	char why[APPCAT_WHY_MAX];
	size_t n = variant(BUF, from, to);
	appcat_result got = appcat_parse(BUF, n, 1, ARENA, sizeof ARENA, cat, why, sizeof why);

	if (got != APPCAT_OK) printf("       refused: %s\n", why);
	return got == APPCAT_OK;
}

static void refuses(void)
{
	appcat cat;
	size_t n;

	printf("lists it refuses\n");
	/* The first three lines */
	n = variant(BUF, "zyper-catalog 1\n", "zyper-catalog 2\n");
	refused_at(BUF, n, 1, APPCAT_NEWER, "line 1: the list is format 2", "needs a newer ZyperOS", "a list of a later format");
	refused("zyper-catalog 1\n", "zyperos-update 1\n", "line 1", "no list of the app store", "a System Update list");
	n = variant(BUF, "api 1\n", "api 2\n");
	refused_at(BUF, n, 1, APPCAT_NEWER, "line 3: the list is for API level 2, and this ZyperOS has level 1",
	           "needs a newer ZyperOS", "a list of a higher API level");
	n = variant(BUF, NULL, NULL);
	refused_at(BUF, n, 2, APPCAT_BAD, "the list is for API level 1, and this ZyperOS reads level 2's",
	           "lacks this one's stop lines", "a lower level's list on a handheld of level 2");
	n = variant(BUF, "api 1\napp block-drop", "api 2\napp block-drop");
	{
		char why[APPCAT_WHY_MAX];

		check(appcat_parse(BUF, n, 2, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_OK && cat.api == 2 &&
		      cat.apps[0].api == 2 && cat.apps[1].api == 1,
		      "level 2's list on a handheld of level 2: a record's api is its own, or with none the list's");
	}
	refused("api 1\nline L", "api 2\nline L", "the api of leitor", "the list's own, 1",
	        "a record that needs a level above its list's");
	refused("seq 1842\napi 1\n", "api 1\nseq 1842\n", "line 2: the second line is not seq", NULL, "api before seq");
	refused("seq 1842\n", "seq 0\n", "line 2", "whole number from 1", "seq 0");
	refused("seq 1842\n", "seq 1000000000000000\n", "line 2", "15 digits at most", "a seq of 16 digits");
	refused("seq 1842\n", "seq 1842\nseq 1843\n", "line 3: the third line is not api", NULL, "seq twice");
	refused(STOP, STOP "api 1\n", "a second api line", NULL, "a second api line outside a record");

	/* A record */
	refused("app moss-quest 12 1.4.0\n", "app block-drop 33 3.2.1\n", "a second record of block-drop", "an id is there once",
	        "an id with two records");
	refused("app leitor 107", "app Leitor 107", "the id is not 3 to 32 lower-case letters", NULL, "an id with a capital");
	refused("app leitor 107", "app ../roms 107", "the id is not", NULL, "an id that is a path");
	refused("app leitor 107 ", "app leitor 0 ", "the build of leitor", NULL, "build 0");
	refused("app leitor 107 2.0-rc.1+b7\n", "app leitor 107\n", "an app line is app, an id, a build and a version", NULL,
	        "an app line with no version");
	refused("app leitor 107 2.0-rc.1+b7\n", "app leitor 107 12345678901234567\n", "the version of leitor", "1 to 16", "a version of 17");
	refused("url " AT "c1842/block-drop-32.zyper", "url http://apps.example.org/block-drop-32.zyper",
	        "the url of block-drop", "https://", "a pack's address over http://");
	refused("url " AT "c1842/block-drop-32.zyper", "url file:///mnt/SDCARD/Roms/x.zyper",
	        "the url of block-drop", "https://", "a pack's address that is a file on the card");
	refused("url " AT "c1842/block-drop-32.zyper", "url https://",
	        "the url of block-drop", NULL, "an address with no host");
	refused("2114 " AT, "2114 http://apps.example.org/", "the icon of block-drop", "https://", "an icon over http://");
	refused("48211 " AT, "48211 http://apps.example.org/", "a shot of block-drop", "https://", "a picture over http://");
	refused("source https://git.example.org", "source http://git.example.org", "the source of block-drop", "https://",
	        "a source over http://");
	refused("41234567 " AT, "41234567 http://apps.example.org/", "the runtime godot-4", "https://",
	        "a shared runtime over http://");
	refused("sha256 " SHA_PACK, "sha256 " X8("9f2c7b1"), "the sha256 of block-drop is not 64 hex digits", NULL,
	        "a hash of 56 digits");
	refused("sha256 " SHA_PACK, "sha256 " SHA_PACK "0", "the sha256 of block-drop", NULL, "a hash of 65 digits");
	refused("sha256 " SHA_PACK, "sha256 " X8("9F2C7B1E"), "the sha256 of block-drop", "(0-9, a-f)", "a hash in capitals");
	refused("sha256 " SHA_PACK, "sha256 " X8("9g2c7b1e"), "the sha256 of block-drop", NULL, "a hash with a letter past f");
	refused("icon " SHA_ICON, "icon " X8("0a1b2c3"), "the icon of block-drop", "64 hex digits", "an icon's hash too short");
	refused("sha256 " SHA_MOSS "\n", "", "the record of moss-quest has no sha256 line", NULL, "a record with no sha256");
	refused("url " AT "c1838/moss-quest-12.zyper\n", "", "the record of moss-quest has no url line", NULL,
	        "a record with no url");
	refused("size 5120000 5120000\n", "", "the record of moss-quest has no size line", NULL, "a record with no size");
	refused("name Moss Quest\n", "", "the record of moss-quest has no name line", NULL, "a record with no name");
	refused("name Moss Quest\n", "name Moss Quest\nname Moss\n", "a second name line in the record of moss-quest",
	        "the first is line", "a name twice");
	refused("size 5120000 5120000\n", "size 5120000\n", "the size of moss-quest", "two whole numbers",
	        "a size with one number");
	refused("size 5120000 5120000\n", "size 5120000 0\n", "the size of moss-quest", NULL, "0 bytes on the card");
	refused("size 5120000 5120000\n", "size -1 5120000\n", "the size of moss-quest", NULL, "a size below nothing");
	refused("kind games\nwhat Adventure", "kind toys\nwhat Adventure", "the kind of moss-quest", "games, apps or tools",
	        "a kind of its own");
	refused("runtime native\nsize 5120000", "runtime godot-5\nsize 5120000", "moss-quest runs on the runtime godot-5",
	        "the list has no such runtime", "a runtime the list does not carry");
	refused("asks lights They", "asks camera They", "asks is rumble, lights, internet or card", NULL,
	        "asks for what no app can have");
	refused("asks lights They count your lines\n", "asks lights They count your lines\nasks lights Again\n",
	        "a second asks lights line", NULL, "the same thing asked for twice");
	refused("folder Comic Books", "folder Roms", "the folder of leitor", "never the card's own",
	        "a card folder that is the card's own");
	refused("needs stick\n", "needs stick\nneeds stick\n", "a second needs stick line", NULL, "a need twice");
	refused("tested pixel2 brick r36s", "tested pixel2 brick pixel2", "pixel2 is twice on the tested line", NULL,
	        "a handheld twice");
	refused("board 345", "board 0", "the board item of block-drop", NULL, "Board item 0");
	refused("license GPL-3.0-or-later", "license GPL 3", "the license of block-drop", "SPDX", "a license of two words");
	refused("by kaori\n", "by  kaori\n", "the by line of block-drop", NULL, "two spaces after a key");
	refused("end-app\napp leitor", "end-app now\napp leitor", "end-app stands alone", NULL, "words after end-app");

	/* A record that lost its end-app: nothing of the list's own is read past */
	refused("board 345\nend-app\n", "board 345\n", "the record of block-drop has no end-app before this app line", NULL,
	        "a record with no end-app, then the next app");
	refused("end-app\nruntime godot-4", "stop dice-tray 2 Nobody would hear of this.\nend-app\nruntime godot-4",
	        "the record of moss-quest has no end-app before this stop line", NULL,
	        "a stop line inside a record: never read past as one of its keys");
	refused("end-app\nruntime godot-4", "left dice-tray-2\nend-app\nruntime godot-4",
	        "the record of moss-quest has no end-app before this left line", NULL, "a left line inside a record");
	refused("url " AT "c1838/moss-quest-12.zyper\nend-app\n", "url " AT "c1838/moss-quest-12.zyper\n",
	        "a second runtime line in the record of moss-quest", NULL,
	        "the last record with no end-app: the shared runtime's line is no key of it");
	refused("end-app\nruntime godot-4", "end-app\nend-app\nruntime godot-4", "end-app with no app line before it", NULL,
	        "end-app twice");

	/* Outside a record */
	refused("left dice-tray\n", "left dice-tray\nleft dice-tray\n", "a second left dice-tray line", NULL,
	        "an app that left twice");
	refused("left dice-tray\n", "left block-drop\n", "block-drop has a record and a left line", "it is offered, or it left",
	        "an app that is offered and left");
	refused("left dice-tray\n", "left Dice Tray\n", "left is followed by one app's id", NULL, "left with a name, not an id");
	refused(STOP, STOP "stop moss-quest 10 And then it did it again.\n", "a second stop line for moss-quest", NULL,
	        "two stop lines for one app");
	refused(STOP, "stop moss-quest 9\n", "the reason moss-quest is stopped for", NULL, "a stop with no reason");
	refused(STOP, "stop moss-quest nine It did.\n", "a stop line is stop, an app's id, a build and the reason", NULL,
	        "a stop with no build");
	refused("runtime godot-4 " SHA_GODOT, "runtime native " SHA_GODOT, "never native", NULL,
	        "a shared runtime called native");
	refused("mirror https", "Mirror https", "does not start with a keyword", NULL, "a keyword with a capital");

	/* The end, and what follows it */
	refused(END, "end 2\n", "the end line counts 2 apps, and the list has 3 records", NULL, "an end count one under");
	refused(END, "end 4\n", "the end line counts 4 apps, and the list has 3 records", NULL, "an end count one over");
	refused(END, "end three\n", "the end line is end and how many apps", NULL, "an end count in words");
	refused(END, "", "a sign line before the end line", NULL, "no end line: the sign line after the last record");
	refused(END, END "left block-drop\n", "after the end line comes the sign line alone", NULL,
	        "a line between end and sign");
	refused(STOP, STOP "sign 0123456789abcdef AAAA\n", "a sign line before the end line", NULL, "a sign line in the middle");
	n = variant(BUF, NULL, NULL);
	memcpy(BUF + n, "stop block-drop 99 Not signed for.\n", 35);
	{
		char why[APPCAT_WHY_MAX];
		appcat_result got = appcat_parse(BUF, n + 35, 1, ARENA, sizeof ARENA, &cat, why, sizeof why);

		check(got == APPCAT_BAD && strstr(why, "text after the signature") && !memcmp(&cat, &ZERO, sizeof cat),
		      "text after the sign line");
	}
	{
		char why[APPCAT_WHY_MAX];

		check(appcat_parse(GOOD, sizeof GOOD - 1, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_BAD &&
		      strstr(why, "it is not signed"), "a list that stops at its end line");
		check(appcat_parse(GOOD, sizeof HEAD - 1 + 30, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_BAD &&
		      strstr(why, "cut short"), "a list cut in the middle of a line");
		check(appcat_parse(GOOD, sizeof HEAD - 1 + sizeof BLOCK_DROP - 1 - 8, 1, ARENA, sizeof ARENA, &cat, why,
		                   sizeof why) == APPCAT_BAD && strstr(why, "the record of block-drop has no end-app"),
		      "a list cut inside a record");
		check(appcat_parse("zyper-catalog 1\n", 16, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_BAD &&
		      strstr(why, "cut short"), "a first line and no more");
		check(appcat_parse(NULL, 0, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_BAD &&
		      strstr(why, "it is empty"),
		      "nothing");
		n = variant(BUF, NULL, NULL);
		check(appcat_parse(BUF, n, 0, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_BAD &&
		      appcat_parse(BUF, n, 1000, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_BAD,
		      "a handheld of no API level, or of level 1000");
	}

	/* The bytes */
	refused("by kaori\n", "by kaori\n\n", "it is empty", NULL, "an empty line");
	refused("by kaori\n", "by kaori\r\n", "it holds a CR", "LF alone", "a line that ends in CRLF");
	refused("by kaori\n", "by\tkaori\n", "bytes that are no text", NULL, "a tab");
	refused("by kaori\n", "by kaori \n", "starts or ends with a space", NULL, "a space at a line's end");
	refused("by kaori\n", " by kaori\n", "starts or ends with a space", NULL, "a space at a line's start");
	refused("by kaori\n", "by ka\xffri\n", "bytes that are no text", "not UTF-8", "a byte that is no UTF-8");
	refused("by kaori\n", "by \xe2\x80\xaekaori\n", "bytes that are no text", "turns the text around",
	        "a character that turns the text around");
	n = variant(BUF, NULL, NULL);
	BUF[line_of(GOOD, "by kaori") > 0 ? (size_t)(strstr(GOOD, "by kaori") - GOOD) + 4 : 0] = '\0';
	{
		char why[APPCAT_WHY_MAX];

		check(appcat_parse(BUF, n, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_BAD && strstr(why, "a NUL byte"),
		      "a NUL in a line");
	}
	check(read_ok("by kaori\n", "by kaori\nlater\n", &cat) && cat.apps[0].unknown == 1,
	      "and for contrast: a later level's key with no value, in a record, is read past");
}

/* ---- 4. every limit at its edge ------------------------------------------------------------ */

static char *put(char *p, const char *s)
{
	size_t n = strlen(s);

	memcpy(p, s, n);
	return p + n;
}

static char *put_times(char *p, const char *s, long times)
{
	while (times-- > 0) p = put(p, s);
	return p;
}

/* A character of four bytes: the longest UTF-8 has */
#define FOUR "\xf0\x9f\x8e\xae"

/* A list of `apps` records with the least a record has, then `extra` and
 * the end line: its length, signed */
static size_t many(char *buf, int apps, const char *extra)
{
	char *p = put(buf, HEAD), line[64];
	int i;

	for (i = 0; i < apps; i++) {
		snprintf(line, sizeof line, "app app-%d 1 1\n", i);
		p = put(p, line);
		p = put(p, "name N\nby B\nkind apps\nwhat W\nline L\nruntime native\nsize 1 1\nsha256 " SHA_PACK
		           "\nurl https://h/p\nend-app\n");
	}
	p = put(p, extra);
	snprintf(line, sizeof line, "end %d\n", apps);
	p = put(p, line);
	return sign(buf, (size_t)(p - buf));
}

/* A value of `chars` characters after `before`, in place of GOOD's `from` */
static size_t long_value(const char *from, const char *before, const char *unit, long chars)
{
	static char to[4096];
	char *p = put(to, before);

	p = put_times(p, unit, chars);
	*p = '\0';
	return variant(BUF, from, to);
}

static void edge(const char *from, const char *before, const char *unit, long most, const char *w1, const char *what)
{
	char why[APPCAT_WHY_MAX], say[160];
	appcat cat;
	size_t n = long_value(from, before, unit, most);
	appcat_result got = appcat_parse(BUF, n, 1, ARENA, sizeof ARENA, &cat, why, sizeof why);

	if (got != APPCAT_OK) printf("       refused: %s\n", why);
	snprintf(say, sizeof say, "%s: read at %ld", what, most);
	check(got == APPCAT_OK, say);
	n = long_value(from, before, unit, most + 1);
	snprintf(say, sizeof say, "%s: refused at %ld", what, most + 1);
	refused_at(BUF, n, 1, APPCAT_BAD, w1, NULL, say);
}

static void limits(void)
{
	static char extra[200000];
	char why[APPCAT_WHY_MAX], *p;
	appcat cat;
	size_t n;
	int i;

	printf("every limit at its edge\n");
	edge("name Block Drop", "name ", FOUR, ZYPACK_NAME_CHARS, "the name of block-drop is not 1 to 24 characters",
	     "a name's characters");
	edge("by kaori", "by ", FOUR, ZYPACK_BY_CHARS, "the by line of block-drop", "a by line's characters");
	edge("what Puzzle game", "what ", FOUR, ZYPACK_WHAT_CHARS, "the what line of block-drop", "a what line's characters");
	edge("line Falling blocks, forty lines, one more try.", "line ", FOUR, ZYPACK_LINE_CHARS,
	     "the line of block-drop for the store's list", "a line's characters");
	edge("asks rumble When a line clears", "asks rumble ", FOUR, ZYPACK_REASON_CHARS,
	     "the reason block-drop asks for rumble with", "a reason's characters");
	edge("stop moss-quest 9 It sent data it did not say it would.", "stop moss-quest 9 ", FOUR, APPCAT_STOP_CHARS,
	     "the reason moss-quest is stopped for", "a stop's reason, in characters");
	edge("url " AT "c1842/block-drop-32.zyper", "url https://", "h", APPCAT_URL_MAX - 8, "the url of block-drop",
	     "an address's bytes, less its https://");
	edge("mirror https://mirror.example.net/apps", "mirror ", "m", APPCAT_LINE_MAX - 7,
	     "bytes long, and a line is 1023 at most",
	     "a line's bytes, less its keyword");
	edge("needs touch-2", "needs stick-2\nneeds ", "n", ZYPACK_NEED_MAX, "needs is one word", "a need's letters");
	edge("tested pixel2 brick r36s", "tested ", "t", APPCAT_TESTED_MAX, "tested is the ids of handhelds",
	     "a handheld's id, in letters");

	check(read_ok("size 5120000 5120000", "size 999999999 999999999", &cat) && cat.apps[2].size == APPCAT_SIZE_MAX &&
	      cat.apps[2].on_card == APPCAT_SIZE_MAX, "a pack of 999999999 bytes, and as many on the card");
	refused("size 5120000 5120000", "size 1000000000 5120000", "the size of moss-quest", "999999999",
	        "a pack of 1000000000 bytes");
	refused("size 5120000 5120000", "size 5120000 99999999999999999999", "the size of moss-quest", NULL,
	        "a size on the card past any number");
	check(read_ok("icon " SHA_ICON " 2114", "icon " SHA_ICON " 8388608", &cat) &&
	      cat.apps[0].icon.size == APPCAT_PICTURE_MAX,
	      "an icon of 8388608 bytes");
	refused("icon " SHA_ICON " 2114", "icon " SHA_ICON " 8388609", "the icon of block-drop", "8388608",
	        "an icon of 8388609 bytes");
	refused("shot " SHA_SHOT2 " 51877", "shot " SHA_SHOT2 " 8388609", "a shot of block-drop", "8388608",
	        "a picture of 8388609 bytes");
	check(read_ok("41234567 " AT, "999999999 " AT, &cat) && cat.runtimes[0].file.size == APPCAT_SIZE_MAX,
	      "a shared runtime of 999999999 bytes");
	refused("41234567 " AT, "1000000000 " AT, "the runtime godot-4", NULL, "a shared runtime of 1000000000 bytes");
	check(read_ok("app moss-quest 12 ", "app moss-quest 999999999 ", &cat) && cat.apps[2].build == ZYPACK_BUILD_MAX,
	      "build 999999999");
	refused("app moss-quest 12 ", "app moss-quest 1000000000 ", "the build of moss-quest", NULL, "build 1000000000");
	check(read_ok("seq 1842\n", "seq 999999999999999\n", &cat) && cat.seq == APPCAT_SEQ_MAX, "seq 999999999999999");
	check(read_ok("board 345", "board 999999999", &cat) && cat.apps[0].board == 999999999, "Board item 999999999");

#define SHOT "shot " SHA_SHOT1 " 9 https://h/s\n"
	check(read_ok("board 345\n", "board 345\n" SHOT SHOT SHOT, &cat) && cat.apps[0].nshots == APPCAT_SHOTS, "five pictures");
	refused("board 345\n", "board 345\n" SHOT SHOT SHOT SHOT, "more than 5 shot lines in the record of block-drop", NULL,
	        "six pictures");
	refused("icon " SHA_ICON, "icon " SHA_ICON " 9 https://h/i\nicon " SHA_ICON,
	        "a second icon line in the record of block-drop",
	        NULL, "two icons");
	check(read_ok("needs touch-2\n", "needs n3\nneeds n4\nneeds n5\nneeds n6\nneeds n7\nneeds n8\nneeds n9\n", &cat) &&
	      cat.apps[1].nneeds == ZYPACK_NEEDS, "eight needs");
	refused("needs touch-2\n", "needs n3\nneeds n4\nneeds n5\nneeds n6\nneeds n7\nneeds n8\nneeds n9\nneeds n10\n",
	        "more than 8 needs lines in the record of leitor", NULL, "nine needs");
	check(read_ok("tested pixel2 brick r36s", "tested t1 t2 t3 t4 t5 t6 t7 t8 t9 t10 t11 t12 t13 t14 t15 t16", &cat) &&
	      cat.apps[0].ntested == APPCAT_TESTED && !strcmp(cat.apps[0].tested[15], "t16"), "tested on sixteen handhelds");
	refused("tested pixel2 brick r36s", "tested t1 t2 t3 t4 t5 t6 t7 t8 t9 t10 t11 t12 t13 t14 t15 t16 t17",
	        "more than 16 handhelds on the tested line of block-drop", NULL, "tested on seventeen");

	/* How many of each a list has */
	n = many(BUF, APPCAT_APPS_MAX, "");
	if (appcat_parse(BUF, n, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) != APPCAT_OK)
		printf("       refused: %s\n", why);
	check(appcat_parse(BUF, n, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_OK && cat.napps == APPCAT_APPS_MAX &&
	      !strcmp(cat.apps[APPCAT_APPS_MAX - 1].id, "app-2047") && appcat_find(&cat, "app-1024") == &cat.apps[1024] &&
	      appcat_arena(BUF, n) <= APPCAT_ARENA_MAX,
	      "2048 apps: read, each one found by its id, in a block within APPCAT_ARENA_MAX");
	n = many(BUF, APPCAT_APPS_MAX + 1, "");
	refused_at(BUF, n, 1, APPCAT_BAD, "more than 2048 apps", NULL, "2049 apps");
	for (p = extra, i = 0; i < APPCAT_LEFT_MAX + 1; i++) {
		char line[32];

		snprintf(line, sizeof line, "left gone-%d\n", i);
		p = put(p, line);
	}
	*p = '\0';
	n = many(BUF, 1, extra);
	refused_at(BUF, n, 1, APPCAT_BAD, "more than 2048 left lines", NULL, "2049 left lines");
	extra[strlen(extra) - strlen("left gone-2048\n")] = '\0';
	n = many(BUF, 1, extra);
	check(appcat_parse(BUF, n, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_OK && cat.nleft == APPCAT_LEFT_MAX &&
	      appcat_left(&cat, "gone-2047") && !appcat_left(&cat, "gone-2048"), "2048 left lines: read");
	for (p = extra, i = 0; i < APPCAT_STOPS_MAX + 1; i++) {
		char line[48];

		snprintf(line, sizeof line, "stop bad-%d 3 It was not safe.\n", i);
		p = put(p, line);
	}
	*p = '\0';
	n = many(BUF, 1, extra);
	refused_at(BUF, n, 1, APPCAT_BAD, "more than 1024 stop lines", NULL, "1025 stop lines");
	extra[strlen(extra) - strlen("stop bad-1024 3 It was not safe.\n")] = '\0';
	n = many(BUF, 1, extra);
	check(appcat_parse(BUF, n, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_OK &&
	      cat.nstops == APPCAT_STOPS_MAX &&
	      appcat_stopped(&cat, "bad-1023", 3, NULL) && !appcat_stopped(&cat, "bad-1023", 4, NULL), "1024 stop lines: read");
	for (p = extra, i = 0; i < APPCAT_RUNTIMES_MAX + 1; i++) {
		char line[160];

		snprintf(line, sizeof line, "runtime rt-%d " SHA_GODOT " 9 https://h/r\n", i);
		p = put(p, line);
	}
	*p = '\0';
	n = many(BUF, 1, extra);
	refused_at(BUF, n, 1, APPCAT_BAD, "more than 32 shared runtimes", NULL, "33 shared runtimes");

	/* The whole file: 2 MiB, made of lines a later level might have */
	memcpy(BUF, HEAD, sizeof HEAD - 1);
	p = BUF + sizeof HEAD - 1;
	while ((size_t)(p - BUF) + 1001 + 6 + 111 <= APPCAT_FILE_MAX) {
		p = put(p, "later ");
		p = put_times(p, "x", 994);
		p = put(p, "\n");
	}
	i = (int)(APPCAT_FILE_MAX - (size_t)(p - BUF) - 6 - 111);
	if (i >= 3) {
		p = put(p, "l ");
		p = put_times(p, "x", i - 3);
		p = put(p, "\n");
	}
	p = put(p, "end 0\n");
	n = sign(BUF, (size_t)(p - BUF));
	check(n == APPCAT_FILE_MAX && appcat_verify(BUF, n, KEYS, NULL, 0) == APPCAT_OK &&
	      appcat_parse(BUF, n, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_OK && cat.unknown > 2000,
	      "a list of 2 MiB to the byte: verified and read");
	memmove(BUF + sizeof HEAD - 1 + 8, BUF + sizeof HEAD - 1, n - (sizeof HEAD - 1));
	memcpy(BUF + sizeof HEAD - 1, "later x\n", 8);
	check(appcat_parse(BUF, n + 8, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_BAD &&
	      strstr(why, "and a list is 2097152 at most") && appcat_verify(BUF, n + 8, KEYS, why, sizeof why) == APPCAT_BAD &&
	      appcat_arena(BUF, n + 8) == 0, "eight bytes more: refused before it is read, by its size");
}

/* ---- 5. what the store and an install ask ---------------------------------------------------- */

static void asks(void)
{
	static const char *const STICK[] = { "stick" }, *const BOTH[] = { "rumble", "touch-2", "stick" };
	const char *reason = NULL;
	appcat cat;

	printf("what the store and an install ask\n");
	if (!read_ok(NULL, NULL, &cat)) { check(0, "the list"); return; }
	check(appcat_find(&cat, "leitor") == &cat.apps[1] && !appcat_find(&cat, "leito") && !appcat_find(&cat, "dice-tray") &&
	      !appcat_find(&cat, NULL) && !appcat_find(NULL, "leitor"),
	      "an app by its id; none for an id the list does not offer");
	check(appcat_runtime_of(&cat, "godot-4") == &cat.runtimes[0] && !appcat_runtime_of(&cat, "native") &&
	      !appcat_runtime_of(&cat, "godot-5"), "a shared runtime by its name; none for native");
	check(appcat_left(&cat, "dice-tray") && !appcat_left(&cat, "block-drop") && !appcat_left(&cat, "dice"),
	      "an app that left the store, and one that did not");
	check(appcat_update_for(&cat, "block-drop", 31) == &cat.apps[0] && !appcat_update_for(&cat, "block-drop", 32) &&
	      !appcat_update_for(&cat, "block-drop", 33) && !appcat_update_for(&cat, "dice-tray", 1),
	      "an update for build 31 of an app at 32; none for 32, for 33, or for an app that left");
	check(appcat_fits(&cat.apps[0], 1, NULL, 0) && !appcat_fits(&cat.apps[1], 1, NULL, 0) &&
	      !appcat_fits(&cat.apps[1], 1, STICK, 1) && appcat_fits(&cat.apps[1], 1, BOTH, 3) && !appcat_fits(NULL, 1, BOTH, 3),
	      "what fits a handheld: an app that needs nothing; one that needs a stick and touch-2 only where both are");
	check(!appcat_fits(&cat.apps[0], 0, NULL, 0), "an app of level 1 does not fit a handheld of a level under it");

	/* stop moss-quest 9, and the list offers build 12 */
	check(appcat_stopped(&cat, "moss-quest", 8, &reason) && !strcmp(reason, "It sent data it did not say it would."),
	      "a stop that names a build above the one installed (9, and 8 is on the card): stopped, with its reason");
	check(appcat_stopped(&cat, "moss-quest", 9, NULL) && appcat_stopped(&cat, "moss-quest", 1, NULL),
	      "...the build it names, and the first one: stopped");
	reason = "left as it was";
	check(!appcat_stopped(&cat, "moss-quest", 10, &reason) && reason[0] == '\0' &&
	      !appcat_stopped(&cat, "moss-quest", 12, NULL),
	      "...a build below the one installed (10 and 12 on the card): not stopped, and no reason");
	check(!appcat_stopped(&cat, "block-drop", 1, NULL) && !appcat_stopped(&cat, "moss", 1, NULL),
	      "...and no other app, nor one whose id only starts the same");
	check(!cat.apps[2].stopped && appcat_update_for(&cat, "moss-quest", 9) == &cat.apps[2] &&
	      appcat_fits(&cat.apps[2], 1, NULL, 0),
	      "the safe version, build 12, is offered, and is the stopped build's update");

	/* The stop against the build the list itself offers: below, equal, above */
	check(read_ok(STOP, "stop moss-quest 11 It did it again.\n", &cat) && !cat.apps[2].stopped &&
	      appcat_update_for(&cat, "moss-quest", 11) == &cat.apps[2],
	      "a stop one build below the offered one: the record is still offered");
	check(read_ok(STOP, "stop moss-quest 12 It did it again.\n", &cat) && cat.apps[2].stopped &&
	      !appcat_update_for(&cat, "moss-quest", 9) && !appcat_fits(&cat.apps[2], 1, NULL, 0) &&
	      appcat_stopped(&cat, "moss-quest", 12, NULL) && appcat_find(&cat, "moss-quest") == &cat.apps[2],
	      "a stop that names the offered build: the list is read, so the stop is heard, and the record is never offered");
	check(read_ok(STOP, "stop moss-quest 13 It did it again.\n", &cat) && cat.apps[2].stopped &&
	      !appcat_update_for(&cat, "moss-quest", 9) && !appcat_fits(&cat.apps[2], 1, NULL, 0),
	      "a stop one build above the offered one: the same");
	check(read_ok(STOP, "stop dice-tray 4 It was not safe either.\n", &cat) && appcat_stopped(&cat, "dice-tray", 4, NULL) &&
	      appcat_left(&cat, "dice-tray"), "an app that left and is stopped: both are heard");
}

/* ---- 6. the kept copy ---------------------------------------------------------------------------- */

static long inode_of(const char *path)
{
	struct stat st;

	return stat(path, &st) ? -1 : (long)st.st_ino;
}

static void kept(void)
{
	static char now[sizeof GOOD + 256], next[sizeof GOOD + 256], other[sizeof GOOD + 512];
	char why[APPCAT_WHY_MAX];
	size_t n = variant(now, NULL, NULL), m, o;
	appcat cat;
	appcat_result got;
	long inode;

	printf("the kept copy\n");
	check(appcat_load_kept(STORE, KEYS, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_NONE && why[0] == '\0' &&
	      !memcmp(&cat, &ZERO, sizeof cat), "a card that keeps no list: none, and no reason");
	got = appcat_keep(STORE, KEYS, 1, now, n, ARENA, sizeof ARENA, &cat, why, sizeof why);
	if (got != APPCAT_OK) printf("       refused: %s\n", why);
	check(got == APPCAT_OK && same_good(&cat) && file_is(STORE "/apps-1.txt", now, n),
	      "a verified list is kept as Apps/.store/apps-1.txt, its bytes as they came, the folders made");
	check(access(STORE "/apps-1.txt.new", F_OK) != 0, "...and nothing else is left beside it");
	got = appcat_load_kept(STORE, KEYS, 1, ARENA, sizeof ARENA, &cat, why, sizeof why);
	check(got == APPCAT_OK && same_good(&cat), "read back: its signature again, then every field");
	got = appcat_load_kept(STORE, KEYS, 1, ARENA, n + appcat_arena(now, n) - n, &cat, why, sizeof why);
	check(got == APPCAT_OK && same_good(&cat), "...in a block of appcat_arena's size");
	check(appcat_load_kept(STORE, KEYS, 1, ARENA, n - 1, &cat, why, sizeof why) == APPCAT_ROOM && strstr(why, "too small") &&
	      appcat_load_kept(STORE, KEYS, 1, ARENA, n + 8, &cat, why, sizeof why) == APPCAT_ROOM &&
	      !memcmp(&cat, &ZERO, sizeof cat), "a block too small for the file, or for its records: said, nothing read");
	check(appcat_load_kept(STORE, T "/update-keys", 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_BAD &&
	      strstr(why, "System Update's"), "read back against System Update's keys: refused");
	check(appcat_load_kept(STORE, KEYS, 2, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_NONE,
	      "a handheld of level 2 has no kept list in level 1's file");

	inode = inode_of(STORE "/apps-1.txt");
	got = appcat_keep(STORE, KEYS, 1, now, n, ARENA, sizeof ARENA, NULL, why, sizeof why);
	check(got == APPCAT_OK && inode_of(STORE "/apps-1.txt") == inode,
	      "the same list again: taken, and the card not written");

	m = variant(next, "seq 1842\n", "seq 1841\n");
	got = appcat_keep(STORE, KEYS, 1, next, m, ARENA, sizeof ARENA, &cat, why, sizeof why);
	check(got == APPCAT_OLDER && strstr(why, "its seq 1841 is lower than the kept list's 1842") &&
	      strstr(why, "an old list is not taken") && !memcmp(&cat, &ZERO, sizeof cat) &&
	      file_is(STORE "/apps-1.txt", now, n),
	      "a signed list with a lower seq than the kept one: refused, the kept one as it was "
	      "(an old list cannot hide a stop)");
	m = variant(next, STOP, STOP "stop block-drop 32 It was not safe.\n");
	got = appcat_keep(STORE, KEYS, 1, next, m, ARENA, sizeof ARENA, &cat, why, sizeof why);
	check(got == APPCAT_OK && cat.nstops == 2 && file_is(STORE "/apps-1.txt", next, m),
	      "another list of the same seq: not lower, so it is taken");
	m = variant(next, "seq 1842\n", "seq 1843\n");
	got = appcat_keep(STORE, KEYS, 1, next, m, ARENA, sizeof ARENA, &cat, why, sizeof why);
	check(got == APPCAT_OK && cat.seq == 1843 && file_is(STORE "/apps-1.txt", next, m),
	      "a list with a higher seq: kept in its place");

	/* What is never kept, whatever its seq */
	o = variant(other, "seq 1842\n", "seq 2000\n");
	other[40] = (char)(other[40] ^ 1);
	got = appcat_keep(STORE, KEYS, 1, other, o, ARENA, sizeof ARENA, &cat, why, sizeof why);
	check(got == APPCAT_UNTRUSTED && strstr(why, "does not match") && file_is(STORE "/apps-1.txt", next, m),
	      "a newer list with one byte changed: not kept");
	memcpy(other, GOOD, sizeof GOOD - 1);
	o = sign_as(other, sizeof GOOD - 1, OTHER, OTHER_ID);
	got = appcat_keep(STORE, KEYS, 1, other, o, ARENA, sizeof ARENA, &cat, why, sizeof why);
	check(got == APPCAT_UNTRUSTED && strstr(why, "does not have") && file_is(STORE "/apps-1.txt", next, m),
	      "a list signed by a key the image lacks: not kept");
	o = variant(other, "seq 1842\napi 1\napp block-drop 32", "seq 2000\napi 1\napp moss-quest 32");
	got = appcat_keep(STORE, KEYS, 1, other, o, ARENA, sizeof ARENA, &cat, why, sizeof why);
	check(got == APPCAT_BAD && strstr(why, "a second record of moss-quest") && file_is(STORE "/apps-1.txt", next, m),
	      "a newer signed list that breaks a rule: not kept");
	o = variant(other, "seq 1842\napi 1\n", "seq 2000\napi 2\n");
	got = appcat_keep(STORE, KEYS, 1, other, o, ARENA, sizeof ARENA, &cat, why, sizeof why);
	check(got == APPCAT_NEWER && strstr(why, "needs a newer ZyperOS") && file_is(STORE "/apps-1.txt", next, m),
	      "a newer signed list of a higher API level: not kept, and the store can say why");
	got = appcat_keep(STORE, T "/update-keys", 1, next, m, ARENA, sizeof ARENA, &cat, why, sizeof why);
	check(got == APPCAT_BAD && strstr(why, "System Update's"), "kept against System Update's keys: refused");
	got = appcat_keep(STORE, KEYS, 1, next, m, ARENA, m - 1, &cat, why, sizeof why);
	check(got == APPCAT_ROOM && file_is(STORE "/apps-1.txt", next, m),
	      "a block too small for the kept file: said, nothing changed");

	/* Level 2's list has a file of its own */
	o = variant(other, "seq 1842\napi 1\n", "seq 7\napi 2\n");
	got = appcat_keep(STORE, KEYS, 2, other, o, ARENA, sizeof ARENA, &cat, why, sizeof why);
	check(got == APPCAT_OK && file_is(STORE "/apps-2.txt", other, o) && file_is(STORE "/apps-1.txt", next, m),
	      "level 2's list is kept beside level 1's, each with its own seq");

	/* The card is anybody's to change */
	next[40] = (char)(next[40] ^ 1);
	check(write_file(STORE "/apps-1.txt", next, m) &&
	      appcat_load_kept(STORE, KEYS, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_UNTRUSTED &&
	      strstr(why, "does not match") && !memcmp(&cat, &ZERO, sizeof cat),
	      "a kept file with one byte changed on the card: not read");
	got = appcat_keep(STORE, KEYS, 1, now, n, ARENA, sizeof ARENA, &cat, why, sizeof why);
	check(got == APPCAT_OK && file_is(STORE "/apps-1.txt", now, n),
	      "...and no floor for the next list: a good one takes its place, seq 1842 after a broken 1843");
	check(write_file(STORE "/apps-1.txt", "", 0) &&
	      appcat_load_kept(STORE, KEYS, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_BAD &&
	      appcat_keep(STORE, KEYS, 1, now, n, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_OK &&
	      file_is(STORE "/apps-1.txt", now, n), "an empty kept file: no list, and the next one is kept");
	/* A kept list that does not read keeps no verified list out: each later
	 * one, and every stop in it, would wait on a card repaired by hand */
	check(unlink(STORE "/apps-1.txt") == 0 && mkdir(STORE "/apps-1.txt", 0755) == 0 &&
	      appcat_load_kept(STORE, KEYS, 1, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_FILE,
	      "a folder where the kept list is: it is not read");
	got = appcat_keep(STORE, KEYS, 1, now, n, ARENA, sizeof ARENA, &cat, why, sizeof why);
	if (got != APPCAT_OK) printf("       refused: %s\n", why);
	check(got == APPCAT_OK && same_good(&cat) && file_is(STORE "/apps-1.txt", now, n),
	      "...and a verified list is kept all the same: the empty folder goes, the list has its name again");
	check(unlink(STORE "/apps-1.txt") == 0 && mkdir(STORE "/apps-1.txt", 0755) == 0 &&
	      write_file(STORE "/apps-1.txt/yours.txt", "x", 1) &&
	      appcat_keep(STORE, KEYS, 1, now, n, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_FILE &&
	      strstr(why, "could not be put in place") && access(STORE "/apps-1.txt/yours.txt", F_OK) == 0,
	      "a folder there with a file of somebody's in it: nothing of it is removed, and the reason is said");
	check(unlink(STORE "/apps-1.txt/yours.txt") == 0 && rmdir(STORE "/apps-1.txt") == 0 &&
	      appcat_keep(STORE, KEYS, 1, now, n, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_OK,
	      "...and with it gone the list is kept again");
	check(appcat_keep(T "/not-there/Apps/.store", KEYS, 1, now, n, ARENA, sizeof ARENA, &cat, why, sizeof why) == APPCAT_FILE &&
	      strstr(why, "could not be made"), "a card that is not there: said");
}

/* ---- 7. changed copies ---------------------------------------------------------------------------- */

/* The same numbers every run */
static uint32_t rnd_state = 0x5a179e05u;
static uint32_t rnd(uint32_t under)
{
	rnd_state ^= rnd_state << 13;
	rnd_state ^= rnd_state >> 17;
	rnd_state ^= rnd_state << 5;
	return under ? rnd_state % under : 0;
}

#define CHANGED_MAX 16384

/* Where the line that holds byte `at` starts, and its length with its newline */
static size_t line_at(const char *buf, size_t n, size_t at, size_t *len)
{
	size_t a = at, b = at;

	while (a > 0 && buf[a - 1] != '\n') a--;
	while (b < n && buf[b] != '\n') b++;
	if (b < n) b++;
	*len = b - a;
	return a;
}

static size_t change(char *buf, size_t n)
{
	static const char BYTES[] = {
		'\n', ' ', '\0', '\r', '\t', '-', '0', '9', 'a', 'A', '/', ':', '=', (char)0x80, (char)0xff, (char)0xe2,
	};
	static const char *const LINES[] = {
		"end-app\n", "app block-drop 40 4.0.0\n", "app zzz 1 1\n", "left block-drop\n", "left leitor\n",
		"stop block-drop 32 Because.\n", "stop moss-quest 99 Again.\n", "end 3\n", "end 4\n", "seq 9\n", "api 2\n",
		"runtime godot-4\n", "runtime native\n", "url http://x/y\n", "size 1 99999999999\n", "later\n", "\n",
		"sign 0123456789abcdef " X8("AAAAAAAAAA") "AAAAAA==\n", "needs stick\n", "zyper-catalog 1\n",
	};
	char line[1100];
	size_t at = n ? rnd((uint32_t)n) : 0, a, len, k;

	switch (rnd(11)) {
	case 0:   /* a bit turned */
		if (n) buf[at] = (char)(buf[at] ^ (1 << rnd(8)));
		break;
	case 1:   /* a byte made one that a reader trips on */
		if (n) buf[at] = BYTES[rnd(sizeof BYTES)];
		break;
	case 2:   /* a byte made any byte */
		if (n) buf[at] = (char)rnd(256);
		break;
	case 3:   /* cut short */
		n = at;
		break;
	case 4:   /* some bytes taken out */
		k = 1 + rnd(16);
		if (at + k > n) k = n - at;
		memmove(buf + at, buf + at + k, n - at - k);
		n -= k;
		break;
	case 5:   /* some bytes put in */
		k = 1 + rnd(4);
		if (n + k > CHANGED_MAX) break;
		memmove(buf + at + k, buf + at, n - at);
		n += k;
		while (k-- > 0) buf[at + k] = rnd(2) ? BYTES[rnd(sizeof BYTES)] : (char)rnd(256);
		break;
	case 6:   /* a line doubled */
		a = line_at(buf, n, at, &len);
		if (len == 0 || len > sizeof line || n + len > CHANGED_MAX) break;
		memcpy(line, buf + a, len);
		memmove(buf + a + len, buf + a, n - a);
		memcpy(buf + a, line, len);
		n += len;
		break;
	case 7:   /* a line moved to the end */
		a = line_at(buf, n, at, &len);
		if (len == 0 || len > sizeof line) break;
		memcpy(line, buf + a, len);
		memmove(buf + a, buf + a + len, n - a - len);
		memcpy(buf + n - len, line, len);
		break;
	case 8:   /* a line removed */
		a = line_at(buf, n, at, &len);
		memmove(buf + a, buf + a + len, n - a - len);
		n -= len;
		break;
	case 9:   /* a line of another list put in, before a line of this one */
		a = line_at(buf, n, at, &len);
		k = rnd(sizeof LINES / sizeof LINES[0]);
		len = strlen(LINES[k]);
		if (n + len > CHANGED_MAX) break;
		memmove(buf + a + len, buf + a, n - a);
		memcpy(buf + a, LINES[k], len);
		n += len;
		break;
	default:  /* the whole file twice */
		if (2 * n > CHANGED_MAX) break;
		memcpy(buf + n, buf, n);
		n *= 2;
		break;
	}
	return n;
}

static int hex64(const char *s)
{
	return strlen(s) == 64 && strspn(s, "0123456789abcdef") == 64;
}

static int file_ok(const appcat_file *f, long most)
{
	return hex64(f->sha256) && f->size >= 1 && f->size <= most && zypack_https_ok(f->url, APPCAT_URL_MAX);
}

static int text_in(const char *s, int most)
{
	long n = s ? zypack_chars(s, strlen(s)) : -1;

	return n >= 1 && n <= most;
}

/* Whether a list that was read breaks a rule of the header: the line here
 * that says so, 0 for none. Every string is walked to its end, so one that
 * runs out of the arena fails under the address sanitizer. */
static int breaks(const appcat *c, int level)
{
	int i, j;

	if (c->format != APPCAT_FORMAT || c->seq < 1 || c->seq > APPCAT_SEQ_MAX || c->api != level) return __LINE__;
	if (c->napps < 0 || c->napps > APPCAT_APPS_MAX || c->nruntimes < 0 || c->nruntimes > APPCAT_RUNTIMES_MAX)
		return __LINE__;
	if (c->nleft < 0 || c->nleft > APPCAT_LEFT_MAX || c->nstops < 0 || c->nstops > APPCAT_STOPS_MAX) return __LINE__;
	if (!listsign_keyid_ok(c->keyid) || c->unknown < 0) return __LINE__;
	for (i = 0; i < c->napps; i++) {
		const appcat_app *a = &c->apps[i];

		if (!zypack_id_ok(a->id) || a->build < 1 || a->build > ZYPACK_BUILD_MAX || !zypack_version_ok(a->version))
			return __LINE__;
		if (!text_in(a->name, ZYPACK_NAME_CHARS) || !text_in(a->by, ZYPACK_BY_CHARS) || !zypack_kind_ok(a->kind))
			return __LINE__;
		if (!text_in(a->what, ZYPACK_WHAT_CHARS) || !text_in(a->line, ZYPACK_LINE_CHARS)) return __LINE__;
		if (a->api < 1 || a->api > c->api || !zypack_word_ok(a->runtime, ZYPACK_ID_MAX)) return __LINE__;
		if (strcmp(a->runtime, "native") && !appcat_runtime_of(c, a->runtime)) return __LINE__;
		if (a->nasks < 0 || a->nasks > ZYPACK_ASKS || a->nneeds < 0 || a->nneeds > ZYPACK_NEEDS) return __LINE__;
		for (j = 0; j < ZYPACK_ASKS; j++) {
			if (j < a->nasks && (!zypack_ask_ok(a->asks[j].what) || !text_in(a->asks[j].reason, ZYPACK_REASON_CHARS)))
				return __LINE__;
			if (j >= a->nasks && (a->asks[j].what[0] || a->asks[j].reason[0])) return __LINE__;
		}
		if (a->folder[0] && !zypack_folder_ok(a->folder)) return __LINE__;
		for (j = 0; j < ZYPACK_NEEDS; j++) {
			if (j < a->nneeds && !zypack_word_ok(a->needs[j], ZYPACK_NEED_MAX)) return __LINE__;
			if (j >= a->nneeds && a->needs[j][0]) return __LINE__;
		}
		if (a->size < 1 || a->size > APPCAT_SIZE_MAX || a->on_card < 1 || a->on_card > APPCAT_SIZE_MAX) return __LINE__;
		if (!hex64(a->sha256) || !zypack_https_ok(a->url, APPCAT_URL_MAX)) return __LINE__;
		if (a->icon.sha256[0] ? !file_ok(&a->icon, APPCAT_PICTURE_MAX) : a->icon.url[0] != '\0') return __LINE__;
		if (a->nshots < 0 || a->nshots > APPCAT_SHOTS || a->ntested < 0 || a->ntested > APPCAT_TESTED) return __LINE__;
		for (j = 0; j < APPCAT_SHOTS; j++) {
			if (j < a->nshots && !file_ok(&a->shots[j], APPCAT_PICTURE_MAX)) return __LINE__;
			if (j >= a->nshots && (a->shots[j].sha256[0] || a->shots[j].url[0])) return __LINE__;
		}
		for (j = 0; j < APPCAT_TESTED; j++) {
			if (j < a->ntested && !zypack_word_ok(a->tested[j], APPCAT_TESTED_MAX)) return __LINE__;
			if (j >= a->ntested && a->tested[j][0]) return __LINE__;
		}
		if (a->license[0] && !zypack_license_ok(a->license)) return __LINE__;
		if (a->source[0] && !zypack_https_ok(a->source, ZYPACK_SOURCE_MAX)) return __LINE__;
		if (a->board < 0 || a->board > ZYPACK_BUILD_MAX || a->unknown < 0) return __LINE__;
		if (a->stopped != appcat_stopped(c, a->id, a->build, NULL)) return __LINE__;
		if (appcat_find(c, a->id) != a || appcat_left(c, a->id)) return __LINE__;
	}
	for (i = 0; i < c->nruntimes; i++) {
		const appcat_runtime *r = &c->runtimes[i];

		if (!zypack_word_ok(r->name, ZYPACK_ID_MAX) || !strcmp(r->name, "native") || !file_ok(&r->file, APPCAT_SIZE_MAX))
			return __LINE__;
		if (appcat_runtime_of(c, r->name) != r) return __LINE__;
	}
	for (i = 0; i < c->nleft; i++) {
		if (!zypack_id_ok(c->left[i])) return __LINE__;
		for (j = 0; j < i; j++)
			if (!strcmp(c->left[i], c->left[j])) return __LINE__;
	}
	for (i = 0; i < c->nstops; i++) {
		const appcat_stop *s = &c->stops[i];

		if (!zypack_id_ok(s->id) || s->build < 1 || s->build > ZYPACK_BUILD_MAX || !text_in(s->reason, APPCAT_STOP_CHARS))
			return __LINE__;
		for (j = 0; j < i; j++)
			if (!strcmp(s->id, c->stops[j].id)) return __LINE__;
	}
	return 0;
}

/* A reason in a block of cap bytes ends inside it */
static int ended(const char *why, size_t cap)
{
	return memchr(why, '\0', cap) != NULL;
}

static void changed_copies(void)
{
	static const size_t ROOM[] = { 0, 1, 2, 15, 16, 40, 100, APPCAT_WHY_MAX };
	static char good[sizeof GOOD + 256], buf[CHANGED_MAX];
	enum { COPIES = 4000 };
	size_t good_n = variant(good, NULL, NULL);
	int read_ = 0, refused_ = 0, verified = 0, kept_ = 0, broke = 0, i, c;

	printf("changed copies of the signed list\n");
	if (appcat_keep(T "/changed/Apps/.store", KEYS, 1, good, good_n, ARENA, sizeof ARENA, NULL, NULL, 0) != APPCAT_OK) {
		check(0, "the list the copies are held against is kept");
		return;
	}
	for (i = 0; i < COPIES && broke < 5; i++) {
		size_t n = good_n, cap = ROOM[i % (sizeof ROOM / sizeof ROOM[0])], room;
		char *text, *why, *arena;
		appcat_result got;
		int line = 0, same;
		appcat cat;

		memcpy(buf, good, n);
		for (c = 1 + (int)rnd(3); c > 0; c--) n = change(buf, n);
		same = n == good_n && !memcmp(buf, good, n);
		/* Blocks of exactly their sizes, the text with no NUL after it */
		text = malloc(n ? n : 1);
		why = malloc(cap ? cap : 1);
		if (n) memcpy(text, buf, n);
		room = appcat_arena(n ? text : text + 1, n);
		arena = malloc(room ? room : 1);
		if (!text || !why || !arena) {
			printf("  FAIL out of memory\n");
			fails++;
			free(text);
			free(why);
			free(arena);
			return;
		}

		if (cap) memset(why, '#', cap);
		got = appcat_verify(n ? text : text + 1, n, KEYS, cap ? why : NULL, cap);
		if (got == APPCAT_OK && !same) verified++;
		if ((got == APPCAT_OK) != same) line = __LINE__;
		else if (cap && !ended(why, cap)) line = __LINE__;
		else if (got != APPCAT_OK && cap >= 16 && strncmp(why, "apps list: ", 11)) line = __LINE__;

		if (cap) memset(why, '#', cap);
		got = appcat_parse(n ? text : text + 1, n, 1, room ? arena : arena + 1, room, &cat, cap ? why : NULL, cap);
		if (got == APPCAT_OK) {
			read_++;
			if (!line) line = breaks(&cat, 1);
			if (!line && cap && why[0]) line = __LINE__;
		} else {
			refused_++;
			if (line) ;
			else if (got != APPCAT_BAD && got != APPCAT_NEWER) line = __LINE__;
			else if (memcmp(&cat, &ZERO, sizeof cat)) line = __LINE__;
			else if (cap && !ended(why, cap)) line = __LINE__;
			else if (cap >= 16 && strncmp(why, "apps list", 9)) line = __LINE__;
			else if (cap == APPCAT_WHY_MAX && (strlen(why) < 12 || strlen(why) >= APPCAT_WHY_MAX - 1)) line = __LINE__;
		}

		/* And never kept, though the list it would take the place of is no newer */
		if (!line && !same) {
			got = appcat_keep(T "/changed/Apps/.store", KEYS, 1, n ? text : text + 1, n, ARENA, sizeof ARENA, &cat, NULL, 0);
			if (got == APPCAT_OK) { kept_++; line = __LINE__; }
			else if (memcmp(&cat, &ZERO, sizeof cat)) line = __LINE__;
		}
		if (line) {
			printf("       copy %d (%lu bytes) breaks the promise at tools/appcat-check.c:%d\n", i, (unsigned long)n, line);
			broke++;
		}
		free(text);
		free(why);
		free(arena);
	}
	printf("       %d read, %d refused, %d verified, %d kept\n", read_, refused_, verified, kept_);
	check(!broke && read_ + refused_ == COPIES,
	      "4000 changed copies: each one read within every rule, or refused with a reason and nothing left");
	check(!verified && !kept_ && file_is(T "/changed/Apps/.store/apps-1.txt", good, good_n),
	      "not one of them verifies, and not one is kept: the kept list is as it was");
	check(read_ >= COPIES / 20 && refused_ >= COPIES / 2,
	      "the changes reach both: at least 200 read by their lines, at least 2000 refused");
}

/* ---- 8. the command -------------------------------------------------------------------------------- */

/* "sign <key id> <signature>" and its newline */
#define SIGN_LINE (5 + LISTSIGN_KEYID + 1 + LISTSIGN_B64 + 1)

/* What a read list holds, a line each: the interface the top of this file
 * gives its form */
static void records(FILE *out, const appcat *cat)
{
	const char *why;
	int i;

	for (i = 0; i < cat->napps; i++) {
		const appcat_app *a = &cat->apps[i];

		if (a->stopped && appcat_stopped(cat, a->id, a->build, &why))
			fprintf(out, "app %s %ld stopped %s\n", a->id, a->build, why);
		else
			fprintf(out, "app %s %ld offered\n", a->id, a->build);
	}
	for (i = 0; i < cat->nleft; i++) fprintf(out, "left %s\n", cat->left[i]);
	for (i = 0; i < cat->nstops; i++)
		fprintf(out, "stop %s %ld %s\n", cat->stops[i].id, cat->stops[i].build, cat->stops[i].reason);
}

/* The file at path, whole, with `room` bytes free after it: NULL and why */
static char *file_text(const char *path, size_t room, size_t *n, char *say, size_t cap)
{
	FILE *f = fopen(path, "rb");
	char *text;

	if (!f) {
		snprintf(say, cap, "%s: %s", path, strerror(errno));
		return NULL;
	}
	text = malloc(APPCAT_FILE_MAX + 1 + room);
	*n = text ? fread(text, 1, APPCAT_FILE_MAX + 1, f) : 0;
	if (!text || ferror(f)) {
		snprintf(say, cap, "%s: %s", path, text ? strerror(errno) : "out of memory");
		fclose(f);
		free(text);
		return NULL;
	}
	fclose(f);
	return text;
}

/* FILE as the store's list: the verdict into say, the list's lines to out
 * (when it is not NULL), and what to return. With keys, as a handheld takes
 * it off the network. With none, its lines alone (--lines). */
static int file_says(const char *path, const char *keys, int level, char *say, size_t cap, FILE *out)
{
	char why[APPCAT_WHY_MAX] = "", *text, *arena;
	appcat cat;
	size_t n, room;
	int r = 1;

	if (!(text = file_text(path, SIGN_LINE, &n, say, cap))) return 1;
	if (!keys && n > 0 && n <= APPCAT_FILE_MAX && text[n - 1] == '\n') {
		/* A list that is not signed yet ends with its end line. The
		 * reader takes no list without a sign line, so it gets one of a
		 * sign line's shape and length, which signs nothing. */
		const char *last = text + n - 1;

		while (last > text && last[-1] != '\n') last--;
		if (strncmp(last, "sign ", 5)) {
			static const unsigned char none[LISTSIGN_SIG];
			char b64[LISTSIGN_B64 + 1];

			listsign_sig_to_b64(none, b64);
			n += (size_t)snprintf(text + n, SIGN_LINE + 1, "sign %0*d %s\n", LISTSIGN_KEYID, 0, b64);
		}
	}
	room = appcat_arena(text, n);
	arena = malloc(room ? room : 1);
	if (!arena) {
		snprintf(say, cap, "%s: out of memory", path);
	} else if ((keys && appcat_verify(text, n, keys, why, sizeof why) != APPCAT_OK) ||
	           appcat_parse(text, n, level, arena, room, &cat, why, sizeof why) != APPCAT_OK) {
		snprintf(say, cap, "%s", why);
	} else if (cat.unknown_line) {
		/* A handheld reads past a line it does not know, for a later
		 * level's sake. Here the reader is as new as any line there is, so
		 * one it does not know is a keyword spelled wrong, and every
		 * handheld would lose it in silence. */
		snprintf(say, cap, "apps list line %d: it starts with no keyword of the list, and a handheld reads past it: "
		         "check its spelling", cat.unknown_line);
	} else {
		if (keys)
			snprintf(say, cap, "OK: %d apps, seq %lld, API level %d, signed by key %s", cat.napps, cat.seq, cat.api,
			         cat.keyid);
		else
			snprintf(say, cap, "UNSIGNED: %d apps, seq %lld, API level %d, no signature checked", cat.napps, cat.seq,
			         cat.api);
		if (out) records(out, &cat);
		r = 0;
	}
	free(arena);
	free(text);
	return r;
}

static int gone(const char *path, const struct stat *st, int kind, struct FTW *at);

/* The bytes of the file at `from` as the file at `to`, whatever they are
 * and however many: a card's kept file is anybody's */
static int copy_file(const char *from, const char *to)
{
	FILE *in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
	char buf[65536];
	size_t n;
	int ok = in && out;

	while (ok && (n = fread(buf, 1, sizeof buf, in)) > 0) ok = fwrite(buf, 1, n, out) == n;
	if (in) {
		ok = !ferror(in) && ok;
		fclose(in);
	}
	if (out) ok = fclose(out) == 0 && ok;
	return ok;
}

/* Whether a handheld whose card keeps KEPT would keep NEW in its place: the
 * card is a scratch folder, and the answer is appcat_keep's */
static int keep_says(const char *kept, const char *new_, const char *keys, int level, char *say, size_t cap, FILE *out)
{
	const char *tmp = getenv("TMPDIR");
	char card[PATH_MAX - 64], store[PATH_MAX - 32], path[PATH_MAX], why[APPCAT_WHY_MAX] = "", *text, *arena;
	appcat cat;
	size_t n;
	int r = 1;

	if (!(text = file_text(new_, 0, &n, say, cap))) return 1;
	if (snprintf(card, sizeof card, "%s/appcat-keep.XXXXXX", tmp && tmp[0] ? tmp : "/tmp") >= (int)sizeof card ||
	    !mkdtemp(card)) {
		snprintf(say, cap, "no scratch folder for the question (%s)", strerror(errno));
		free(text);
		return 1;
	}
	if (snprintf(store, sizeof store, "%s/.store", card) >= (int)sizeof store ||
	    snprintf(path, sizeof path, "%s/apps-%d.txt", store, level) >= (int)sizeof path) {
		snprintf(say, cap, "the scratch folder's name is too long");
		rmdir(card);
		free(text);
		return 1;
	}
	arena = malloc(APPCAT_ARENA_MAX);
	if (!arena) {
		snprintf(say, cap, "%s: out of memory", new_);
	} else if (strcmp(kept, "-") && (mkdir(store, 0755) || !copy_file(kept, path))) {
		snprintf(say, cap, "%s: it could not be put on the scratch card (%s)", kept, strerror(errno));
	} else if (appcat_keep(store, keys, level, text, n, arena, APPCAT_ARENA_MAX, &cat, why, sizeof why) != APPCAT_OK) {
		snprintf(say, cap, "%s", why);
	} else {
		snprintf(say, cap, "KEPT: %d apps, seq %lld, API level %d, signed by key %s", cat.napps, cat.seq, cat.api,
		         cat.keyid);
		if (out) records(out, &cat);
		r = 0;
	}
	nftw(card, gone, 16, FTW_DEPTH | FTW_PHYS);
	free(arena);
	free(text);
	return r;
}

/* What a command printed after its verdict */
static int printed(FILE *out, const char *want)
{
	char got[1024];
	size_t n;

	rewind(out);
	n = fread(got, 1, sizeof got - 1, out);
	got[n] = '\0';
	rewind(out);
	if (ftruncate(fileno(out), 0)) return 0;
	if (strcmp(got, want)) printf("       it printed:\n%s", got);
	return !strcmp(got, want);
}

/* How many entries a folder has; -1 for one that cannot be read */
static int entries(const char *dir)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	int n = 0;

	if (!d) return -1;
	while ((e = readdir(d)))
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) n++;
	closedir(d);
	return n;
}

static void command(void)
{
	static const char PATH[] = T "/list.txt", OLDER[] = T "/older.txt", NEWER[] = T "/newer.txt", PLAIN[] = T "/plain.txt";
	/* Two apps, one of them stopped at its own build, one that left */
#define STOP12 "stop moss-quest 12 It sent data it did not say it would.\n"
#define BODY   BLOCK_DROP MOSS "left dice-tray\n" STOP12 "end 2\n"
#define LINES  "app block-drop 32 offered\n" \
               "app moss-quest 12 stopped It sent data it did not say it would.\n" \
               "left dice-tray\n" \
               "stop moss-quest 12 It sent data it did not say it would.\n"
	static char buf[sizeof GOOD + 256];
	char say[512], want[128];
	FILE *out = tmpfile();
	size_t n;

	printf("the command, on a file\n");
	if (!out || setenv("TMPDIR", T "/scratch", 1)) {
		check(0, "the check's own file for what the command prints");
		return;
	}
	memcpy(buf, HEAD BODY, sizeof HEAD BODY - 1);
	n = sign(buf, sizeof HEAD BODY - 1);
	snprintf(want, sizeof want, "OK: 2 apps, seq 1842, API level 1, signed by key %s", KEY_ID);
	check(write_file(PATH, buf, n) && file_says(PATH, KEYS, 1, say, sizeof say, out) == 0 && !strcmp(say, want),
	      "a signed list: OK, what it holds and which key signed it, 0");
	check(printed(out, LINES),
	      "and a line for each thing it holds: an app offered, an app stopped with the reason, a left line, a stop line");
	check(file_says(PATH, ELSE, 1, say, sizeof say, out) == 1 && strstr(say, "does not have") && printed(out, ""),
	      "against keys that lack its key: the reason, 1, and not a line of the list");
	check(file_says(PATH, KEYS, 2, say, sizeof say, NULL) == 1 && strstr(say, "reads level 2's"),
	      "for a handheld of another level: the reason, 1");
	buf[60] = (char)(buf[60] ^ 4);
	check(write_file(PATH, buf, n) && file_says(PATH, KEYS, 1, say, sizeof say, NULL) == 1 && strstr(say, "does not match"),
	      "with a byte changed: the reason, 1");
	/* The same changed list, by its lines alone: they still read, and
	 * the verdict cannot be taken for the one above */
	check(file_says(PATH, NULL, 1, say, sizeof say, out) == 0 &&
	      !strcmp(say, "UNSIGNED: 2 apps, seq 1842, API level 1, no signature checked") && !strstr(say, "OK") &&
	      printed(out, LINES),
	      "--lines on a list whose signature is wrong: UNSIGNED, never OK, and the same lines");
	check(write_file(PLAIN, HEAD BODY, sizeof HEAD BODY - 1) && file_says(PLAIN, NULL, 1, say, sizeof say, out) == 0 &&
	      !strcmp(say, "UNSIGNED: 2 apps, seq 1842, API level 1, no signature checked") && printed(out, LINES),
	      "--lines on a list with no sign line yet: UNSIGNED, what it holds, 0");
	check(file_says(PLAIN, KEYS, 1, say, sizeof say, out) == 1 && strstr(say, "is no sign line") && printed(out, ""),
	      "the same file asked as a handheld takes it: not signed, 1");
	check(file_says(PLAIN, NULL, 2, say, sizeof say, NULL) == 1 && strstr(say, "reads level 2's"),
	      "--lines for another level: the reason, 1");
	check(write_file(PLAIN, HEAD BLOCK_DROP MOSS "end 4\n", sizeof HEAD BLOCK_DROP MOSS "end 4\n" - 1) &&
	      file_says(PLAIN, NULL, 1, say, sizeof say, out) == 1 && strstr(say, "counts 4 apps") && printed(out, ""),
	      "--lines on a list that breaks a rule: the reason, 1");
	check(write_file(PLAIN, HEAD BLOCK_DROP MOSS "lfet dice-tray\nend 2\n", sizeof HEAD BLOCK_DROP MOSS "lfet dice-tray\nend 2\n" - 1) &&
	      file_says(PLAIN, NULL, 1, say, sizeof say, NULL) == 1 && strstr(say, "check its spelling"),
	      "--lines on a keyword spelled wrong: refused, 1");
	check(write_file(PLAIN, HEAD BLOCK_DROP MOSS "end 2", sizeof HEAD BLOCK_DROP MOSS "end 2" - 1) &&
	      file_says(PLAIN, NULL, 1, say, sizeof say, NULL) == 1 && strstr(say, "cut short"),
	      "--lines on a list whose last line does not end: the reason, 1");
	check(write_file(PLAIN, "", 0) && file_says(PLAIN, NULL, 1, say, sizeof say, NULL) == 1 && strstr(say, "empty"),
	      "--lines on an empty file: the reason, 1");
	n = variant(buf, "runtime native\nsize 1887436", "runtmie native\nruntime native\nsize 1887436");
	snprintf(want, sizeof want, "apps list line %d: it starts with no keyword of the list", line_of(GOOD, "runtime native"));
	check(write_file(PATH, buf, n) && file_says(PATH, KEYS, 1, say, sizeof say, NULL) == 1 && strstr(say, want) == say &&
	      strstr(say, "check its spelling"),
	      "a keyword spelled wrong, which a handheld reads past: refused here, by its line, 1");
	n = variant(buf, END, "end 4\n");
	check(write_file(PATH, buf, n) && file_says(PATH, KEYS, 1, say, sizeof say, NULL) == 1 && strstr(say, "counts 4 apps"),
	      "a signed list that breaks a rule: the reason, 1");
	remove(PATH);
	check(file_says(PATH, KEYS, 1, say, sizeof say, NULL) == 1 && strstr(say, PATH),
	      "a file that is not there: its name and why, 1");
	check(file_says(PATH, NULL, 1, say, sizeof say, NULL) == 1 && strstr(say, PATH),
	      "--lines on a file that is not there: its name and why, 1");

	/* --keep: seq 1842 on the card, and 1843 off the network */
	memcpy(buf, HEAD BODY, sizeof HEAD BODY - 1);
	n = sign(buf, sizeof HEAD BODY - 1);
	check(write_file(OLDER, buf, n), "the check's own older list");
	memcpy(buf, "zyper-catalog 1\nseq 1843\napi 1\n" BODY, sizeof HEAD BODY - 1);
	n = sign(buf, sizeof HEAD BODY - 1);
	check(write_file(NEWER, buf, n), "the check's own newer list");
	snprintf(want, sizeof want, "KEPT: 2 apps, seq 1843, API level 1, signed by key %s", KEY_ID);
	check(keep_says(OLDER, NEWER, KEYS, 1, say, sizeof say, out) == 0 && !strcmp(say, want) && printed(out, LINES),
	      "--keep, a newer list over the kept one: KEPT, the new list's lines, 0");
	check(keep_says(NEWER, OLDER, KEYS, 1, say, sizeof say, out) == 1 &&
	      strstr(say, "its seq 1842 is lower than the kept list's 1843") && printed(out, ""),
	      "--keep, an older list over the kept one: the reader's reason with both numbers, 1");
	check(keep_says(NEWER, NEWER, KEYS, 1, say, sizeof say, NULL) == 0 && !strcmp(say, want),
	      "--keep, the kept list again: KEPT");
	snprintf(want, sizeof want, "KEPT: 2 apps, seq 1842, API level 1, signed by key %s", KEY_ID);
	check(keep_says("-", OLDER, KEYS, 1, say, sizeof say, NULL) == 0 && !strcmp(say, want),
	      "--keep on a card that keeps none (-): KEPT");
	/* The card's file changed: no list, and no floor, as on a card */
	buf[60] = (char)(buf[60] ^ 4);
	check(write_file(PATH, buf, n) && keep_says(PATH, OLDER, KEYS, 1, say, sizeof say, NULL) == 0 && !strcmp(say, want),
	      "--keep over a kept file that no longer verifies: it is no floor, as on a card");
	check(keep_says(OLDER, PATH, KEYS, 1, say, sizeof say, NULL) == 1 && strstr(say, "does not match"),
	      "--keep, a new list changed after it was signed: the reason, 1");
	check(keep_says(OLDER, NEWER, ELSE, 1, say, sizeof say, NULL) == 1 && strstr(say, "does not have"),
	      "--keep against keys that lack the new list's key: the reason, 1");
	check(keep_says(OLDER, NEWER, T "/update-keys", 1, say, sizeof say, NULL) == 1 && strstr(say, "System Update's"),
	      "--keep against System Update's keys: refused by the folder's name, 1");
	check(keep_says(OLDER, NEWER, KEYS, 2, say, sizeof say, NULL) == 1 && strstr(say, "reads level 2's"),
	      "--keep for a handheld of another level: the reason, 1");
	check(keep_says(T "/no-such.txt", NEWER, KEYS, 1, say, sizeof say, NULL) == 1 && strstr(say, T "/no-such.txt"),
	      "--keep with a kept file that is not there: its name, 1 (a card with none is -)");
	check(entries(T "/scratch") == 0, "and every scratch card it made is removed");
	remove(PATH);
	remove(OLDER);
	remove(NEWER);
	remove(PLAIN);
	fclose(out);
}

static int gone(const char *path, const struct stat *st, int kind, struct FTW *at)
{
	(void)st;
	(void)kind;
	(void)at;
	return remove(path);
}

/* The check's folder, new: the last run's goes first */
static int setup(void)
{
	static const char *const DIRS[] = {
		T, KEYS, ELSE, SWAPPED, T "/update-keys", T "/update", T "/update/keys", T "/empty", T "/card", T "/changed", T "/scratch",
	};
	char path[256];
	size_t i;

	mkdir("build-native", 0755);
	if (nftw(T, gone, 16, FTW_DEPTH | FTW_PHYS) && errno != ENOENT) return 0;
	for (i = 0; i < sizeof DIRS / sizeof DIRS[0]; i++)
		if (mkdir(DIRS[i], 0755)) return 0;
	if (!(KEY = new_key(KEYS, KEY_ID)) || !(OTHER = new_key(ELSE, OTHER_ID))) return 0;
	/* The trusted key itself in folders named as System Update's, and
	 * its name on another key */
	snprintf(path, sizeof path, T "/update-keys/%s.pem", KEY_ID);
	if (!put_key(KEY, path)) return 0;
	snprintf(path, sizeof path, T "/update/keys/%s.pem", KEY_ID);
	if (!put_key(KEY, path)) return 0;
	snprintf(path, sizeof path, SWAPPED "/%s.pem", KEY_ID);
	return put_key(OTHER, path);
}

static int usage(const char *me)
{
	fprintf(stderr, "usage: %s                                  the check\n"
	        "       %s FILE KEYS [LEVEL]                a list as a handheld takes it\n"
	        "       %s --lines FILE [LEVEL]             a list's lines, its signature not checked\n"
	        "       %s --keep KEPT NEW KEYS [LEVEL]     whether NEW is kept over KEPT (- for no kept list)\n",
	        me, me, me, me);
	return 2;
}

int main(int argc, char **argv)
{
	if (argc > 1) {
		char say[512];
		int lines = !strcmp(argv[1], "--lines"), keep = !strcmp(argv[1], "--keep"), r;
		/* Where the level is, when it is said */
		int at = lines ? 3 : keep ? 5 : 3;

		if (argc != at && argc != at + 1) return usage(argv[0]);
		if (!lines && !keep && argv[1][0] == '-' && argv[1][1] == '-') return usage(argv[0]);
		{
			int level = argc == at + 1 ? atoi(argv[at]) : 1;
			FILE *out = tmpfile();
			char line[APPCAT_LINE_MAX + 64];

			if (!out) {
				fprintf(stderr, "%s: no scratch file (%s)\n", argv[0], strerror(errno));
				return 1;
			}
			r = keep  ? keep_says(argv[2], argv[3], argv[4], level, say, sizeof say, out)
			  : lines ? file_says(argv[2], NULL, level, say, sizeof say, out)
			          : file_says(argv[1], argv[2], level, say, sizeof say, out);
			/* The verdict first, then the list's lines: none when it is refused */
			puts(say);
			rewind(out);
			while (!r && fgets(line, sizeof line, out)) fputs(line, stdout);
			fclose(out);
		}
		return r;
	}
	if (!setup()) {
		printf("  FAIL the check's folder and keys could not be made in " T "\n");
		return 1;
	}
	reads();
	signature();
	refuses();
	limits();
	asks();
	kept();
	changed_copies();
	command();
	EVP_PKEY_free(KEY);
	EVP_PKEY_free(OTHER);
	printf("appcat: %d failed\n", fails);
	return fails != 0;
}
