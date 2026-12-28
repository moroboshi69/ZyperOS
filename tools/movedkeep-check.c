/* "These files moved" at an app's keeper (src/movedkeep.h): the app's
 * records in, the list's lines out, on a scratch folder that stands for the
 * system card. The list is read back as the launcher reads it.
 */
#include "movedkeep.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails;
#define CK(ok, ...) do { if (ok) printf("  ok   "); else { printf("  FAIL "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)

/* A link the check makes: one that cannot be made is a fault of the check's
 * own card, said as one */
static void link_to(const char *to, const char *path)
{
	if (symlink(to, path) != 0) CK(false, "the check's own link %s: %s", path, strerror(errno));
}

static char TOP[PATH_MAX], C1[PATH_MAX + 16], C2[PATH_MAX + 16], LIST[PATH_MAX + 128];
static struct movedkeep K;
static struct movedfold F;
static struct movedlist_read R;

static bool rec(int what, uint32_t id, const char *a, const char *b)
{
	struct cardask ask;

	memset(&ask, 0, sizeof ask);
	ask.what = what;
	ask.id = id;
	snprintf(ask.a, sizeof ask.a, "%s", a);
	snprintf(ask.b, sizeof ask.b, "%s", b);
	return movedkeep_asked(&K, &ask);
}

/* A pair as the library writes it */
static void pair(uint32_t id, const char *from, const char *to, bool dir)
{
	rec(CARDASK_MOVED_FROM, id, "+", from);
	rec(CARDASK_MOVED, id, dir ? "d" : "f", to);
}

static void keeper(void)
{
	movedkeep_end(&K);
	movedkeep_init(&K);
	K.root[0] = C1;
	K.root[1] = C2;
}

/* The list as the launcher reads it: how many pairs the go has */
static int go(void)
{
	movedfold_free(&F);
	movedfold_init(&F);
	if (!movedlist_load(LIST, C1, C2, NULL, 0, &F, &R)) return -1;
	return movedfold_end(&F);
}

/* How many lines of kind `kind` the list's file has, and its last byte */
static int kinds(char kind)
{
	char line[MOVEDLIST_LINE];
	FILE *in = fopen(LIST, "r");
	int n = 0;

	if (!in) return -1;
	while (fgets(line, sizeof line, in)) n += strlen(line) > 10 && line[8] == ' ' && line[9] == kind && line[10] == '\t';
	fclose(in);
	return n;
}

static void folders(void)
{
	char p[PATH_MAX + 128];

	snprintf(p, sizeof p, "%s/.userdata", C1); mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/.userdata/shared", C1); mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/.userdata/shared/.zyperos", C1); mkdir(p, 0755);
}

