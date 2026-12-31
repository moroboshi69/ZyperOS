/* SPDX-License-Identifier: GPL-3.0-only */
/* The app store's list (docs/apps.md, "The list"): the one signed text file
 * that says which apps the catalog offers, which ones left, and which builds
 * must not start. This is the handheld's reader of it: the signature, the
 * lines, the questions the store and an install ask of it, and the copy kept
 * on the card so the store opens with no network.
 *
 * The list is the only thing of the store the handheld trusts, and it is
 * read off a network. So: nothing is taken from a list before its signature
 * is checked; the reader takes bytes and their count and needs no NUL after
 * them, reads none past the count, and keeps nothing between calls; it
 * allocates nothing (the caller gives it one block, the arena, and every
 * string of a read list is in there); and what it takes is held to every
 * rule below, so no later piece asks again whether an id is a safe folder
 * name, a size fits, or an address is https.
 *
 * Two files. src/appcat.c is the lines and the questions: it opens no file
 * and needs no library, and it is in the launcher's build as every file of
 * src/ is. src/signed/appcat_kept.c is the signature and the kept copy,
 * which need OpenSSL's libcrypto (src/signed/listsign.c). The launcher links
 * no libcrypto today, so nothing of src/signed is in its build: what opens
 * the store links those two files and libcrypto, as System Update's program
 * links listsign.c.
 *
 * The file
 * --------
 * Text, one record a line, in the form System Update's lists have
 * (docs/updates.md):
 *
 *     zyper-catalog 1
 *     seq <number>
 *     api <level>
 *     app <id> <build> <version>          one for each app, to its end-app
 *     name <text>
 *     by <text>
 *     kind <games|apps|tools>
 *     what <text>
 *     line <text>
 *     api <level>
 *     runtime <native|name>
 *     asks <rumble|lights|internet|card> <reason>
 *     folder <card folder>
 *     needs <word>
 *     size <the pack's bytes> <its bytes on the card>
 *     sha256 <64 hex digits>
 *     url <https address>
 *     icon <sha256> <size> <https address>
 *     shot <sha256> <size> <https address>
 *     tested <handheld> <handheld> ...
 *     license <SPDX name>
 *     source <https address>
 *     board <number>
 *     end-app
 *     runtime <name> <sha256> <size> <https address>
 *     left <id>
 *     stop <id> <build> <reason>
 *     end <count of app records>
 *     sign <key id> <base64 Ed25519 signature>
 *
 * The first three lines are those three, in that order: the format, then
 * the list's place in time, then the API level it is for. Which level a
 * list is for is known before any record is read, so a list for a later
 * level is refused as that ("needs a newer ZyperOS") and not for whatever
 * line of it this reader would have tripped on first.
 *
 *   zyper-catalog  The format. A change an old reader must not read past
 *             changes this number, and this reader refuses the list.
 *   seq       1 to 999999999999999. It only grows; see "The kept copy".
 *   api       1 to 999: the API level the list is for. The catalog has one
 *             list a level (apps-<level>.txt), and a handheld reads its own
 *             level's alone: a higher one needs a newer ZyperOS, and a lower
 *             one is another handheld's list, which lacks the stop lines of
 *             the apps that need this level.
 *
 * After them come app records, runtime, left and stop lines, in any order,
 * then end and sign, and nothing after sign.
 *
 * An app record is the lines from "app" to "end-app". Its words are the
 * pack's manifest's (src/zypack.h), held to the same rules by the same code:
 *
 *   app       The id (zypack_id_ok), the build (1 to 999999999) and the
 *             version (16 printable characters at most, no space). No id
 *             has two records.
 *   name, by, kind, what, line, runtime
 *             As in a manifest, each once, each there.
 *   api       The lowest level the app needs, 1 to the list's own. With
 *             none it is the list's.
 *   asks      As in a manifest: a line each, none twice. Its word is one
 *             of a manifest's four (zypack_ask_ok), card for the whole card
 *             among them; a record with any other word is no record of
 *             this format, and the list is refused: a thing the handheld
 *             has no row for would be asked of nobody.
 *   folder    As in a manifest (zypack_folder_ok): once at most.
 *   needs     As in a manifest: one word a line, 8 at most, none twice.
 *   size      The pack's bytes, then its bytes on the card, each 1 to
 *             999999999. Once, there.
 *   sha256    The pack's, 64 digits of 0-9 and a-f. Once, there.
 *   url       Where the pack is: https:// and a host, printable ASCII with
 *             no space, 255 bytes at most. Once, there. The contract names
 *             no host a pack must come from (the same bytes check out from
 *             any mirror), so the reader holds the address to https and the
 *             bytes to the hash.
 *   icon      The icon's SHA-256, its bytes (1 to 8388608) and its address,
 *             as url's. Once at most.
 *   shot      A picture, as icon. Five at most.
 *   tested    The handhelds it was tested on, by their ids: 1 to 16 words in
 *             an id's letters, 32 at most each, none twice. Once at most.
 *   license, source
 *             As in a manifest. Once at most each.
 *   board     The app's item on the ZyperOS Board, 1 to 999999999. Once at
 *             most.
 *
 * A record's key this reader does not know is read past and counted, so an
 * older ZyperOS reads a newer list. But a line inside a record that starts
 * with one of the list's own keywords (zyper-catalog, seq, app, left, stop,
 * end, sign) is a record that lost its end-app, and the list is refused: a
 * stop line read past as some record's unknown key would be a stop nobody
 * hears.
 *
 *   runtime   Outside a record: a shared runtime, by its name (a word in an
 *             id's letters, never "native"), its SHA-256, its bytes (1 to
 *             999999999) and its address. None twice, 32 at most. A record
 *             whose runtime is not native names one the list has.
 *   left      An app no longer offered; installed copies keep working. An id
 *             once, and never one with a record.
 *   stop      An id, a build, and why in 120 characters at most: that build
 *             and every older one do not start. One line an id; a later stop
 *             of a higher build takes the line's place. A record whose build
 *             a stop line covers stays in the list and is never offered
 *             (appcat_app.stopped): refusing the whole list for it would
 *             hide the stop itself.
 *   end       How many app records there are, 0 to 2048. The list ends
 *             here; only its signature follows.
 *   sign      The key's id (16 hex digits) and the signature, 88 characters
 *             of base64 as OpenSSL writes them. The last line.
 *
 * Any other keyword outside a record is a later level's line: read past and
 * counted.
 *
 * The bytes: 2 MiB a file and 1023 bytes a line at most; UTF-8 with no NUL,
 * no control character (a tab and a CR are two) and none of the characters
 * that turn text around, as a manifest's; every line ends in LF, the last
 * too; none is empty, none starts or ends with a space, and its words have
 * one space between them. 2048 apps, 2048 left lines and 1024 stop lines at
 * most: far more than a catalog reviewed app by app has, and few enough that
 * a look through them all costs nothing. A list past any of them is refused
 * whole, with the number in its reason.
 *
 * The signature
 * -------------
 * Ed25519 over every byte up to and including the end line's newline, which
 * is every byte before the sign line. The check is System Update's own
 * (src/signed/listsign.c): the key is <keys_dir>/<key id>.pem, and the key in the
 * file must be the one its name says. appcat_verify takes the last line for
 * the sign line and everything before it for what was signed, so there is no
 * byte of a list it does not account for: a list it passes is the catalog's,
 * byte for byte.
 *
 * The store's keys are in the image at /etc/zyperos/catalog-keys/
 * (APPCAT_KEYS; res/apps/keys in this repository), and they are never System
 * Update's. The two are apart on purpose: whoever holds the store's key can
 * offer apps, which run in the box, and never a system; whoever holds an
 * update key signs systems and has no word in the store. A reader pointed at
 * System Update's folder would undo that in silence, with every check still
 * passing. So appcat_verify refuses a keys_dir that is that folder by its
 * name (.../update-keys, and the repository's .../update/keys) before it
 * reads a key, and says why.
 *
 * The kept copy
 * -------------
 * Apps/.store/apps-<level>.txt on the card: the last good list, as its bytes
 * came. appcat_keep writes it only for a list that verified and read whole,
 * and whose seq is not lower than the kept one's, so an old list, signed in
 * its day, cannot take the place of a newer one and hide a stop. The card is
 * anybody's to change, so appcat_load_kept trusts the file no more than the
 * network: it checks the signature again. A kept file that no longer
 * verifies is no list, and no floor for the next one either; whoever can
 * change the card could as well have removed it.
 *
 * A fuzz target is this much, with a static arena, and links src/appcat.c
 * and src/zypack.c alone:
 *
 *     appcat cat;
 *     appcat_parse((const char *)data, size, 1, arena, sizeof arena, &cat, NULL, 0);
 */
