#ifndef ZYPEROS_SENDASK_H
#define ZYPEROS_SENDASK_H

/* What the system makes of the paths an app names for a send to another
 * handheld (zy_send, sdk/include/zyper/zyper.h).
 *
 * An app in its box names files and folders as it sees them: under
 * ZYRUN_CARD or ZYRUN_CARD2 (src/zyrun.h). The one that takes the request
 * for it, outside the box and with every right, must send nothing the app
 * could not read itself. So each path is taken by the app's own view and by
 * nothing else:
 *
 *   - It is under one of the two cards as the app has them, below the top.
 *     Nothing else the app can name is a place: not the system's folders,
 *     not the stage the cards stand on, not the app's own folder.
 *   - No step back, no step that stays, no empty step. A dot name is
 *     hidden, at the top and below it.
 *   - No name the sender refuses by its form: a backslash, a space or a dot
 *     at a name's end, a name over 255 bytes, a path of 512 bytes or more.
 *   - Its first name is one that may be sent from a card's top at all
 *     (src/cardown.h's cardown_sent): none of the system's own (ZyperOS,
 *     Apps, Developer, a dot name), no file the system wrote there under
 *     its own name (zyperos-logs.tar.gz), not Emulators, not Save States,
 *     in any capitals, on BOTH cards.
 *   - Walked where it is, each step is a name ITS FOLDER LISTS, and it is
 *     judged in the list's own spelling. A card can find an entry by a name
 *     its list does not have (vfat's short names, a dot at a name's end on
 *     exFAT and vfat): such a name is "not there" here, as it is for a
 *     change at a card's top (src/carddo.c). No entry is ever compared by
 *     its number, which a card of these kinds may give anew.
 *   - Each step is a folder that is no link, and the last a plain file or
 *     a folder: a link is never gone through and never sent.
 *   - Each step is open to the app itself: user 0 with no capability, so
 *     the mode's own bits count (a second card may be ext4, where a file of
 *     another user with mode 0600 is closed to an app).
 *
 * One path that fails refuses the whole list: nothing is sent in part
 * because of a rule here. No file is opened for reading, and nothing is
 * written.
 *
 * This judges at the moment the system's pages are asked for: at the
 * question, and for a request that waited its turn, again when its turn
 * comes (src/sendkeep.c), as the app ran on meanwhile. The sender judges
 * each path again as it sends (src/share.c), since time passed; the app is
 * stopped from the pages' start to their end, so it changes nothing in
 * between.
 */

#include <stdbool.h>
#include <stddef.h>
#include <sys/stat.h>

/* The most paths one send names: what an offer holds (ZY_SEND_MOST) */
#define SENDASK_MOST 48
/* The longest path under a card's top, in bytes, and the longest name in it
 * (255): the sender's own limits (src/share.c). A card of the exFAT kind
 * holds a name of 255 characters, which is up to 765 bytes: a name of more
 * than 255 bytes is refused here, and zyper.h says so. */
#define SENDASK_PATH_MOST 511
/* The same path as the app names it, with its card's name in the box and
 * a slash before it: the longer of the two names (ZYRUN_CARD2) */
#define SENDASK_SEEN_MOST (SENDASK_PATH_MOST + 14)

enum sendask {
	SENDASK_OK = 0,
	SENDASK_PLACE,   /* under no card as the app has it, or a card's own top */
	SENDASK_NAME,    /* a step back, one that stays, an empty one, a dot name below the top; a list that is not whole */
	SENDASK_OWN,     /* the system's own folder at a card's top */
	SENDASK_LINK,    /* a link on the way or at its end; no plain file and no folder */
	SENDASK_GONE,    /* not there, or its card is not in */
	SENDASK_LONG,    /* longer than a path is, or than the room for the list */
	SENDASK_MANY,    /* more than SENDASK_MOST */
	SENDASK_CLOSED,  /* its mode closes it to the app itself */
};

/* A reason as a log says it */
const char *sendask_text(enum sendask why);

/* `seen`, a path as the app names it, to its card (1 or 2) and its path
 * under that card's top (a pointer into `seen`). No file is touched. */
