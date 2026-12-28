/* SPDX-License-Identifier: GPL-3.0-only */
/* Whose a name at a card's top is: the one table of the names there that
 * are not the player's own. Four things ask it, and each must give the
 * same answer or one is a way around another:
 *
 *   - an app's box, for the layers a card is in for an app with the card
 *     permission (src/zyrun.c's zyrun_card_top, tools/zycard.h);
 *   - a folder the player picks for an app, which is bound for it to write
 *     (src/zyapp.c's zyapp_pick_ok, and the launcher's picker, which lists
 *     only what that takes);
 *   - a folder a manifest names (src/zypack.c's zypack_card_own);
 *   - a name an app with the card permission asks the system to make,
 *     rename or remove at a card's top (src/cardask.h), and the app's own
 *     library, which says so before it asks (the SDK's zy_card_own).
 *
 * src/zyrun.h, "A card in the box", says why each name is here and where
 * the system runs or reads it. A header alone, so the box, zyapp, the
 * store's engine and the launcher have it with nothing more to link. The
 * SDK is under another license and links nothing of this: the names reach
 * it as a list written out (tools/cardgen.py reads the lists below
 * and writes sdk/src/cardnames.h), so a name is added here and nowhere
 * else, each list one name a line as that reads them.
 *
 * Names are compared as the card's own filesystem compares them: exFAT and
 * FAT hold two cases of a letter to be one name, so "roms" is Roms. */
#ifndef ZYPEROS_CARDOWN_H
#define ZYPEROS_CARDOWN_H

#include <stdbool.h>
#include <stddef.h>

#include "cardruns.h"

enum cardown {
	CARDOWN_PLAYER,  /* the player's: an app with the card writes it */
	CARDOWN_HIDDEN,  /* the system's own, which no app reads */
	CARDOWN_KEPT,    /* what the system runs programs from: read, never written */
	CARDOWN_GAMES,   /* a games root: its own top, its ports and the folders of the systems whose
	                  * games are programs kept, the rest the player's */
};

/* Two names the card's filesystem holds to be one: ASCII, any case */
static inline bool cardown_same(const char *a, const char *b)
{
	for (; *a && *b; a++, b++) {
		char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
		char y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;

		if (x != y) return false;
	}
	return *a == *b;
}

/* The system's own, which no app reads. ZyperOS itself is CARDOWN_STEMS's,
 * with every folder named ZyperOS and a dot and more: what System Update
 * stages, keeps to go back to, and sets aside (ZyperOS.next, .prev, .swap,
 * and any it comes to make). */
#define CARDOWN_HIDDEN_NAMES(X) \
	X("TortOS") \
	X("Apps") \
	X("Developer")
#define CARDOWN_STEMS(X) \
	X("ZyperOS")
/* What the system runs programs from: read, never written */
#define CARDOWN_KEPT_NAMES(X) \
	X("Emulators") \
	X("Bios") \
	X("Ports")
/* A games root */
#define CARDOWN_GAMES_NAMES(X) \
	X("Roms")
/* ...and the folder in one that is its ports, kept as the top's is */
#define CARDOWN_PORTS_NAMES(X) \
	X("Ports")
/* The folders the system makes at a card's top and reads by their names,
 * the player's files in them: an app with the card writes in one, and its
 * name is the system's all the same, so no app's folder takes it, and it is
 * neither renamed nor removed for one. The contract's (docs/apps.md, "Card
 * folders") and the rest the system makes there: Cheats (src/cheats.c),
 * Collections (src/collect.h), Screenshots (src/shotname.h), Licenses
 * (mk/payload.sh), Borders and Overlays (src/border_pic.c); and what an
 * app's box calls the two cards. A new folder of the system's at the card's top goes in one of
 * these lists in the same change. */