#ifndef ZYPEROS_APPCAT_H
#define ZYPEROS_APPCAT_H

#include <stdbool.h>
#include <stddef.h>

#include "zypack.h"

#define APPCAT_FORMAT        1                  /* the first line's number */
#define APPCAT_KEYS          "/etc/zyperos/catalog-keys"

#define APPCAT_FILE_MAX      (2u << 20)
#define APPCAT_LINE_MAX      1023
#define APPCAT_SEQ_MAX       999999999999999LL
#define APPCAT_APPS_MAX      2048
#define APPCAT_RUNTIMES_MAX  32
#define APPCAT_LEFT_MAX      2048
#define APPCAT_STOPS_MAX     1024
#define APPCAT_SIZE_MAX      999999999L         /* a pack, a runtime, on the card */
#define APPCAT_PICTURE_MAX   (8L << 20)         /* an icon, a picture */
#define APPCAT_URL_MAX       255
#define APPCAT_SHOTS         5
#define APPCAT_TESTED        16
#define APPCAT_TESTED_MAX    32                 /* one handheld's id */
#define APPCAT_STOP_CHARS    120

/* A reason fits in this, whole */
#define APPCAT_WHY_MAX       256

typedef enum {
	APPCAT_OK = 0,
	APPCAT_NONE,        /* appcat_load_kept: the card keeps no list */
	APPCAT_BAD,         /* no list by the rules above: cut short, changed, a rule broken */
	APPCAT_UNTRUSTED,   /* no key of this image signed these bytes */
	APPCAT_NEWER,       /* a list of a later format or level: it needs a newer ZyperOS */
	APPCAT_OLDER,       /* appcat_keep: its seq is lower than the kept list's */
	APPCAT_ROOM,        /* the arena is too small for it */
	APPCAT_FILE,        /* the kept copy could not be read, or written */
} appcat_result;

