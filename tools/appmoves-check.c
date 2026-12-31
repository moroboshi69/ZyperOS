/* SPDX-License-Identifier: GPL-3.0-only */
/* The launcher's work with the list of an app's moves (src/appmoves.h), on
 * a card made here, with the real fold, proof and system's call under it
 * and one listener that writes down what it hears. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/appmoves.h"
#include "../src/pathmove.h"

static int fails, checks;

#define CK(cond, ...) do { \
	checks++; \
	if (!(cond)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
	               fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } \
} while (0)

#define NOTE  ".userdata/shared/.zyperos/paths-moved"
#define ID1   "1700000000-ab12"
#define ID2   "1700000001-cd34"

static char CARD[900], SCRATCH[800];
static int cards;

/* ---- the one listener ---------------------------------------------------- */

static struct {
	int calls, n[16];
	char pairs[1 << 16];
	bool refuse;
} H;

static bool heard(const pm_pair *p, int n)
{
	const size_t cl = strlen(CARD);
	int i;

	if (H.refuse) return false;
	H.n[H.calls < 16 ? H.calls : 15] = n;
	H.calls++;
	for (i = 0; i < n; i++) {
		const size_t at = strlen(H.pairs);

		snprintf(H.pairs + at, sizeof H.pairs - at, "%s>%s;", p[i].from + cl + 1, p[i].to + cl + 1);
	}
	return true;
}

static const pm_listener LISTENER = { .name = "the check's", .moved = heard };

/* ---- the card -------------------------------------------------------------- */

static void path_of(const char *rel, char *out, size_t n) { snprintf(out, n, "%s/%s", CARD, rel); }

static void file(const char *rel, const char *text)
{
	char path[2048], *slash;
	FILE *f;

	path_of(rel, path, sizeof path);
	for (slash = path + strlen(CARD) + 1; (slash = strchr(slash, '/')); slash++) {
		*slash = '\0';
		mkdir(path, 0755);
		*slash = '/';
	}
	if (!(f = fopen(path, "wb"))) { CK(0, "%s was not made", rel); return; }
	fputs(text, f);
	fclose(f);
}

static bool there(const char *rel)
{
	char path[2048];

	path_of(rel, path, sizeof path);
	return access(path, F_OK) == 0;
}

static bool mv(const char *from, const char *to)
{
	char a[2048], b[2048];

	path_of(from, a, sizeof a);
	path_of(to, b, sizeof b);
	return rename(a, b) == 0;
}

/* A new card, the system's call made ready on it, and nothing heard */
static void card_new(void)
{
	static char note[2048];
	char cmd[2048];

	snprintf(CARD, sizeof CARD, "%s/card%d", SCRATCH, cards++);
	snprintf(cmd, sizeof cmd, "mkdir -p '%s/.userdata/shared/.zyperos'", CARD);
	if (system(cmd) != 0) { fprintf(stderr, "no folder for the card\n"); exit(1); }
	path_of(NOTE, note, sizeof note);
	pm_root(NULL);
	pm_root(CARD);
	pm_note_at(note);
	memset(&H, 0, sizeof H);
}

/* ---- the list, written as an app's keeper writes it ------------------------ */

static void list_put(const char *bytes, size_t n)
{
	char path[2048];
	FILE *f;

	path_of(MOVEDLIST_FILE, path, sizeof path);
	if (!n || !(f = fopen(path, "ab"))) { CK(0, "a line of the list was not written"); return; }
	fwrite(bytes, 1, n, f);
	fclose(f);
}

static void run_head(const char *id)
{
	char b[MOVEDLIST_MARK];

	list_put(b, movedlist_head(b, sizeof b, id));
}

static void run_pair(bool dir, const char *from, const char *to)
{
	char a[2048], b[2048], line[MOVEDLIST_LINE];

	path_of(from, a, sizeof a);
	path_of(to, b, sizeof b);
	list_put(line, movedlist_line(line, sizeof line, dir, a, b));
}

static void run_end(const char *id, int lines)
{
	char b[MOVEDLIST_MARK];

	list_put(b, movedlist_end(b, sizeof b, id, lines));
}

static bool tries_are(char want)
{
	char path[2048], c = 0;
	FILE *f;

	path_of(APPMOVES_TRIES_FILE, path, sizeof path);
	if (!(f = fopen(path, "rb"))) return want == 0;
	if (fread(&c, 1, 1, f) != 1) c = 0;
	fclose(f);
	return c == want;
}

static bool no(void *ctx) { (void)ctx; return false; }

/* ---- the rows -------------------------------------------------------------- */