int main(int argc, char **argv)
{
	char p[PATH_MAX + 128], from[PATH_MAX + 64], to[PATH_MAX + 128];
	int i;

	if (argc != 2 || mkdir(argv[1], 0755) != 0 || !realpath(argv[1], TOP)) {
		fprintf(stderr, "movedkeep-check: a scratch folder that is not there yet\n");
		return 2;
	}
	snprintf(C1, sizeof C1, "%s/card", TOP);
	snprintf(C2, sizeof C2, "%s/card2", TOP);
	snprintf(LIST, sizeof LIST, "%s/" MOVEDLIST_FILE, C1);
	mkdir(C1, 0755);
	mkdir(C2, 0755);
	movedkeep_init(&K);

	printf("a pair, from the app's two records to a line\n");
	keeper();
	CK(!rec(CARDASK_MAKE, 1, "Music", "") && !rec(CARDASK_SEND_PATH, 1, "+", "/media/Card/a") && !rec(CARDASK_SEND, 1, "1", ""),
	   "a record that is no move's is not dealt with here");
	CK(rec(CARDASK_MOVED_FROM, 5, "+", "/media/Card/Music/a.mp3") && rec(CARDASK_MOVED, 5, "f", "/media/Card/Music/b.mp3") &&
	   K.dropped == 1 && K.lines == 0 && go() == -1,
	   "with no folder for the list on the card: the two records are dealt with, the pair is dropped, there is no list, the app runs on");
	folders();
	keeper();
	pair(6, "/media/Card/Music/a.mp3", "/media/Card/Music/b.mp3", false);
	CK(K.lines == 1 && go() == 1 && !F.p[0].dir && !strcmp(F.p[0].from + strlen(C1), "/Music/a.mp3") &&
	   !strncmp(F.p[0].from, C1, strlen(C1)) && !strcmp(F.p[0].to + strlen(C1), "/Music/b.mp3"),
	   "a pair: one line, with the two real paths and the kind, as the launcher reads it");
	CK(!R.whole && R.runs == 1 && kinds('i') == 1 && kinds('e') == 0, "while the app runs its run has a head and no end: a list read now is not whole");
	pair(7, "/media/Card/Music/One", "/media/Card 2/Music/One", true);
	CK(K.lines == 2 && go() == 2 && F.p[1].dir && !strncmp(F.p[1].to, C2, strlen(C2)) && R.lines == 2 && R.broken == 0,
	   "a folder moved to the other card: its line after the first one, the last place on the second card's top");
	for (i = 0; i < 200; i++) {
		snprintf(from, sizeof from, "/media/Card/Music/in-%d", i);
		snprintf(to, sizeof to, "/media/Card/Music/out-%d", i);
		pair(1000 + (uint32_t)i, from, to, false);
	}
	CK(K.lines == 202 && K.syncs == 0, "200 more moves, far more than the app's pipe holds: each is written, and the keeper has not waited for the card once");
	movedkeep_end(&K);
	CK(K.syncs == 1, "the list is put on the card once, at the run's end");
	CK(go() == 202 && R.whole && R.runs == 1 && kinds('e') == 1 && !strcmp(R.id[0], K.id), "the app has ended: the run has its end, with its id and its count, and the list is whole");

	printf("a run, and the next\n");
	{
		char first[MOVEDLIST_ID];

		snprintf(first, sizeof first, "%s", K.id);
		keeper();
		pair(8, "/media/Card/Music/b.mp3", "/media/Card/Music/c.mp3", false);
		movedkeep_end(&K);
		CK(go() == 202 && R.whole && R.runs == 2 && !strcmp(R.id[0], first) && !strcmp(R.id[1], K.id) && strcmp(first, K.id) != 0 &&
		   kinds('i') == 2 && kinds('e') == 2 && !strcmp(F.p[0].to + strlen(C1), "/Music/c.mp3"),
		   "a later run writes behind the one the launcher did not read yet, with a head and an id of its own; the two fold as one history");
		keeper();
		pair(9, "/media/Card/Music/c.mp3", "/media/Card/Music/d.mp3", false);
		movedkeep_no_end(&K);
		movedkeep_end(&K);
		CK(go() == 202 && !R.whole && R.runs == 3 && kinds('e') == 2, "a keeper that ends while its app may still run writes no end: not whole");
		unlink(LIST);
	}

	printf("what is no pair, and what makes a list not whole\n");
	keeper();
	pair(12, "/media/Card/ZyperOS/zyperos.db", "/media/Card/Music/db", false);
	pair(13, "/media/Card/Music/db", "/media/Card/.userdata/shared/x", false);
	pair(14, "/media/Card/Music/a.bin", "/media/Card/Bios/a.bin", false);
	pair(15, "/etc/passwd", "/media/Card/Music/p", false);
	pair(16, "/media/Card/Music/a", "/media/Card/Music/a", false);
	CK(K.refused == 5 && K.lines == 0 && K.lost == 0 && go() == -1,
	   "a folder of the system's as the first place or the last, a place an app does not write, a place of no card, the same place: "
	   "no pair, and no list is begun: an app cannot have made such a move");
	pair(20, "/media/Card/Music/a", "/media/Card/Music/b", false);
	movedkeep_end(&K);
	CK(go() == 1 && R.whole, "a true pair after them: a whole list of one pair");
	unlink(LIST);
	keeper();
	pair(30, "/media/Card/Music/x", "/media/Card/Music/.trash/x", false);
	CK(K.lost == 1 && K.refused == 0 && K.lines == 0 && kinds('i') == 1 && kinds('n') == 1,
	   "a move into a hidden folder, which an app can make and no line can hold: the list is begun to say that it is not whole");
	pair(31, "/media/Card/Music/../Music/a", "/media/Card/Music/a2", false);
	rec(CARDASK_MOVED_FROM, 32, "+", "/media/Card/Music/a");
	rec(CARDASK_MOVED, 32, "x", "/media/Card/Music/b");
	rec(CARDASK_MOVED_FROM, 33, "+", "/media/Card/Music/a");
	rec(CARDASK_MOVED, 33, "dd", "/media/Card/Music/b");
	K.root[1] = NULL;
	pair(34, "/media/Card/Music/a", "/media/Card 2/Music/a", false);
	K.root[1] = C2;
	CK(K.lost == 5 && K.refused == 0 && K.lines == 0 && kinds('n') == 1,
	   "the same for a step back in a path, a kind that is neither a file nor a folder, a place on a second card that has just left: not whole, said once");
	movedkeep_end(&K);
	CK(go() == 0 && !R.whole, "and the run's end does not make it whole");
	unlink(LIST);
	keeper();
	pair(21, "/media/Card/Music/a", "/media/Card/Music/b", false);
	rec(CARDASK_MOVED, 22, "f", "/media/Card/Music/z.mp3");
	CK(K.lost == 1 && K.lines == 1 && kinds('n') == 1, "where it is, with no first place said before: a record was lost on the way, and the list says that it is not whole");
	rec(CARDASK_MOVED_FROM, 23, "+", "/media/Card/Music/y.mp3");
	rec(CARDASK_MOVED, 24, "f", "/media/Card/Music/z.mp3");
	rec(CARDASK_MOVED, 23, "f", "/media/Card/Music/z.mp3");
	CK(K.lost == 3 && K.lines == 1 && kinds('n') == 1,
	   "a first place of another number is no pair, and is used up by that; the list says not whole once a run");
	movedkeep_end(&K);
	CK(go() == 1 && !R.whole && kinds('e') == 1, "the run has its end and the list is not whole all the same");
	unlink(LIST);
	keeper();
	rec(CARDASK_MOVED_FROM, 40, "+", "/media/Card/Music/a");
	rec(CARDASK_MOVED_FROM, 41, "+", "/media/Card/Music/c");
	rec(CARDASK_MOVED, 41, "f", "/media/Card/Music/d");
	CK(K.lost == 1 && K.lines == 1 && kinds('n') == 1, "a first place, and another first place before its second record came: the first one's move is lost; the second pair is written");
	movedkeep_end(&K);
	unlink(LIST);
	keeper();
	pair(42, "/media/Card/Music/a", "/media/Card/Music/b", false);
	rec(CARDASK_MOVED_FROM, 43, "+", "/media/Card/Music/c");
	movedkeep_end(&K);
	CK(K.lost == 1 && go() == 1 && !R.whole && kinds('n') == 1 && kinds('e') == 1, "a first place whose second record never came before the run's end: a move is missing, not whole");
	unlink(LIST);
	keeper();
	rec(CARDASK_MOVED_FROM, 25, "!", "!");
	CK(K.lost == 1 && kinds('i') == 1 && kinds('n') == 1 && K.lines == 0, "the library's word that it could not say a move: a list is begun for it, and says not whole");
	pair(26, "/media/Card/Music/a", "/media/Card/Music/b", false);
	movedkeep_end(&K);
	CK(go() == 1 && !R.whole, "and a pair said after it does not make it whole");
	unlink(LIST);

	printf("the list's own place\n");
	{
		FILE *cut;

		keeper();
		pair(30, "/media/Card/Roms/GBA/a.gba", "/media/Card/Roms/GBA/Best/a.gba", false);
		movedkeep_no_end(&K);
		movedkeep_end(&K);
		if ((cut = fopen(LIST, "a"))) { fputs("0123abcd f\t/half/a/line", cut); fclose(cut); }
		keeper();
		pair(31, "/media/Card/Roms/GBA/b.gba", "/media/Card/Roms/GBA/Best/b.gba", false);
		movedkeep_end(&K);
		CK(go() == 2 && R.broken == 1 && R.lines == 2 && R.runs == 2 && !R.whole,
		   "a run behind half a line that a power cut left: a line break first, so its own head and lines are whole lines; the cut run makes the list not whole");
		unlink(LIST);
	}
	snprintf(p, sizeof p, "%s/elsewhere", TOP);
	link_to(p, LIST);
	keeper();
	pair(32, "/media/Card/Roms/GBA/a.gba", "/media/Card/Roms/GBA/b.gba", false);
	CK(K.lines == 0 && K.dropped == 1 && access(p, F_OK) != 0, "a link at the list's name: nothing is written through it, the pair is dropped");
	unlink(LIST);
	mkfifo(LIST, 0600);
	keeper();
	pair(33, "/media/Card/Roms/GBA/a.gba", "/media/Card/Roms/GBA/b.gba", false);
	CK(K.lines == 0 && K.dropped == 1 && K.fd < 0, "a pipe at the list's name: the keeper is not held by it, and writes nothing into it");
	unlink(LIST);
	snprintf(p, sizeof p, "%s/.userdata/shared/.zyperos", C1);
	rmdir(p);
	snprintf(from, sizeof from, "%s/other", TOP);
	mkdir(from, 0755);
	link_to(from, p);
	keeper();
	pair(34, "/media/Card/Roms/GBA/a.gba", "/media/Card/Roms/GBA/b.gba", false);
	snprintf(to, sizeof to, "%s/other/" MOVEDLIST_NAME, TOP);
	CK(K.lines == 0 && K.dropped == 1 && access(to, F_OK) != 0, "a link at a folder on the way: nothing is written in the folder it leads to");
	unlink(p);
	folders();
	pair(35, "/media/Card/Roms/GBA/c.gba", "/media/Card/Roms/GBA/d.gba", false);
	CK(K.lines == 0 && K.dropped == 2 && go() == -1,
	   "and the list is not asked for again in this run, also once its folder is a true one: a run's list has no hole at its start");
	keeper();
	pair(36, "/media/Card/Roms/GBA/c.gba", "/media/Card/Roms/GBA/d.gba", false);
	movedkeep_end(&K);
	CK(K.lines == 1 && go() == 1 && R.whole, "the next run writes its list");
	unlink(LIST);

	printf("the most\n");
	keeper();
	for (i = 0; i < MOVEDLIST_MOST + 3; i++) {
		snprintf(from, sizeof from, "/media/Card/In/%d", i);
		snprintf(to, sizeof to, "/media/Card/Out/%d", i);
		pair(100 + (uint32_t)i, from, to, false);
	}
	CK(K.lines == MOVEDLIST_MOST && K.dropped == 3 && K.refused == 0 && kinds('n') == 1,
	   "%d pairs of a run are written, the rest is dropped and each record is still dealt with; the list says not whole, once", MOVEDLIST_MOST);
	movedkeep_end(&K);
	CK(go() == MOVEDLIST_MOST && R.over == 0 && R.broken == 0 && !R.whole, "the list reads back, and nothing of it is to be said");
	unlink(LIST);
	if (truncate(LIST, 0) != 0) {
		FILE *big = fopen(LIST, "w");

		if (big) {
			fseek(big, (long)(MOVEDLIST_BYTES / 2), SEEK_SET);
			fputc('\n', big);
			fclose(big);
		}
	}
	keeper();
	pair(40, "/media/Card/Roms/GBA/a.gba", "/media/Card/Roms/GBA/b.gba", false);
	CK(K.lines == 0 && K.dropped == 1 && K.full && kinds('i') == 1 && kinds('n') == 1 && kinds('f') == 0,
	   "a list that is long already (a launcher never read it): this run writes no pair into it, only that it is not whole");
	movedkeep_end(&K);
	unlink(LIST);

	movedfold_free(&F);
	printf("movedkeep: %d failed\n", fails);
	return fails != 0;
}