/* A file the list names: its SHA-256, its bytes, where it is. sha256 is ""
 * for an icon the record does not have. */
typedef struct {
	const char *sha256;
	long size;
	const char *url;
} appcat_file;

typedef struct {
	const char *what;           /* rumble, lights, internet or card */
	const char *reason;
} appcat_ask;

/* One app. Every string is there: "" where the record has no such line. */
typedef struct {
	const char *id;
	long build;
	const char *version;
	const char *name, *by, *kind, *what, *line;
	int api;                    /* the lowest level it needs */
	const char *runtime;        /* "native", or a runtime the list has */
	appcat_ask asks[ZYPACK_ASKS];
	int nasks;
	const char *folder;
	const char *needs[ZYPACK_NEEDS];
	int nneeds;
	long size, on_card;         /* the pack's bytes, and on the card */
	const char *sha256, *url;   /* the pack's */
	appcat_file icon;
	appcat_file shots[APPCAT_SHOTS];
	int nshots;
	const char *tested[APPCAT_TESTED];
	int ntested;
	const char *license, *source;
	long board;                 /* 0 for none */
	bool stopped;               /* a stop line covers this very build */
	int unknown;                /* its lines read past */
} appcat_app;

typedef struct {
	const char *name;
	appcat_file file;
} appcat_runtime;

typedef struct {
	const char *id;
	long build;                 /* this build and every older one */
	const char *reason;
} appcat_stop;

/* A list as read. Everything it points to is in the arena it was read
 * into, and is good for as long as that block is left alone. */
typedef struct {
	int format;                 /* APPCAT_FORMAT */
	long long seq;
	int api;
	const appcat_app *apps;     /* in the list's order */
	int napps;
	const appcat_runtime *runtimes;
	int nruntimes;
	const char *const *left;
	int nleft;
	const appcat_stop *stops;
	int nstops;
	char keyid[17];             /* the key its sign line names */
	int unknown;                /* lines read past outside a record */
	int unknown_line;           /* the first one's line, in or out of a record */
} appcat;

/* The arena a list needs, at its most: this holds any list there is. A
 * list of a hundred apps needs about a tenth of it; appcat_arena says how
 * much one text needs. */
#define APPCAT_ARENA_MAX \
	((size_t)APPCAT_FILE_MAX + 64 + (size_t)APPCAT_APPS_MAX * sizeof(appcat_app) + \
	 (size_t)APPCAT_RUNTIMES_MAX * sizeof(appcat_runtime) + (size_t)APPCAT_LEFT_MAX * sizeof(char *) + \
	 (size_t)APPCAT_STOPS_MAX * sizeof(appcat_stop))
size_t appcat_arena(const char *text, size_t len);

/* ---- the lines (src/appcat.c) ------------------------------------------------- */

