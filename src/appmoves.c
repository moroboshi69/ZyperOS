/* SPDX-License-Identifier: GPL-3.0-only */
/* An app's moves, said to the system: see appmoves.h. */
#include "appmoves.h"

#include "pathat.h"
#include "pathmove.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LIST_DIR ".userdata/shared/.zyperos"

static const char *card2_of(const struct appmoves *m) { return m->has2 ? m->card2 : NULL; }

/* How many times the launcher began this list: a digit in a file beside
 * it, 0 with no file or with one that says nothing */
static int tries_read(int root)
{
	char c = 0;
	int fd = at_open(root, APPMOVES_TRIES_FILE, O_RDONLY, 0);

	if (fd < 0) return 0;
	if (read(fd, &c, 1) != 1) c = 0;
	close(fd);
	return c >= '1' && c <= '9' ? c - '0' : 0;
}

/* Written before the list is read, and put on the card: what this guards
 * against ends the launcher, or the handheld, in the middle of the reading */
static void tries_write(int root, int tries)
{
	const char c = (char)('0' + (tries > 9 ? 9 : tries));
	int fd = at_open(root, APPMOVES_TRIES_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0644);

	if (fd < 0) return;
	if (write(fd, &c, 1) == 1) fsync(fd);
	close(fd);
}

/* The list taken away, and its folder put on the card: true only where
 * both worked, or no list was there. The count of the starts goes with it. */
static bool list_gone(const struct appmoves *m)
{
	bool gone = false;
	int root = at_root(m->card), dir;

	if (root < 0) return false;
	if (at_unlink(root, MOVEDLIST_FILE, 0) == 0 || errno == ENOENT) {
		at_unlink(root, APPMOVES_TRIES_FILE, 0);
		if ((dir = at_dir(root, LIST_DIR, false)) >= 0) {
			gone = fsync(dir) == 0;
			close(dir);
		}
	}
	close(root);
	return gone;
}

static bool noted(void *ctx) { return list_gone(ctx); }

/* The list is done with, with no go of its own: taken away, and with it
 * gone the ids that the note keeps for it. What is next is what the note
 * still has to say. */
static enum appmoves_next drop(struct appmoves *m)
{
	if (list_gone(m)) pm_note_forget(NULL);
	else fprintf(stderr, "moves: the list of an app's moves could not be taken away: %s\n", strerror(errno));
	movedfold_free(&m->fold);
	return pm_owed() > 0 ? APPMOVES_SAY : APPMOVES_NOTHING;
}

enum appmoves_next appmoves_begin(struct appmoves *m, const char *card, const char *card2)
{
	char file[MOVEDLIST_PATH + sizeof MOVEDLIST_FILE + 1], was[MOVEDLIST_RUNS][MOVEDLIST_ID];
	const char *done[MOVEDLIST_RUNS];
	struct stat st;
	int root, tries, i, nd = 0, err;

