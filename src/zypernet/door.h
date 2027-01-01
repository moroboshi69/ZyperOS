/* SPDX-License-Identifier: GPL-3.0-only */
/* p2d's door (--pin): who may play, decided with no socket and no clock of
 * its own, so tools/zypernet/door-check.c can be several browsers at once.
 *
 * On the Wi-Fi network the handheld has joined, anyone on that network could
 * open the play page, so a browser plays only once it has sent the game's
 * PIN. Wrong PINs are counted two ways:
 *
 *   - by address, the browser's without its port: the DOOR_TRIES-th wrong
 *     one in a row from an address shuts that address out for DOOR_LOCK_MS,
 *     the numbers of File Transfer's gate (src/hare.c). One browser's
 *     guesses never keep out a friend on another address;
 *   - for the PIN: after DOOR_MAX wrong ones in all, from any address,
 *     no PIN is taken. A machine on the network can take as many addresses
 *     as it likes, so only this count bounds a search of the 10,000 PINs:
 *     DOOR_MAX guesses, one chance in a thousand. The price is that a
 *     stranger who sends DOOR_MAX wrong PINs closes the door to a friend
 *     who has not come in yet, or whose link drops; a friend playing plays
 *     on. A new PIN opens it again.
 *
 * The count for the PIN outlives p2d. The launcher keeps the PIN for the
 * whole game, through Player 2 stopped and started again (src/p2.c), so
 * a page that dropped comes back by itself; the count is kept as long, in
 * DOOR_FILE, which p2d reads at its start (--wrong) and writes at each
 * wrong PIN, so a stop and a start gives a guesser no new count. Once the
 * file says DOOR_MAX, the launcher makes a new PIN at the next start,
 * removes the file, and the handheld's screen shows the new code. The
 * count by address is p2d's alone, in memory: the one for the PIN bounds a
 * search across starts. */
#ifndef ZYPERNET_DOOR_H
#define ZYPERNET_DOOR_H

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdlib.h>
#include <unistd.h>

#define DOOR_TRIES    5          /* wrong in a row from an address */
#define DOOR_LOCK_MS  30000L     /* then that address waits */
#define DOOR_MAX  10         /* wrong in all for one PIN: then a new PIN */
#define DOOR_FILE "/tmp/zyperos-p2-wrong"

/* A browser's address, its port left out (an IPv4 address mapped into IPv6
 * is that IPv4 address); n is 0 when it could not be had, and all such
 * share one count */
typedef struct {
	unsigned char a[16];
	unsigned char n;
} door_peer;

typedef enum {
	DOOR_IN,        /* the right PIN: it plays */
	DOOR_WRONG,     /* a wrong one, with tries left */
	DOOR_LOCKED,    /* its address waits DOOR_LOCK_MS, the PIN not looked at */
	DOOR_CLOSED,    /* no PIN taken: DOOR_MAX wrong ones for this PIN */
} door_says;

/* The PIN (digits, GUEST_PIN_MAX at most; "" for no door) and the wrong
 * ones it has had already, from DOOR_FILE; every address's count new */
void door_init(const char *pin, int wrong);
bool door_on(void);

/* The PIN `pin` (n bytes) from `who` at `now_ms`: what to tell it, and with
 * DOOR_WRONG the tries `left` before its address waits or no PIN is taken,
 * whichever comes first. A closed door or a waiting address does not count
 * the PIN. */
door_says door_knock(const door_peer *who, const char *pin, int n, long now_ms, int *left);

/* The wrong PINs in all for this PIN, and that count into `path` whole (by a
 * rename: a p2d killed in the middle leaves the old count, never none) */
int door_wrong(void);
bool door_keep(const char *path);

/* The address on the other end of socket `fd` */
bool door_peer_of(int fd, door_peer *out);

/* The count in DOOR_FILE as p2d wrote it: 0 with no file (no wrong PIN
 * yet for this PIN), and DOOR_MAX for one that cannot be read or does
 * not hold a count, so a door that cannot tell is closed. The launcher reads
 * it too (src/player2.c), so this is inline. */
static inline int door_read(const char *path)
{
	char b[16], *end;
	ssize_t n;
	long v;
	int fd = open(path, O_RDONLY | O_CLOEXEC);

	if (fd < 0) return errno == ENOENT ? 0 : DOOR_MAX;
	n = read(fd, b, sizeof b - 1);
	close(fd);
	if (n <= 0) return DOOR_MAX;
	b[n] = '\0';
	v = strtol(b, &end, 10);
	if (end == b || (*end && *end != '\n') || v < 0) return DOOR_MAX;
	return v > DOOR_MAX ? DOOR_MAX : (int)v;
}

#endif