/* Read a list for a handheld of API level `level` into `out`, with its
 * strings in `arena`. APPCAT_OK with every field inside its rule. Else `out`
 * is all zero and `why` says which rule, with the line where there is one
 * ("apps list line 12: ..."): APPCAT_NEWER for a list of a later format or
 * a higher level, whose reason ends in "needs a newer ZyperOS"; APPCAT_ROOM
 * for an arena under appcat_arena(text, len); APPCAT_BAD for the rest. The
 * signature is not checked here: only a list appcat_verify passed is worth
 * reading. */
appcat_result appcat_parse(const char *text, size_t len, int level, void *arena, size_t arena_len,
                           appcat *out, char *why, size_t why_len);

/* The same for a list that is in the arena already: its `len` bytes are the
 * first of the `arena_len` there, and they are cut into the list's strings
 * where they lie. For the reader of a file, which need not hold it twice. */
appcat_result appcat_parse_in(void *arena, size_t len, size_t arena_len, int level,
                              appcat *out, char *why, size_t why_len);

/* A list's seq from its first three lines alone, when they are this
 * format's and level `level`'s; 0 for any other text. For a list whose
 * signature passed and whose lines are not wanted: the kept one, when a new
 * one comes. */
long long appcat_seq(const char *text, size_t len, int level);

/* A sign line's two words by their shape: a key's id of 16 hex digits and
 * the NUL, and a signature in the one spelling it has, `sig_len` characters
 * at `sig` */
bool appcat_sign_ok(const char *id, const char *sig, size_t sig_len);

/* ---- what the store and an install ask of a list ---------------------------- */

/* The record of an id; NULL when the list offers no such app */
const appcat_app *appcat_find(const appcat *cat, const char *id);
/* A shared runtime by its name; NULL for "native" and for none */
const appcat_runtime *appcat_runtime_of(const appcat *cat, const char *name);
/* Whether build `build` of `id` must not start: a stop line names that
 * build or a newer one. Its reason goes to *reason when that is not NULL. */
bool appcat_stopped(const appcat *cat, const char *id, long build, const char **reason);
/* Whether the app left the store: its installed copies keep working, and
 * say No longer in the store */
bool appcat_left(const appcat *cat, const char *id);
/* The record to update an installed build to: the list's, when its build is
 * higher and no stop line covers it. NULL when there is nothing newer. */
const appcat_app *appcat_update_for(const appcat *cat, const char *id, long installed_build);
/* Whether the store offers `app` on a handheld of API level `level` that
 * has the `nhas` things at `has` ("stick"): its level at or under the
 * handheld's, every word of its needs among them, and its build not
 * stopped. */
bool appcat_fits(const appcat_app *app, int level, const char *const *has, int nhas);

/* ---- the signature and the kept copy (src/signed/appcat_kept.c) -------------- */

/* Whether the image has a key of the store's at all: an image with none has
 * no store. False for System Update's folder, whatever is in it. */
bool appcat_has_key(const char *keys_dir);

/* The signature of the `len` bytes at `text` against the keys in keys_dir.
 * APPCAT_OK for a list one of them signed, every byte of it. APPCAT_BAD for
 * bytes that do not end in a sign line, and for System Update's folder as
 * keys_dir; APPCAT_UNTRUSTED for a key the image lacks and a signature that
 * does not match. `why` gets one sentence for the log, or ""; it may be
 * NULL. Nothing of the list's own lines is looked at: that is appcat_parse. */
appcat_result appcat_verify(const char *text, size_t len, const char *keys_dir, char *why, size_t why_len);

/* Keep a list that came off the network: `dir` is the card's Apps/.store,
 * made when it is not there. The bytes are written, whole or not at all, as
 * <dir>/apps-<level>.txt only after appcat_verify and appcat_parse passed
 * them and their seq is not lower than the kept list's (APPCAT_OLDER, with
 * both numbers in `why`). A list that is the kept one, byte for byte, is
 * not written again. With APPCAT_OK, `out` (when not NULL) is the list as
 * read, in `arena`. The arena also holds the kept file while it is checked:
 * APPCAT_ARENA_MAX is always enough. */
appcat_result appcat_keep(const char *dir, const char *keys_dir, int level, const char *text, size_t len,
                          void *arena, size_t arena_len, appcat *out, char *why, size_t why_len);

/* Read the kept list back: its signature again, then its lines. APPCAT_NONE
 * when the card keeps none for this level. */
appcat_result appcat_load_kept(const char *dir, const char *keys_dir, int level, void *arena, size_t arena_len,
                               appcat *out, char *why, size_t why_len);

#endif
