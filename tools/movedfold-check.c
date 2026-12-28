/* An app's moves, said one after the other, folded into the one go the
 * system says (src/movedfold.h): each case by the pairs that come out, in
 * their order, and the go in parts.
 */
#include "movedfold.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CK(ok, ...) do { if (ok) printf("  ok   "); else { printf("  FAIL "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)

static struct movedfold F;

/* Moves as "from>to" (a file) or "from>to/" (a folder), a space between
 * them, each path under /c: the go as "from>to" pairs with "|" between
 * groups and "," inside one */
static const char *go(const char *moves)
{
	static char out[4096];
	char from[256], to[256], one[600];
	const char *m = moves;
	int i, n;

	movedfold_free(&F);
	movedfold_init(&F);
	while (*m) {
		size_t a = strcspn(m, ">"), b = strcspn(m + a + 1, " ");
		const bool dir = b && m[a + b] == '/';

		snprintf(from, sizeof from, "/c/%.*s", (int)a, m);
		snprintf(to, sizeof to, "/c/%.*s", (int)(b - dir), m + a + 1);
		if (!movedfold_add(&F, from, to, dir)) return "NO";
		m += a + 1 + b;
		while (*m == ' ') m++;
	}
	n = movedfold_end(&F);
	out[0] = '\0';
	for (i = 0; i < n; i++) {
		snprintf(one, sizeof one, "%s%s>%s", !i ? "" : F.p[i].group == F.p[i - 1].group ? "," : "|", F.p[i].from + 3, F.p[i].to + 3);
		strncat(out, one, sizeof out - strlen(out) - 1);
	}
	return out;
}

static bool is(const char *moves, const char *want)
{
	const char *got = go(moves);

	if (!strcmp(got, want)) return true;
	printf("       moves: %s\n       want:  %s\n       got:   %s\n", moves, want, got);
	return false;
}