enum sendask sendask_map(const char *seen, int *card, const char **rel);

/* `rel` walked from `top`, a card's real top open as a folder: SENDASK_OK
 * where each step is a name its folder lists, a folder that is no link and
 * open to the app, and the last a plain file or a folder open to it. The
 * path in the lists' own spelling goes into `as_listed` (`cap` bytes). */
enum sendask sendask_walk(int top, const char *rel, char *as_listed, size_t cap);

/* Whether the app itself may read what `st` says: user 0 with no capability
 * and no group but 0, so the mode's own bits count (the owner's where the
 * owner is 0, else the group's where the group is 0, else everybody's). A
 * file to read, a folder to list and to go into. THE SENDER ASKS THIS OF
 * EVERY ENTRY it takes below a folder that was named, on what it has open:
 * the walk here judges the named path alone, and a folder open to the app
 * may hold a file that is closed to it. */
bool sendask_open_to_app(const struct stat *st);

/* The name the folder open at `dir` lists for `asked`, into `listed`: 1
 * with it (the same bytes; or, where none has the same bytes, the one name
 * that differs in capitals alone), 0 where the list has none (a name only
 * the card's driver would find is none), 2 where more than one differs in
 * capitals alone, -1 where the list cannot be read whole */
int sendask_listed(int dir, const char *asked, char listed[256]);

/* The list an app hands over, `len` bytes of paths with a zero byte after
 * each, to the real paths in `out`, a zero byte after each: how many, with
 * their bytes in *out_len. `root2` is NULL with no second card in. 0, with
 * nothing in `out` and the reason in *why, where one path fails. */
int sendask_list(const char *bytes, size_t len, const char *root1, const char *root2, char *out, size_t cap,
                 size_t *out_len, enum sendask *why);

/* The list as the system gets it from an app, one path a record
 * (CARDASK_SEND_PATH in src/cardask.h), kept until its CARDASK_SEND: the
 * bytes sendask_list takes. A path past the most is not kept and makes the
 * list `over`, which its send answers for. */
struct sendask_got {
	char bytes[SENDASK_MOST * (SENDASK_SEEN_MOST + 1)];
	size_t len;
	int n;
	bool over;
	unsigned id;   /* the request's number, which each record of its list carries */
};
void sendask_got_init(struct sendask_got *g);
/* One more path, of the list with the number `id`. A path of another number
 * than the list kept begins a new list: what an app left of a list it never
 * sent (a record not taken, a send it gave up) is not a part of its next. */
void sendask_got_add(struct sendask_got *g, unsigned id, const char *path);
/* The send itself, with the number `id`, which says its list has `said`
 * paths: SENDASK_OK with the list whole in g, SENDASK_MANY where more came
 * than a list may have, and SENDASK_GONE where the list kept is another
 * number's or its count is not the one said (a record of the list was lost
 * on the way, and a part of a list is never sent). */
enum sendask sendask_got_whole(const struct sendask_got *g, unsigned id, int said);

/* ---- How often ----
 *
 * A send brings the system's pages up over the app, and an app must not be
 * able to keep the player on them. One send at a time; and after one's end
 * no page comes for SENDGATE_GAP_MS, so an app that asks without end shows
 * a page at most that often. A send asked inside that time WAITS ITS TURN
 * (src/sendkeep.h): the player who leaves the pages and at once asks again
 * gets the pages, a moment later, and never a refusal that names no true
 * reason. One more send asked while one waits or is at work ends refused,
 * with no page. */
#define SENDGATE_GAP_MS 3000

struct sendgate {
	bool asked;   /* one is asked and not yet over */
	bool any;     /* one was over before */
	long ended;   /* when the last one was over */
};

void sendgate_init(struct sendgate *g);
/* Whether a send asked at `now` is taken; with yes, it is the one asked */
bool sendgate_take(struct sendgate *g, long now);
/* How long from `now` until the gap after the last one's end is over: 0
 * where a send may be taken now */
long sendgate_left(const struct sendgate *g, long now);
void sendgate_end(struct sendgate *g, long now);

#endif
