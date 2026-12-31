/* SPDX-License-Identifier: GPL-3.0-only */
/* An app pack's zyper.manifest (docs/apps.md, "zyper.manifest"): the text at
 * the top of a .zyper pack that says what the app is, what starts it and what
 * it asks for. Read here into a struct of a fixed size, for the store before
 * it installs a pack, for the launcher before it starts one, and for the
 * catalog's robot and a maker at a computer (tools/zypack-check.c).
 *
 * A manifest is what a stranger wrote, and it is read before anything else
 * of the pack is trusted. So the reader takes the bytes and their count, and
 * needs no NUL after them; it reads none past the count, allocates nothing
 * and keeps nothing between calls; and what it takes is held to every rule
 * below, so that no later piece has to ask again whether an id is a safe
 * folder name or an exec stays inside the pack.
 *
 * The file, as the contract has it: text, one key a line, a space, its
 * value. The first line is "zyper-pack 1". The rest come in any order.
 *
 *   id        3 to 32 of a-z, 0-9 and "-", the first a letter. It is a
 *             folder's name on the card (Apps/<id>) and a word in the
 *             catalog's list, which is why it is this narrow.
 *   name      24 characters at most       by       32 at most
 *   what      24 at most                  line     60 at most
 *   kind      games, apps or tools
 *   version   1 to 16 printable ASCII characters with no space: it is a
 *             word of the list's "app" line. For people; never compared.
 *   build     1 to 999999999              api      1 to 999
 *   runtime   native, or a shared runtime's name, in an id's letters
 *   exec      the program: a path inside the pack, of A-Z a-z 0-9 . _ + -
 *             and "/", 127 bytes at most, with no "/" at either end and no
 *             empty, "." or ".." part. Needed with runtime native, and
 *             refused with any other: a runtime starts its own games.
 *   license   an SPDX name: 1 to 64 of A-Z a-z 0-9 . + -. That it is an
 *             open one is the catalog's to say, from SPDX's list.
 *   source    https:// and an address, printable ASCII, 200 bytes at most
 *   asks      rumble, lights, internet or card, then the maker's reason, 60
 *             characters at most. One line each, none twice. card is the
 *             whole card as a file manager needs it (docs/apps.md, "The
 *             whole card"): the strongest thing an app can ask for.
 *   folder    one folder at the top of the card: 1 to 32 letters, digits
 *             and single spaces, each word's first a capital or a digit,
 *             and none of the card's own (zypack_folder_ok). Optional, once.
 *   memory    1 to 4096, in MB. Optional, once.
 *   control   a button, then what it does in 24 characters at most. The
 *             buttons an app is given: a b x y l1 r1 l2 r2 l3 r3 start
 *             select up down left right dpad lstick rstick. None twice.
 *   needs     one word in an id's letters, 16 at most (stick). One line
 *             each, none twice, 8 at most.
 *
 * Every key but asks, control and needs is there once at most, and every one
 * from id to source is there, exec as said. A key this reader does not know
 * is read past, as System Update's lists are, so a later level adds a key and
 * an older handheld still starts the pack; how many there were is in the
 * struct, since to a maker one is more likely a key spelled wrong, and
 * tools/zypack-check.c refuses the file for it. What must not be read past
 * changes the first line's number.
 *
 * The bytes: UTF-8 and nothing else, with no NUL, no control character (a
 * tab is one), no byte order mark, and none of the characters that turn the
 * text around or break a line (U+2028, U+2029, U+202A to U+202E, U+2066 to
 * U+2069): the store shows a maker's words beside what the app asks for, and
 * they must read as they were written. Each line ends in LF or CRLF, the
 * last one too; none is empty, none starts or ends with a space, and a key
 * and its value have one space between them. */
#ifndef ZYPEROS_ZYPACK_H
#define ZYPEROS_ZYPACK_H

#include <stdbool.h>
#include <stddef.h>