int main(void)
{
	char from[64], to[64];
	int i, n;

	printf("one thing, moved more than once\n");
	CK(is("a>b", "a>b"), "one move is one pair");
	CK(is("a>b b>c", "a>c") && is("a>b b>c c>d d>e", "a>e"), "a chain is its first place and its last");
	CK(is("a>b b>a", "") && is("a>b b>c c>a", ""), "there and back is nothing");
	CK(is("a>b x>y y>x c>d", "a>b|c>d"), "also between two true moves: the go has the two, and no pair whose two places are the same");
	CK(is("a>t b>a t>b", "a>b,b>a"), "a swap by a third name is two pairs of one group, and the third name is in none");
	CK(is("a>b x>y", "a>b|x>y") && is("x>y a>b", "x>y|a>b"), "two things that have nothing in common: two groups, in the order said");
	CK(is("Doolittle>d1/ Doolittle 2>d2/", "Doolittle>d1|Doolittle 2>d2"), "names are whole: \"Doolittle 2\" is not in \"Doolittle\"");

	printf("a folder and what is in it\n");
	CK(is("A>B/ B/x>C/x", "A/x>C/x,A>B"), "a folder moved, then a file moved out of it: the file by where it was at the start, before the folder");
	CK(is("A/x>Q A>B/", "A/x>Q,A>B"), "a file moved out, then its folder moved: the same go");
	CK(is("Z>A/z A>B/", "Z>B/z,A>B"), "a file moved into a folder, then the folder moved: the file's last place is in the new folder");
	CK(is("A/x>A/y A>B/", "A/x>B/y,A>B"), "a file renamed in its folder, then the folder moved");
	CK(is("A>B/ B>C/ C/x>C/y", "A/x>C/y,A>C"), "a folder moved twice and a file renamed in it then");
	CK(is("A>B/ B/x>B/y B/y>B/x", "A>B"), "a file in a moved folder, renamed and renamed back: the folder's pair alone");
	CK(is("A>B/ B/x>A/x", "A/x>A/x,A>B"), "a folder moved, and a file of it moved back to where it was: the file's pair stays, its two places the same, before the folder's");
	CK(is("d>a/ a>c/ b>d/ c/c>d/c", "d/c>d/c,b>d,d>c") || is("d>a/ a>c/ b>d/ c/c>d/c", "d/c>d/c,d>c,b>d"),
	   "a folder moved twice, another put at its place, and a thing of the first brought home into it: a shield for the thing");
	CK(is("A>B/ B/s>A/s/ A/s/f>A/s/g", "A/s/f>A/s/g,A/s>A/s,A>B"), "a folder brought home with a file renamed in it: the shield for the folder, the file's own pair before it");
	CK(is("A>B/ B/s>A/s/ B/s2>A/s/in/", "A/s2>A/s/in,A/s>A/s,A>B"), "what a shield holds needs no shield of its own, and a thing moved into it has its pair");
	CK(is("A>B/ B/x>A/x A/x>B/x", "A>B"), "brought home and taken back to the folder's new place: the folder's pair alone again");
	CK(is("A>B/ B/sub>B/sub2/ B/sub2/f>R", "A/sub/f>R,A/sub>B/sub2,A>B"),
	   "a folder in a folder in a folder: the deepest first place first");
	CK(is("A/sub>S/ A>B/ S/f>R", "A/sub/f>R,A/sub>S,A>B"),
	   "a folder moved out of a folder, that one moved, then a file out of the first: the file's first place is in the two");
	CK(is("Doolittle/x>q Doolittle 2>d2/ Doolittle>d1/", "Doolittle/x>q,Doolittle>d1|Doolittle 2>d2"),
	   "a folder and a file moved out of it are one group, also with a folder between them whose name begins the same");
	CK(is("A/x>T A>B/ T>B/x", "A>B"), "a file moved out, its folder moved, the file put back in it: the folder's pair says it all");

	printf("a thing that came during the run\n");
	CK(is("A>B new>A", "new>A,A>B"), "a thing moved to a place that another left: its own pair, as it was there at the start too, in one group with the other's");
	CK(is("A>B A>C", "A>B"), "a second thing moved away from a place the first left: it came during the run, no pair");
	CK(is("A>B/ A/x>D", "A>B"), "the same for a file at a place inside a folder that moved away");
	CK(is("A>B A>C C>D D>E", "A>B"), "and it has none however often it moves then");
	CK(is("A/x>Q A>B/ B/x>R", "A/x>Q,A>B"),
	   "a file moved out of a folder, another made at its place, the folder moved, the other one moved out: the first one's pair alone");
	CK(is("A>B/ A>C/ C/x>D", "A>B"), "a folder that came during the run, and a file moved out of it: no pair for either");
	CK(is("A>B A>C C>A", "A>B"), "what came during the run and went back to that place is nothing");

	printf("nothing is written over\n");
	CK(is("a>b c>b", "c>b"), "a file moved, then another moved over it: the first is gone and has no pair");
	CK(is("X>B/ A>B/", "A>B"), "the same for a folder that another took the place of");
	CK(is("a>b c>b b>d", "c>d"), "and what is moved on from that place is the second one");
	CK(is("Z>B/z A>B/", "Z>B/z,A>B"), "a folder said moved onto one that has files: what was moved in before keeps its pair");

	printf("what is no move\n");
	movedfold_free(&F);
	movedfold_init(&F);
	CK(movedfold_add(&F, "/c/a", "/c/a", false) && movedfold_add(&F, "c/a", "/c/b", false) && movedfold_add(&F, "/c/a", "c/b", false) &&
	   movedfold_add(&F, "/c/a/", "/c/b", false) && movedfold_add(&F, "/c/a", "/c/b/", false) && movedfold_add(&F, "/c/a", "/c/a/in", false) &&
	   movedfold_add(&F, "/c/a/in", "/c/a", false) && movedfold_add(&F, "/", "/c/b", false) && movedfold_add(&F, NULL, "/c/b", false) &&
	   movedfold_add(&F, "/c//a", "/c/b", false) && movedfold_add(&F, "", "", false) && F.skipped == 11 && F.said == 0 && movedfold_end(&F) == 0,
	   "the same place, a path that is not whole or ends in a slash, a place inside itself: left out and counted, the list goes on");
	CK(movedfold_add(&F, "/c/a", "/c/b", false) && movedfold_end(&F) == 1, "and the move after them is taken");

	printf("the most\n");
	movedfold_free(&F);
	movedfold_init(&F);
	for (i = 0, n = 0; i < MOVEDFOLD_MAX; i++) {
		snprintf(from, sizeof from, "/c/in/%d", i);
		snprintf(to, sizeof to, "/c/out/%d", i);
		n += movedfold_add(&F, from, to, false);
	}
	CK(n == MOVEDFOLD_MAX && !movedfold_add(&F, "/c/one", "/c/more", false), "%d moves are taken, one more is not: the list is no use then", MOVEDFOLD_MAX);
	CK(movedfold_end(&F) == MOVEDFOLD_MAX, "and the %d are %d pairs", MOVEDFOLD_MAX, MOVEDFOLD_MAX);
	{
		int at = 0, parts = 0, most = 0, least = MOVEDFOLD_MAX, got;

		while ((got = movedfold_part(&F, at)) > 0) {
			at += got;
			parts++;
			if (got > most) most = got;
			if (got < least) least = got;
		}
		CK(at == MOVEDFOLD_MAX && parts == MOVEDFOLD_MAX / MOVEDFOLD_PART && most == MOVEDFOLD_PART && least == MOVEDFOLD_PART,
		   "pairs with nothing in common go in parts of %d, none left over", MOVEDFOLD_PART);
	}

	printf("the go in parts\n");
	movedfold_free(&F);
	movedfold_init(&F);
	for (i = 0; i < MOVEDFOLD_PART - 1; i++) {
		snprintf(from, sizeof from, "/c/in/%d", i);
		snprintf(to, sizeof to, "/c/out/%d", i);
		movedfold_add(&F, from, to, false);
	}
	movedfold_add(&F, "/c/a", "/c/t", false);
	movedfold_add(&F, "/c/b", "/c/a", false);
	movedfold_add(&F, "/c/t", "/c/b", false);
	movedfold_add(&F, "/c/last", "/c/one", false);
	n = movedfold_end(&F);
	CK(n == MOVEDFOLD_PART + 2 && movedfold_part(&F, 0) == MOVEDFOLD_PART - 1 && movedfold_part(&F, MOVEDFOLD_PART - 1) == 3 &&
	   movedfold_part(&F, MOVEDFOLD_PART + 2) == 0,
	   "a swap that would lie across the end of a part: the part ends before it, and the swap is whole in the next one");
	movedfold_free(&F);
	movedfold_init(&F);
	movedfold_add(&F, "/c/Music", "/c/Songs", false);
	for (i = 0; i < 100; i++) {
		snprintf(from, sizeof from, "/c/Songs/%d.mp3", i);
		snprintf(to, sizeof to, "/c/Other/%d.mp3", i);
		movedfold_add(&F, from, to, false);
	}
	movedfold_add(&F, "/c/x", "/c/y", false);
	n = movedfold_end(&F);
	CK(n == 102 && movedfold_part(&F, 0) == 101 && !strcmp(F.p[100].from, "/c/Music") && !strncmp(F.p[0].from, "/c/Music/", 9) &&
	   movedfold_part(&F, 101) == 1 && !strcmp(F.p[101].from, "/c/x"),
	   "a folder moved and 100 files moved out of it: one part of 101, larger than a part, the folder's pair last; then the rest");
	movedfold_drop(&F, 100);
	CK(F.n == 101 && movedfold_part(&F, 0) == 100 && !strcmp(F.p[100].from, "/c/x") && movedfold_part(&F, 100) == 1,
	   "a pair that is not said (its last place is not there): the others keep their order and their parts");
	movedfold_drop(&F, 500);
	movedfold_drop(&F, -1);
	CK(F.n == 101, "and a number that is no pair's changes nothing");
	printf("a first place that has something again\n");
	go("a>t b>a t>b x>y");
	CK(F.n == 3 && movedfold_filled(&F, 0) && movedfold_filled(&F, 1) && !movedfold_filled(&F, 2),
	   "in a swap each first place was filled by the go itself; a plain pair's was not");
	go("A/x>Q B>A/");
	CK(F.n == 2 && !strcmp(F.p[0].from, "/c/A/x") && movedfold_filled(&F, 0), "a file moved out, and a folder with a file of that name moved to its folder's place: filled");
	go("A>B/ n>A/n");
	CK(F.n == 2 && !strcmp(F.p[0].from, "/c/A") && movedfold_filled(&F, 0), "a folder moved, and a thing moved into a new folder at its place: filled");
	go("A>B/ B/x>C/x B>D/ y>z");
	CK(F.n == 3 && !strcmp(F.p[0].from, "/c/A/x") && !F.p[0].dir && !strcmp(F.p[1].to, "/c/D") && F.p[1].dir && !F.p[2].dir,
	   "the kind a thing's first move said stays with its pair through its other moves");
	go("A>T/ T>A/in/");
	CK(F.n == 1 && !strcmp(F.p[0].from, "/c/A") && !strcmp(F.p[0].to, "/c/A/in") && movedfold_filled(&F, 0),
	   "a folder moved into a new folder of its own old name: one pair, and its first place is filled by itself");
	go("Doolittle>d1/ x>Doolittle-2");
	CK(F.n == 2 && !movedfold_filled(&F, 0) && !movedfold_filled(&F, 1) && !movedfold_filled(&F, 2) && !movedfold_filled(&F, -1),
	   "a last place whose name only begins the same fills nothing; nor does a number that is no pair's");
	go("A/x>Q A>B/ y>z");
	CK(F.n == 3 && movedfold_carries(&F, 1, 0) && !movedfold_carries(&F, 0, 1) && !movedfold_carries(&F, 2, 0) && !movedfold_carries(&F, 0, 0) &&
	   !movedfold_carries(&F, 7, 0), "a folder's pair would carry a file of it that has its own pair; not the other way, not itself, not a pair elsewhere");
	CK(movedfold_shield(&F, 0) && !strcmp(F.p[0].from, "/c/A/x") && !strcmp(F.p[0].to, "/c/A/x") && !strcmp(F.p[1].to, "/c/B") && !movedfold_shield(&F, 9),
	   "a pair made a shield: its last place is its first, and it stands where it stood");
	movedfold_free(&F);
	movedfold_init(&F);
	CK(movedfold_end(&F) == 0 && movedfold_part(&F, 0) == 0, "no move at all: no pair, no part");

	movedfold_free(&F);
	printf("movedfold: %d failed\n", fails);
	return fails != 0;
}