static void plain(void)
{
	struct appmoves m;

	/* No list: nothing to do, nothing heard, nothing made */
	card_new();
	CK(appmoves_begin(&m, CARD, NULL) == APPMOVES_NOTHING && !H.calls && !there(APPMOVES_TRIES_FILE) && !there(NOTE),
	   "with no list something was begun");

	/* One run with one move: the three steps, and what is true after each */
	card_new();
	file("Music/a.mp3", "a");
	file("Music/Old/.here", "");
	CK(mv("Music/a.mp3", "Music/Old/a.mp3"), "the check could not move the song");
	run_head(ID1);
	run_pair(false, "Music/a.mp3", "Music/Old/a.mp3");
	run_end(ID1, 1);
	CK(appmoves_begin(&m, CARD, "") == APPMOVES_PROVE && appmoves_count(&m) == 1, "a whole list of one move was not folded for its proof");
	CK(there(MOVEDLIST_FILE) && tries_are('1') && !there(NOTE) && !H.calls,
	   "after the reading: the list is there, its start is counted, no note, nobody told");
	CK(appmoves_prove(&m) == APPMOVES_SAY, "a proven go was not written down to be said");
	CK(!there(MOVEDLIST_FILE) && !there(APPMOVES_TRIES_FILE) && there(NOTE) && pm_owed() == 1 && !pm_note_has(ID1) && !H.calls,
	   "after the proof: the note has the go, the list and its count are gone, the id is out of the note, and nobody is told yet");
	CK(appmoves_say() == APPMOVES_NOTHING && H.calls == 1 && !strcmp(H.pairs, "Music/a.mp3>Music/Old/a.mp3;") && pm_owed() == 0 && !there(NOTE),
	   "the go was not said once, whole, with nothing written down after it (%s)", H.pairs);
	/* And the next start finds nothing */
	CK(appmoves_begin(&m, CARD, NULL) == APPMOVES_NOTHING && H.calls == 1, "a go was said again at the next start");
}

/* The power cut between the note and the list's going, with a swap, which
 * said twice is swapped back: the note has the go and the run's id, the
 * list is still there. The start takes the list away with no go, and the
 * note's go is said once. */
static void cut_after_the_note(void)
{
	char a[2048], b[2048];
	const char *id[1] = { ID2 };
	struct appmoves m;
	pm_pair go[2];
	pm_part part;

	card_new();
	file("Music/A/1.mp3", "a");
	file("Music/B/2.mp3", "b");
	CK(mv("Music/A", "Music/T") && mv("Music/B", "Music/A") && mv("Music/T", "Music/B"), "the check could not swap the folders");
	run_head(ID2);
	run_pair(true, "Music/A", "Music/T");
	run_pair(true, "Music/B", "Music/A");
	run_pair(true, "Music/T", "Music/B");
	run_end(ID2, 3);
	path_of("Music/A", a, sizeof a);
	path_of("Music/B", b, sizeof b);
	go[0] = (pm_pair){ a, b };
	go[1] = (pm_pair){ b, a };
	part = (pm_part){ go, 2 };
	CK(pm_moved_parts(&part, 1, id, 1, no, NULL) == 2 && pm_note_has(ID2) && there(MOVEDLIST_FILE) && !H.calls,
	   "the check could not make the state of the cut: the note with the go and the id, the list there");
	CK(appmoves_begin(&m, CARD, NULL) == APPMOVES_SAY && !there(MOVEDLIST_FILE) && !pm_note_has(ID2) && !H.calls,
	   "a list whose run the note has: it was not taken away with no go, or its id stayed, or it was said from the list");
	CK(appmoves_say() == APPMOVES_NOTHING && H.calls == 1 && !strcmp(H.pairs, "Music/A>Music/B;Music/B>Music/A;"),
	   "the note's go was not said once (%d times: %s)", H.calls, H.pairs);
	CK(appmoves_begin(&m, CARD, NULL) == APPMOVES_NOTHING && H.calls == 1, "the swap was said again");

	/* An id in the note with no list at all: taken out */
	card_new();
	file("Music/A/1.mp3", "a");
	file("Music/B/2.mp3", "b");
	CK(pm_moved_parts(&part, 0, id, 1, no, NULL) == 0 && pm_note_has(ID2), "the check could not leave an id in the note");
	CK(appmoves_begin(&m, CARD, NULL) == APPMOVES_NOTHING && !pm_note_has(ID2), "an id of a list that is gone stayed in the note");
}