#define ZYPACK_FORMAT        1      /* the first line's number */
/* The whole file, and one line without its line end. The longest line a
 * manifest has by its own rules is an asks line: "asks internet " and 60
 * characters of four bytes each, 254 bytes. A manifest with every key, every
 * button and eight needs at their longest is under 5 KB. */
#define ZYPACK_FILE_MAX      8192
#define ZYPACK_LINE_MAX      255

#define ZYPACK_ID_MIN        3
#define ZYPACK_ID_MAX        32
#define ZYPACK_NAME_CHARS    24
#define ZYPACK_BY_CHARS      32
#define ZYPACK_WHAT_CHARS    24
#define ZYPACK_LINE_CHARS    60
#define ZYPACK_VERSION_MAX   16
#define ZYPACK_BUILD_MAX     999999999L
#define ZYPACK_API_MAX       999
#define ZYPACK_EXEC_MAX      127
#define ZYPACK_LICENSE_MAX   64
#define ZYPACK_SOURCE_MAX    200
#define ZYPACK_REASON_CHARS  60
#define ZYPACK_FOLDER_MAX    32
#define ZYPACK_MEMORY_MAX    4096   /* MB */
#define ZYPACK_DOES_CHARS    24
#define ZYPACK_ASKS          4      /* rumble, lights, internet, card */
#define ZYPACK_CONTROLS      19     /* every button an app is given, once */
#define ZYPACK_NEEDS         8
#define ZYPACK_NEED_MAX      16

/* A value counted in characters is UTF-8: four bytes a character at most */
#define ZYPACK_TEXT(chars)   ((chars) * 4 + 1)

/* A reason of zypack_parse fits in this, whole */
#define ZYPACK_WHY_MAX       256
/* And zypack_asks_more's words: "rumble lights internet card folder" */
#define ZYPACK_MORE_MAX      40

typedef struct {
	char what[12];                              /* rumble, lights, internet or card */
	char reason[ZYPACK_TEXT(ZYPACK_REASON_CHARS)];
} zypack_ask;

typedef struct {
	char button[8];                             /* "a", "l1", "dpad" */
	char does[ZYPACK_TEXT(ZYPACK_DOES_CHARS)];
} zypack_control;

typedef struct {
	int  format;                                /* ZYPACK_FORMAT */
	char id[ZYPACK_ID_MAX + 1];
	char name[ZYPACK_TEXT(ZYPACK_NAME_CHARS)];
	char by[ZYPACK_TEXT(ZYPACK_BY_CHARS)];
	char kind[8];                               /* "games", "apps" or "tools" */
	char what[ZYPACK_TEXT(ZYPACK_WHAT_CHARS)];
	char line[ZYPACK_TEXT(ZYPACK_LINE_CHARS)];
	char version[ZYPACK_VERSION_MAX + 1];
	long build;
	int  api;
	char runtime[ZYPACK_ID_MAX + 1];            /* "native", or a runtime's name */
	char exec[ZYPACK_EXEC_MAX + 1];             /* "" for a runtime's game */
	char license[ZYPACK_LICENSE_MAX + 1];
	char source[ZYPACK_SOURCE_MAX + 1];
	zypack_ask asks[ZYPACK_ASKS];               /* in the file's order */
	int  nasks;
	char folder[ZYPACK_FOLDER_MAX + 1];         /* "" for none */
	int  memory;                                /* MB; 0 for no memory line */
	zypack_control controls[ZYPACK_CONTROLS];   /* in the file's order */
	int  ncontrols;
	char needs[ZYPACK_NEEDS][ZYPACK_NEED_MAX + 1];
	int  nneeds;
	/* The keys read past: how many lines, and the first one's line and key
	 * (its first 32 bytes) */
	int  unknown;
	int  unknown_line;
	char unknown_key[33];
} zypack_manifest;