#define CARDOWN_SHELF_NAMES(X) \
	X("Saves") \
	X("Music") \
	X("Audiobooks") \
	X("Videos") \
	X("Menu Music") \
	X("Save States") \
	X("Cheats") \
	X("Collections") \
	X("Screenshots") \
	X("Licenses") \
	X("Borders") \
	X("Overlays") \
	X("Card") \
	X("Card 2")
/* A computer's own at a card's top, neither the system's nor the player's:
 * the folder Windows makes on every card it has seen. (What a Mac leaves
 * there starts with a dot, and is hidden with every dot name.) Nobody's
 * folder takes the name, and it is neither renamed nor removed for an app;
 * a file manager shows it only where it shows hidden files. The start's
 * sweep takes it away (sd/zyperos/launch.sh, card_sweep). */
#define CARDOWN_LITTER_NAMES(X) \
	X("System Volume Information")

/* A folder named `name` is one of a system whose games are programs: files
 * the system runs with its own rights, outside any box, and that reach the
 * handheld's files or start other programs by their engine's own design
 * (config/systems.cfg's files lines, which say it of every system; the list
 * is src/cardruns.h, generated). Kept in a games root and at a card's top,
 * as Ports is and for the same reason: an app never makes code run outside
 * its box. */
static inline bool cardown_runs(const char *name)
{
#define X(n) n,
	static const char *const runs[] = { CARDOWN_RUNS_NAMES(X) };
#undef X
	size_t i;

	for (i = 0; name && i < sizeof runs / sizeof runs[0]; i++)
		if (cardown_same(name, runs[i])) return true;
	return false;
}

/* The folders such a system loads programs from inside one of the player's
 * folders at a card's top (Saves/openbor): the i-th folder of `top`, NULL
 * past the last. Kept in the folder that is otherwise the app's to write. */
static inline const char *cardown_runs_in(const char *top, size_t i)
{
#define X(t, f) { t, f },
	static const struct { const char *top, *folder; } in[] = { CARDOWN_RUNS_IN(X) };
#undef X
	size_t k;

	for (k = 0; top && k < sizeof in / sizeof in[0]; k++)
		if (cardown_same(top, in[k].top) && i-- == 0) return in[k].folder;
	return NULL;
}

/* A folder named `name` at a card's top. No name at all is nobody's. */
static inline enum cardown cardown_top(const char *name)
{
#define X(n) n,
	static const char *const hidden[] = { CARDOWN_HIDDEN_NAMES(X) };
	static const char *const stems[] = { CARDOWN_STEMS(X) };
	static const char *const kept[] = { CARDOWN_KEPT_NAMES(X) };
	static const char *const games[] = { CARDOWN_GAMES_NAMES(X) };
#undef X
	size_t i, k;

	if (!name || name[0] == '\0' || name[0] == '.') return CARDOWN_HIDDEN;
	for (k = 0; k < sizeof stems / sizeof stems[0]; k++) {
		const char *stem = stems[k];
		char head[32];

		for (i = 0; stem[i] && name[i] && i < sizeof head - 1; i++) head[i] = name[i];
		head[i] = '\0';
		if (cardown_same(head, stem) && (name[i] == '\0' || name[i] == '.')) return CARDOWN_HIDDEN;
	}
	for (i = 0; i < sizeof hidden / sizeof hidden[0]; i++)
		if (cardown_same(name, hidden[i])) return CARDOWN_HIDDEN;
	for (i = 0; i < sizeof kept / sizeof kept[0]; i++)
		if (cardown_same(name, kept[i])) return CARDOWN_KEPT;
	/* A second card's top may be its games root */
	if (cardown_runs(name)) return CARDOWN_KEPT;
	for (i = 0; i < sizeof games / sizeof games[0]; i++)
		if (cardown_same(name, games[i])) return CARDOWN_GAMES;
	return CARDOWN_PLAYER;
}