static void never_said(void)
{
	struct appmoves m;
	int i;

	/* A run with no end (a power cut while the app ran): nothing is said */
	card_new();
	file("Music/Old/a.mp3", "a");
	run_head(ID1);
	run_pair(false, "Music/a.mp3", "Music/Old/a.mp3");
	CK(appmoves_begin(&m, CARD, NULL) == APPMOVES_NOTHING && !there(MOVEDLIST_FILE) && !there(APPMOVES_TRIES_FILE) && !there(NOTE) && !H.calls,
	   "a list that is not whole was not taken away with nothing said");

	/* A list that was begun and never finished, three times: given up */
	card_new();
	file("Music/Old/a.mp3", "a");
	run_head(ID1);
	run_pair(false, "Music/a.mp3", "Music/Old/a.mp3");
	run_end(ID1, 1);
	for (i = 0; i < APPMOVES_TRIES; i++) {
		CK(appmoves_begin(&m, CARD, NULL) == APPMOVES_PROVE && tries_are((char)('1' + i)), "start %d of one list was not counted", i + 1);
		movedfold_free(&m.fold);
	}
	CK(appmoves_begin(&m, CARD, NULL) == APPMOVES_NOTHING && !there(MOVEDLIST_FILE) && !there(APPMOVES_TRIES_FILE) && !there(NOTE) && !H.calls,
	   "a list begun %d times was read once more, or something of it was said", APPMOVES_TRIES);

	/* A pair that is not true (its first place is there, and the go did
	 * not fill it) is left out, and the one beside it is said */
	card_new();
	file("Music/kept.mp3", "k");
	file("Music/Copy/kept.mp3", "k");
	file("Music/Old/b.mp3", "b");
	run_head(ID1);
	run_pair(false, "Music/kept.mp3", "Music/Copy/kept.mp3");
	run_pair(false, "Music/b.mp3", "Music/Old/b.mp3");
	run_end(ID1, 2);
	CK(appmoves_begin(&m, CARD, NULL) == APPMOVES_PROVE && appmoves_count(&m) == 2 && appmoves_prove(&m) == APPMOVES_SAY &&
	   appmoves_say() == APPMOVES_NOTHING && H.calls == 1 && !strcmp(H.pairs, "Music/b.mp3>Music/Old/b.mp3;"),
	   "a pair that the card does not prove was said, or the true one beside it was not (%s)", H.pairs);
}

/* A go of many moves is said a part a call, so the caller says a part a frame */
static void parts(void)
{
	enum { MOVES = 150 };
	char from[64], to[64];
	struct appmoves m;
	int i, calls = 0;

	card_new();
	run_head(ID1);
	for (i = 0; i < MOVES; i++) {
		snprintf(from, sizeof from, "Music/In/%03d.mp3", i);
		snprintf(to, sizeof to, "Music/Out/%03d.mp3", i);
		file(to, "s");
		run_pair(false, from, to);
	}
	run_end(ID1, MOVES);
	CK(appmoves_begin(&m, CARD, NULL) == APPMOVES_PROVE && appmoves_count(&m) == MOVES && MOVES > APPMOVES_WAIT_ABOVE,
	   "a list of %d moves was not folded whole", MOVES);
	CK(appmoves_prove(&m) == APPMOVES_SAY && !H.calls && pm_owed() == 3, "%d moves were not written down as three parts (%d)", MOVES, pm_owed());
	while (calls < 16 && (calls++, appmoves_say() == APPMOVES_SAY)) { }
	CK(calls == 3 && H.calls == 3 && H.n[0] == MOVEDFOLD_PART && H.n[1] == MOVEDFOLD_PART && H.n[2] == MOVES - 2 * MOVEDFOLD_PART && pm_owed() == 0,
	   "the parts were not said one a call: %d calls, %d heard (%d, %d, %d)", calls, H.calls, H.n[0], H.n[1], H.n[2]);

	/* A listener that cannot write now: the caller stops, the go stays
	 * written down, and the next start says it */
	card_new();
	file("Music/Old/a.mp3", "a");
	run_head(ID2);
	run_pair(false, "Music/a.mp3", "Music/Old/a.mp3");
	run_end(ID2, 1);
	H.refuse = true;
	CK(appmoves_begin(&m, CARD, NULL) == APPMOVES_PROVE && appmoves_prove(&m) == APPMOVES_SAY && appmoves_say() == APPMOVES_NOTHING &&
	   !there(MOVEDLIST_FILE) && pm_owed() == 1 && !H.calls, "a listener that cannot write: the caller went on, or the go is not kept");
	H.refuse = false;
	CK(pm_recover() && H.calls == 1 && !strcmp(H.pairs, "Music/a.mp3>Music/Old/a.mp3;"), "the kept go was not said at the next start");

	/* All at once, for a caller that draws nothing */
	card_new();
	file("Music/Old/a.mp3", "a");
	run_head(ID1);
	run_pair(false, "Music/a.mp3", "Music/Old/a.mp3");
	run_end(ID1, 1);
	appmoves_all(CARD, NULL);
	CK(H.calls == 1 && !there(MOVEDLIST_FILE) && !there(NOTE), "all at once: the go was not said, or something was left");
}

int main(int argc, char **argv)
{
	char cmd[2048], *real;

	if (argc != 2) { fprintf(stderr, "usage: appmoves-check SCRATCH\n"); return 2; }
	snprintf(cmd, sizeof cmd, "rm -rf '%s' && mkdir -p '%s'", argv[1], argv[1]);
	/* Whole paths from /: a list's paths are, and a card's top is */
	if (system(cmd) != 0 || !(real = realpath(argv[1], NULL)) || snprintf(SCRATCH, sizeof SCRATCH, "%s", real) >= (int)sizeof SCRATCH) {
		fprintf(stderr, "no scratch folder\n");
		return 2;
	}
	free(real);
	pm_listen(&LISTENER);
	plain();
	cut_after_the_note();
	never_said();
	parts();
	if (fails) { fprintf(stderr, "check-appmoves: %d of %d failed\n", fails, checks); return 1; }
	printf("check-appmoves: %d rows: an app's moves are said once, whole, and never from a list that is not\n", checks);
	return 0;
}