/* Read a manifest: `len` bytes at `text`, with or without a NUL after them.
 * True with every field of `out` set and inside its rule. False for a file
 * that breaks one, `out` all zero and `why` one sentence a maker can act on,
 * with the line where there is one ("zyper.manifest line 3: ..."). `why` may
 * be NULL; ZYPACK_WHY_MAX bytes hold any reason whole, and a shorter one is
 * cut at a whole character. */
bool zypack_parse(const char *text, size_t len, zypack_manifest *out, char *why, size_t why_len);

/* An id by the rule above: what a folder under Apps or a word of the list
 * is held to before it is used as one */
bool zypack_id_ok(const char *id);

/* A card folder an app may name, by the rule above. Never one the card
 * already has a use for, in any case of its letters, since the card's
 * filesystem holds "books" and "Books" to be one folder: Roms, Saves, Bios,
 * Music, Audiobooks, Videos, Menu Music, Save States, Apps (docs/apps.md,
 * "Card folders"), ZyperOS, Cheats, Collections, Screenshots, Emulators,
 * Licenses, Borders, Overlays, Developer, Ports, TortOS and Windows's own
 * System Volume Information; nor Card or Card 2, the names an app's box has
 * for the cards themselves; nor a name Windows keeps for a device (CON, PRN, AUX, NUL, COM1
 * to COM9, LPT1 to LPT9), which a computer with Windows cannot open on the
 * card. A dot folder is refused by its dot. */
bool zypack_folder_ok(const char *name);

/* Whether a name at the card's top is the card's own, in any case of its
 * letters: one of the folders above, a folder an app's box hides or keeps
 * read only (src/cardown.h: ZyperOS.next and its like too), a name Windows
 * keeps, a dot name, or no name at all. What zypack_folder_ok refuses for whose it is, without its
 * rule of Title Case, for a folder the player already has and picks for an
 * app (src/zyapp.h, "The folders the player picked"). */
bool zypack_card_own(const char *name);

/* A path inside the pack, by exec's rule above */
bool zypack_path_ok(const char *path);

/* Whether the app asks for `what`: "rumble", "lights", "internet", "card",
 * or "folder" for a card folder of any name. False for any other word. */
bool zypack_asks(const zypack_manifest *m, const char *what);

/* Whether `update` asks for something `on_card` does not: the update that
 * waits and asks before it installs (docs/apps.md, "On the handheld"). The
 * new things go to `more` as words with a space between them, in the order
 * rumble, lights, internet, card, folder; "" for none. A card folder is new when
 * the app had none, or had one of another name. What an update no longer
 * asks for is not looked at. ZYPACK_MORE_MAX bytes hold them all; a shorter
 * `more` is cut at a whole word. */
bool zypack_asks_more(const zypack_manifest *on_card, const zypack_manifest *update,
                      char *more, size_t more_len);

/* The rules above for one value each, for the catalog's list (src/appcat.h):
 * it carries a manifest's words, and holds them to these same rules, so that
 * what the store shows of an app is what its pack says once it is installed. */

/* How many characters the `n` bytes at `s` are, when they are text by the
 * rule of "The bytes" above; -1 when they are not (not UTF-8, a NUL, a
 * control character, a character that turns the text around) */
long zypack_chars(const char *s, size_t n);
/* A word in an id's letters, 1 to `most` long: a runtime's name, a need */
bool zypack_word_ok(const char *s, size_t most);
/* A whole number from 1 to `most` (999999999 at most), digits alone, the
 * first not 0: a build, a level, a size */
bool zypack_number(const char *s, long most, long *out);
/* kind's three words, and asks's four */
bool zypack_kind_ok(const char *kind);
bool zypack_ask_ok(const char *what);
/* A version, a license's SPDX name, and an address as source's rule has it:
 * https://, a host, printable ASCII with no space, `most` bytes at most */
bool zypack_version_ok(const char *version);
bool zypack_license_ok(const char *license);
bool zypack_https_ok(const char *url, size_t most);

#endif