/* Whether `name` is one of the system's folders of the player's files */
/* What the system itself writes at a card's top as a plain file, under its
 * own name and a dash: zyperos-logs.tar.gz (the logs Report a Bug saved,
 * where an older version left them at the top) and zyperos-no-start.txt.
 * This is no word of cardown_top: the box hides folders, and a player's own
 * folder may be named "ZyperOS-backup", which must stay the player's and
 * shown. It is for what the system hands on for somebody else: such a name
 * is never sent to another handheld. */
static inline bool cardown_system_file(const char *name)
{
#define X(n) n,
	static const char *const stems[] = { CARDOWN_STEMS(X) };
#undef X
	size_t i, k;

	for (k = 0; name && k < sizeof stems / sizeof stems[0]; k++) {
		const char *stem = stems[k];
		char head[32];

		for (i = 0; stem[i] && name[i] && i < sizeof head - 1; i++) head[i] = name[i];
		head[i] = '\0';
		if (cardown_same(head, stem) && name[i] == '-') return true;
	}
	return false;
}

/* What no send takes from a card's top beside what is hidden: where the
 * system runs programs from, and the launcher's own save states */
#define CARDOWN_NOT_SENT_NAMES(X) \
	X("Emulators") \
	X("Save States")

/* Whether a file or a folder of this name at a card's top may be sent to
 * another handheld at all: one rule for whoever asks and whoever sends */
static inline bool cardown_sent(const char *name)
{
#define X(n) n,
	static const char *const no[] = { CARDOWN_NOT_SENT_NAMES(X) };
#undef X
	size_t i;

	if (cardown_top(name) == CARDOWN_HIDDEN || cardown_system_file(name)) return false;
	for (i = 0; i < sizeof no / sizeof no[0]; i++)
		if (cardown_same(name, no[i])) return false;
	return true;
}

static inline bool cardown_shelf(const char *name)
{
#define X(n) n,
	static const char *const shelf[] = { CARDOWN_SHELF_NAMES(X) };
#undef X
	size_t i;

	for (i = 0; name && i < sizeof shelf / sizeof shelf[0]; i++)
		if (cardown_same(name, shelf[i])) return true;
	return false;
}

/* Whether `name` is a computer's own at a card's top */
static inline bool cardown_litter(const char *name)
{
#define X(n) n,
	static const char *const litter[] = { CARDOWN_LITTER_NAMES(X) };
#undef X
	size_t i;

	for (i = 0; name && i < sizeof litter / sizeof litter[0]; i++)
		if (cardown_same(name, litter[i])) return true;
	return false;
}

/* A device's name to Windows, which opens no folder called one: CON, PRN,
 * AUX, NUL, COM1 to COM9, LPT1 to LPT9 */
static inline bool cardown_windows(const char *name)
{
	char stem[4];

	if (!name) return false;
	if (cardown_same(name, "CON") || cardown_same(name, "PRN") || cardown_same(name, "AUX") ||
	    cardown_same(name, "NUL"))
		return true;
	if (!name[0] || !name[1] || !name[2] || name[3] < '1' || name[3] > '9' || name[4]) return false;
	stem[0] = name[0];
	stem[1] = name[1];
	stem[2] = name[2];
	stem[3] = '\0';
	return cardown_same(stem, "COM") || cardown_same(stem, "LPT");
}

/* Whether a name at a card's top is nobody's: none the box hides or keeps,
 * no games root, none of the system's folders, no name Windows keeps. What
 * a folder or a file of the player's own may be called there. */
static inline bool cardown_free(const char *name)
{
	return name && cardown_top(name) == CARDOWN_PLAYER && !cardown_shelf(name) && !cardown_litter(name) &&
	       !cardown_windows(name);
}

/* A folder named `name` in a games root is its ports: kept. So is one
 * cardown_runs names. */
static inline bool cardown_ports(const char *name)
{
#define X(n) n,
	static const char *const ports[] = { CARDOWN_PORTS_NAMES(X) };
#undef X
	size_t i;

	for (i = 0; name && i < sizeof ports / sizeof ports[0]; i++)
		if (cardown_same(name, ports[i])) return true;
	return false;
}

#endif
