/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_CARDLOGS_H
#define ZYPEROS_CARDLOGS_H

/* The logs Report a Bug saved, out of an app's sight before it gets a card.
 *
 * A version before 1.1.3 saved them at the card's top, zyperos-logs.tar.gz,
 * and so does zyperos-update for a Roll Back to one. An app that was allowed
 * the player's files reads every plain file there: the box hides folders
 * (src/cardown.h), and a file at the top cannot be hidden for a card that
 * has two names for it (FAT's short names). So the app's keeper
 * (tools/zyapp.c) moves the pack into ZyperOS/logs, which no app sees and
 * where Report a Bug keeps it since 1.1.3, before the card is on the stage.
 *
 * MOVED, never copied, never removed, and never over anything: with a pack
 * there already it takes the next free name (zyperos-logs-2.tar.gz). Half a
 * pack, which a power cut left as zyperos-logs.tar.gz.new, goes the same way.
 * Only a plain file by one of these two names is looked at. The pack's name,
 * its folder and the Roll Back's note are src/reportcard.h's.
 *
 * It stays where it is, and the app gets no card, when
 *
 *   - a Roll Back waits for the restart (.userdata/DEVICE/update/rollback, of
 *     any handheld the card was in): the version it goes to looks at the top
 *     alone;
 *   - the version is on trial (ZyperOS/.trial): one that goes back by itself
 *     takes ZyperOS and all in it along. The trial ends seconds into a start
 *     that works;
 *   - it cannot be moved: a card that is read only, or with no ZyperOS.
 *
 * No SDL and no platform header: tools/cardlogs-check.c holds it on the
 * host. */
#include "reportcard.h"
#include "safemove.h"

#include <dirent.h>
#include <stdbool.h>

#define CARDLOGS_HALF ".new"      /* src/atomic.h's temporary */
#define CARDLOGS_MOST 99          /* the names tried in the folder */
#define CARDLOGS_WHY  160

#define CARDLOGS_NONE  0          /* nothing of it at the top */
#define CARDLOGS_MOVED 1
#define CARDLOGS_STAYS (-1)       /* still at the top: no app gets this card */

/* Whether a plain file is there by that name: 1, 0, or -1 where the card does
 * not say (errno) */
static inline int cardlogs_plain(int dir, const char *name)
{
	struct stat st;

	if (fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) == 0) return S_ISREG(st.st_mode);
	return errno == ENOENT || errno == ENOTDIR ? 0 : -1;
}

/* Whether a Roll Back waits, on the card open at `top`: 1, 0, or -1 */
static inline int cardlogs_goes_back(int top)
{
	int fd = openat(top, ".userdata", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC), r = 0, err;
	char note[320];
	struct dirent *e;
	DIR *d;

	if (fd < 0) return errno == ENOENT ? 0 : -1;
	if (!(d = fdopendir(fd))) {
		safemove_close(fd);
		return -1;
	}
	while (r == 0) {
		errno = 0;
		if (!(e = readdir(d))) {
			if (errno) r = -1;
			break;
		}
		if (e->d_name[0] == '.') continue;
		if (snprintf(note, sizeof note, "%s/" REPORT_CARD_GOES_BACK, e->d_name) >= (int)sizeof note) continue;
		r = cardlogs_plain(dirfd(d), note);
	}
	err = errno;
	closedir(d);
	errno = err;
	return r;
}

/* The nth name for the pack in its folder, `half` for half a one */
static inline void cardlogs_name(char *out, size_t n, int nth, bool half)
{
	char num[16] = "";

	if (nth > 1) snprintf(num, sizeof num, "-%d", nth);
	snprintf(out, n, "zyperos-logs%s.tar.gz%s", num, half ? CARDLOGS_HALF : "");
}

/* One of the two at the top into `logs`: 0, or -1 (errno) */
static inline int cardlogs_move(int top, int logs, bool half)
{
	char from[64], to[64];
	int nth;

	cardlogs_name(from, sizeof from, 1, half);
	for (nth = 1; nth <= CARDLOGS_MOST; nth++) {
		cardlogs_name(to, sizeof to, nth, half);
		/* Renamed and not written out is out of an app's sight too: after
		 * a power cut it is at the top again, and is moved again */
		if (safemove_new_at(top, from, logs, to) != SAFEMOVE_NOT) return 0;
		if (errno != EEXIST) return -1;
	}
	return -1;
}

static inline int cardlogs_say(char why[CARDLOGS_WHY], const char *what, int err)
{
	snprintf(why, CARDLOGS_WHY, "%s%s%s", what, err ? ": " : "", err ? strerror(err) : "");
	return CARDLOGS_STAYS;
}

/* The pack at the top of the card open at `top`, into ZyperOS/logs. With
 * CARDLOGS_STAYS `why` says why. */
static inline int cardlogs_aside_at(int top, char why[CARDLOGS_WHY])
{
	int zyperos, logs, half, back, there[2], r = CARDLOGS_MOVED;
	char name[64];

	why[0] = '\0';
	for (half = 0; half < 2; half++) {
		cardlogs_name(name, sizeof name, 1, half);
		if ((there[half] = cardlogs_plain(top, name)) < 0) return cardlogs_say(why, "looking for it", errno);
	}
	if (!there[0] && !there[1]) return CARDLOGS_NONE;
	if ((back = cardlogs_goes_back(top)) < 0) return cardlogs_say(why, "looking for a Roll Back", errno);
	if (back) return cardlogs_say(why, "a Roll Back waits for the restart", 0);
	if ((back = cardlogs_plain(top, "ZyperOS/.trial")) < 0) return cardlogs_say(why, "looking for a trial", errno);
	if (back) return cardlogs_say(why, "this version is on trial", 0);
	if ((zyperos = openat(top, "ZyperOS", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)) < 0)
		return cardlogs_say(why, "no ZyperOS folder", errno);
	if (mkdirat(zyperos, "logs", 0755) == 0) {
		/* On the card before anything is in it */
		if (SAFEMOVE_FSYNC(zyperos) != 0) r = cardlogs_say(why, "its folder", errno);
	} else if (errno != EEXIST) {
		r = cardlogs_say(why, "making its folder", errno);
	}
	logs = openat(zyperos, "logs", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (logs < 0 && r == CARDLOGS_MOVED) r = cardlogs_say(why, "opening its folder", errno);
	for (half = 0; half < 2 && r == CARDLOGS_MOVED; half++)
		if (there[half] && cardlogs_move(top, logs, half) != 0) r = cardlogs_say(why, "moving it", errno);
	if (logs >= 0) close(logs);
	close(zyperos);
	/* What counts is the card as it is now, not what a call answered */
	for (half = 0; half < 2 && r == CARDLOGS_MOVED; half++) {
		cardlogs_name(name, sizeof name, 1, half);
		if (cardlogs_plain(top, name) != 0) r = cardlogs_say(why, "it is there still", 0);
	}
	return r;
}

/* The same for the card whose top is `card` */
static inline int cardlogs_aside(const char *card, char why[CARDLOGS_WHY])
{
	int top = open(card, O_RDONLY | O_DIRECTORY | O_CLOEXEC), r;

	if (top < 0) return cardlogs_say(why, "opening the card", errno);
	r = cardlogs_aside_at(top, why);
	close(top);
	return r;
}

#endif