	memset(m, 0, sizeof *m);
	movedfold_init(&m->fold);
	if (!card || !card[0] || snprintf(m->card, sizeof m->card, "%s", card) >= (int)sizeof m->card) return APPMOVES_NOTHING;
	if (card2 && card2[0] && snprintf(m->card2, sizeof m->card2, "%s", card2) < (int)sizeof m->card2) m->has2 = true;
	snprintf(file, sizeof file, "%s/" MOVEDLIST_FILE, m->card);
	if ((root = at_root(m->card)) < 0) return APPMOVES_NOTHING;
	if (at_lstat(root, MOVEDLIST_FILE, &st) != 0) {
		err = errno;
		close(root);
		/* No list: an id that the note still keeps is of a list that is
		 * gone, and what the note has to say is said as at any start */
		if (err == ENOENT) pm_note_forget(NULL);
		return APPMOVES_NOTHING;
	}
	tries = tries_read(root);
	if (tries < APPMOVES_TRIES) tries_write(root, tries + 1);
	close(root);
	if (tries >= APPMOVES_TRIES) {
		fprintf(stderr, "moves: the list of an app's moves was begun %d times and never finished: taken away, nothing of it is said\n",
		        tries);
		return drop(m);
	}
	if (!movedlist_load(file, m->card, card2_of(m), NULL, 0, &m->fold, &m->said)) {
		fprintf(stderr, "moves: %s is no list\n", file);
		movedfold_free(&m->fold);
		return APPMOVES_NOTHING;
	}
	/* The runs that the note has were said: a cut came between the note
	 * and the list's going. The list is read again without them. */
	for (i = 0; m->said.whole && i < m->said.runs; i++) {
		if (!pm_note_has(m->said.id[i])) continue;
		snprintf(was[nd], sizeof was[nd], "%s", m->said.id[i]);
		done[nd] = was[nd];
		nd++;
	}
	if (nd) {
		movedfold_free(&m->fold);
		movedfold_init(&m->fold);
		if (!movedlist_load(file, m->card, card2_of(m), done, nd, &m->fold, &m->said)) {
			movedfold_free(&m->fold);
			return APPMOVES_NOTHING;
		}
	}
	if (!m->said.whole) {
		fprintf(stderr, "moves: the list of an app's moves is not whole (%d broken, %d of no form, %d past the most): "
		                "taken away, nothing of it is said\n", m->said.broken, m->said.form, m->said.over);
		return drop(m);
	}
	/* Nothing of it is left to say: runs said already, or moves that fold
	 * to none (there and back) */
	if (!m->said.runs || movedfold_end(&m->fold) <= 0) return drop(m);
	return APPMOVES_PROVE;
}

int appmoves_count(const struct appmoves *m) { return m->fold.n; }

enum appmoves_next appmoves_prove(struct appmoves *m)
{
	const char *id[MOVEDLIST_RUNS];
	pm_pair *pair;
	pm_part *part;
	int n, i, at, len, np = 0, r;

	movedlist_prove(&m->fold, m->card, card2_of(m));
	if ((n = m->fold.n) <= 0) return drop(m);
	pair = calloc((size_t)n, sizeof *pair);
	part = calloc((size_t)n, sizeof *part);
	if (!pair || !part) {
		/* No memory: the list stays, and the next start begins again */
		free(pair);
		free(part);
		movedfold_free(&m->fold);
		return APPMOVES_NOTHING;
	}
	for (i = 0; i < n; i++) pair[i] = (pm_pair){ m->fold.p[i].from, m->fold.p[i].to };
	for (at = 0; at < n && (len = movedfold_part(&m->fold, at)) > 0; at += len) part[np++] = (pm_part){ pair + at, len };
	for (i = 0; i < m->said.runs; i++) id[i] = m->said.id[i];
	/* The note first, with the whole go and the ids; then the list goes
	 * (noted); no listener is told by this */
	r = pm_moved_parts(part, np, id, m->said.runs, noted, m);
	free(pair);
	free(part);
	if (r == -1) {
		fprintf(stderr, "moves: the system does not take the go of an app's moves (%d pairs): nothing of it is said\n", n);
		return drop(m);
	}
	movedfold_free(&m->fold);
	if (r < 0) {
		/* Neither a note nor the list gone: said now, the go would be said
		 * again at the next start. The list stays for that start. */
		fprintf(stderr, "moves: an app's moves wait for the next start: no note could be written and the list could not be taken away\n");
		return APPMOVES_NOTHING;
	}
	return pm_owed() > 0 ? APPMOVES_SAY : APPMOVES_NOTHING;
}

enum appmoves_next appmoves_say(void)
{
	const int left = pm_say_one();

	if (left > 0) return APPMOVES_SAY;
	/* All said: what the note keeps besides is finished as at a start.
	 * Under 0, a listener cannot write now: a call more changes nothing,
	 * and the next start goes on. */
	if (left == 0) pm_recover();
	return APPMOVES_NOTHING;
}

void appmoves_all(const char *card, const char *card2)
{
	struct appmoves m;
	enum appmoves_next next = appmoves_begin(&m, card, card2);

	if (next == APPMOVES_PROVE) next = appmoves_prove(&m);
	while (next == APPMOVES_SAY) next = appmoves_say();
}
