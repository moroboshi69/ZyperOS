/* The list between an app's "these files moved" and the system's one go
 * (src/movedlist.h): the form of a pair, a line and its sum, the list read
 * back after a cut, and the proof of a folded go, on files and folders made
 * in a scratch place that stands for the two cards.
 */
#include "movedlist.h"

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

static char TOP[PATH_MAX], C1[PATH_MAX + 16], C2[PATH_MAX + 16];

static const char *at(const char *root, const char *rel)
{
	static char p[8][PATH_MAX + 600];
	static int i;

	i = (i + 1) % 8;
	snprintf(p[i], sizeof p[i], "%s/%s", root, rel);
	return p[i];
}

static void dir_at(const char *root, const char *rel) { mkdir(at(root, rel), 0755); }
static void file_at(const char *root, const char *rel)
{
	FILE *f = fopen(at(root, rel), "w");

	if (f) { fputs("x", f); fclose(f); }
}
static void gone_at(const char *root, const char *rel) { if (unlink(at(root, rel)) != 0) rmdir(at(root, rel)); }

static struct movedfold F;
static void begin(void) { movedfold_free(&F); movedfold_init(&F); }
/* A move of the history, by its paths under card 1 */
static void said(const char *from, const char *to, bool dir) { movedfold_add(&F, at(C1, from), at(C1, to), dir); }
static int proved(void) { movedfold_end(&F); return movedlist_prove(&F, C1, C2); }
static bool pair_is(int i, const char *from, const char *to)
{
	return i < F.n && !strcmp(F.p[i].from, at(C1, from)) && !strcmp(F.p[i].to, at(C1, to));
}

int main(int argc, char **argv)
{
	static char line[MOVEDLIST_LINE], copy[MOVEDLIST_LINE], from[MOVEDLIST_PATH], to[MOVEDLIST_PATH], list[PATH_MAX + 64], big[MOVEDLIST_PATH + 8];
	static char long_from[PATH_MAX + 64], long_to[PATH_MAX + 64];
	struct movedlist_read r;
	const char *f, *t, *rel;
	size_t len;
	bool dir;
	FILE *out;
	int card, i;

	if (argc != 2 || mkdir(argv[1], 0755) != 0 || !realpath(argv[1], TOP)) {
		fprintf(stderr, "movedlist-check: a scratch folder that is not there yet\n");
		return 2;
	}
	snprintf(C1, sizeof C1, "%s/card", TOP);
	snprintf(C2, sizeof C2, "%s/card2", TOP);
	mkdir(C1, 0755);
	mkdir(C2, 0755);

	printf("a pair by its form, and its real paths\n");
	CK(MOVEDLIST_PAIR == movedlist_real("/media/Card/Music/a.mp3", "/media/Card/Music/Old/a.mp3", C1, C2, from, to) &&
	   !strcmp(from, at(C1, "Music/a.mp3")) && !strcmp(to, at(C1, "Music/Old/a.mp3")), "two places of the card as the app has them: their real paths");
	CK(MOVEDLIST_PAIR == movedlist_real("/media/Card/Roms/GBA/a.gba", "/media/Card 2/Roms/GBA/a.gba", C1, C2, from, to) && !strcmp(to, at(C2, "Roms/GBA/a.gba")),
	   "a move from one card to the other: each path on its own card");
	CK(MOVEDLIST_UNHEARD == movedlist_real("/media/Card/a", "/media/Card 2/a", C1, NULL, from, to),
	   "a place of a card that is not in: a move an app can have made, and no pair for it");
	CK(MOVEDLIST_CANNOT == movedlist_real("/media/Card/ZyperOS/a", "/media/Card/Music/a", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Music/a", "/media/Card/.userdata/a", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Music/a", "/media/Card/Apps/x/a", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Save States/a", "/media/Card/Music/a", C1, C2, from, to),
	   "a folder of the system's at a card's top, as the first place or the last: no pair");
	CK(MOVEDLIST_CANNOT == movedlist_real("/tmp/a", "/media/Card/Music/a", C1, C2, from, to) && MOVEDLIST_CANNOT == movedlist_real("/media/Card", "/media/Card/Music", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("Music/a", "/media/Card/Music/b", C1, C2, from, to) && MOVEDLIST_CANNOT == movedlist_real(NULL, "/media/Card/Music/b", C1, C2, from, to),
	   "a place that is no card's, a card's own top, a path that is not whole: no pair, and no move an app can have made");
	CK(MOVEDLIST_UNHEARD == movedlist_real("/media/Card/Music/a", "/media/Card/Music/.trash/a", C1, C2, from, to) &&
	   MOVEDLIST_UNHEARD == movedlist_real("/media/Card/Music/.trash/a", "/media/Card/Music/a", C1, C2, from, to) &&
	   MOVEDLIST_UNHEARD == movedlist_real("/media/Card/Music/../Music/a", "/media/Card/Music/b", C1, C2, from, to) &&
	   MOVEDLIST_UNHEARD == movedlist_real("/media/Card/Music/a.", "/media/Card/Music/b", C1, C2, from, to),
	   "a hidden name on the way, a step back, a name the system does not take: a move an app CAN have made, and no pair for it");
	CK(MOVEDLIST_CANNOT == movedlist_real("/media/Card/Music/.trash/a", "/media/Card/ZyperOS/a", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Bios/a", "/media/Card 2/Music/a", C1, NULL, from, to),
	   "where one of the two places is one an app does not write, that decides: the move never was");
	CK(MOVEDLIST_CANNOT == movedlist_real("/media/Card/Emulators/a.so", "/media/Card/Music/a.so", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Music/a.bin", "/media/Card/Bios/a.bin", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Music/run.sh", "/media/Card/Ports/run.sh", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Music/a.jar", "/media/Card 2/J2ME/a.jar", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Music/run.sh", "/media/Card/Roms/Ports/run.sh", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Roms/ports/run.sh", "/media/Card/Music/run.sh", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Music/g", "/media/Card/roms/OPENBOR/g", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Music/m", "/media/Card/Saves/OpenBOR/m", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Roms/SNES", "/media/Card/Roms/Super", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Roms/a.gba", "/media/Card/Roms/GBA/a.gba", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Roms/GBA/a.gba", "/media/Card/Roms/a.gba", C1, C2, from, to),
	   "a place an app reads and cannot write, in any capitals: a folder the system runs programs from at the top, "
	   "a games root's ports and program folders, what stands right in a games root, the folder such a system loads from in Saves: no pair");
	CK(MOVEDLIST_PAIR == movedlist_real("/media/Card/Roms/GBA/a.gba", "/media/Card/Roms/GBA/Best/a.gba", C1, C2, from, to) &&
	   MOVEDLIST_PAIR == movedlist_real("/media/Card/Saves/GBA/a.sav", "/media/Card/Saves/Old/a.sav", C1, C2, from, to) &&
	   MOVEDLIST_PAIR == movedlist_real("/media/Card/My Stuff", "/media/Card/My Things", C1, C2, from, to) &&
	   MOVEDLIST_PAIR == movedlist_real("/media/Card/notes.txt", "/media/Card/My Things/notes.txt", C1, C2, from, to),
	   "a game in a games root, a save in another folder of Saves, a folder and a file of the player's own at the top: pairs");
	CK(MOVEDLIST_CANNOT == movedlist_real("/media/Card/Roms", "/media/Card/Roms-old", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/My Stuff", "/media/Card/roms", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/Saves", "/media/Card/My Saves", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/music", "/media/Card/My Stuff/music", C1, C2, from, to) &&
	   MOVEDLIST_CANNOT == movedlist_real("/media/Card/System Volume Information", "/media/Card/x", C1, C2, from, to) &&
	   !movedlist_form(at(C1, "Roms"), C1, C2, NULL, NULL) && !movedlist_form(at(C1, "Saves"), C1, C2, NULL, NULL),
	   "a name at a card's top that is not free, as the old place or the new: a games root, a folder the system made for the "
	   "player's files, a computer's own: no pair, the system renames none of them for an app and they hold the kept folders");
	CK(!movedlist_form(at(C1, "Bios/a.bin"), C1, C2, NULL, NULL) && !movedlist_form(at(C1, "Roms/Ports/x"), C1, C2, NULL, NULL) &&
	   !movedlist_form(at(C2, "OpenBOR/x"), C1, C2, NULL, NULL) && !movedlist_form(at(C1, "Saves/openbor/x"), C1, C2, NULL, NULL) &&
	   movedlist_form(at(C1, "Roms/GBA/x"), C1, C2, NULL, NULL), "and a real path in such a place has no form, for the list read back and for the proof");
	CK(movedlist_form(at(C1, "Music/a.mp3"), C1, C2, &card, &rel) && card == 1 && !strcmp(rel, "Music/a.mp3") &&
	   movedlist_form(at(C2, "Roms/GBA/x"), C1, C2, &card, &rel) && card == 2 && !strcmp(rel, "Roms/GBA/x"),
	   "a real path's form: its card and its path under the top; \"card2\" is not in \"card\"");
	CK(!movedlist_form(C1, C1, C2, NULL, NULL) && !movedlist_form(at(C1, ""), C1, C2, NULL, NULL) && !movedlist_form("/etc/passwd", C1, C2, NULL, NULL) &&
	   !movedlist_form(at(C1, "ZyperOS/zyperos.db"), C1, C2, NULL, NULL) && !movedlist_form(at(C1, ".userdata/shared/x"), C1, C2, NULL, NULL) &&
	   !movedlist_form(at(C1, "Music/../../x"), C1, C2, NULL, NULL) && !movedlist_form(at(C2, "a"), C1, NULL, NULL, NULL) &&
	   !movedlist_form(NULL, C1, C2, NULL, NULL),
	   "no form: a top itself, a path elsewhere, a folder of the system's, a step back, a card that is not in");

	printf("a line\n");
	len = movedlist_line(line, sizeof line, false, "/c/Music/a b.mp3", "/c/Music/Old/a b.mp3");
	CK(len > 20 && line[len - 1] == '\n' && line[8] == ' ' && line[9] == 'f' && strlen(line) == len, "a pair's line: eight digits, the kind, the two paths, a line break");
	line[len - 1] = '\0';
	snprintf(copy, sizeof copy, "%s", line);
	CK(movedlist_line_read(copy, &dir, &f, &t) && !dir && !strcmp(f, "/c/Music/a b.mp3") && !strcmp(t, "/c/Music/Old/a b.mp3"), "read back whole, spaces and all");
	len = movedlist_line(copy, sizeof copy, true, "/c/A", "/c/B");
	copy[len - 1] = '\0';
	CK(movedlist_line_read(copy, &dir, &f, &t) && dir && !strcmp(f, "/c/A") && !strcmp(t, "/c/B"), "a folder's line says a folder");
	for (i = 0, card = 0; line[i]; i++) {
		snprintf(copy, sizeof copy, "%s", line);
		copy[i] = copy[i] == 'x' ? 'y' : 'x';
		card += movedlist_line_read(copy, &dir, &f, &t);
	}
	CK(card == 0, "one byte changed, at any place of the line: not whole");
	for (i = 1, card = 0; line[i]; i++) {
		snprintf(copy, sizeof copy, "%.*s", i, line);
		card += movedlist_line_read(copy, &dir, &f, &t);
	}
	CK(card == 0, "cut short, at any place: not whole");
	memset(big, 'a', sizeof big - 1);
	big[0] = '/';
	big[sizeof big - 1] = '\0';
	CK(!movedlist_line(copy, sizeof copy, false, "/c/a\tb", "/c/x") && !movedlist_line(copy, sizeof copy, false, "/c/a", "/c/x\ny") &&
	   !movedlist_line(copy, sizeof copy, false, "/c/a\x01", "/c/x") && !movedlist_line(copy, sizeof copy, false, "c/a", "/c/x") &&
	   !movedlist_line(copy, sizeof copy, false, big, "/c/x") && !movedlist_line(copy, sizeof copy, false, NULL, "/c/x") &&
	   !movedlist_line(copy, 12, false, "/c/a", "/c/x"),
	   "no line for a path with a tab, a line break or another byte under a space, one that is not whole, one too long");

	printf("a run's head, its end, and not whole\n");
	{
		char id1[MOVEDLIST_ID], id2[MOVEDLIST_ID], mark[MOVEDLIST_MARK];
		size_t hl;

		movedlist_id_new(id1);
		movedlist_id_new(id2);
		CK(strlen(id1) > 12 && strchr(id1, '-') && strcmp(id1, id2) != 0, "a new id is the time and a random number, another each time");
		CK((hl = movedlist_head(mark, sizeof mark, id1)) > 20 && mark[hl - 1] == '\n' && mark[9] == 'i' && strstr(mark, id1) &&
		   (hl = movedlist_end(mark, sizeof mark, id1, 12)) > 20 && mark[9] == 'e' && strstr(mark, "\t12\n") &&
		   (hl = movedlist_not_whole(mark, sizeof mark, id1)) > 20 && mark[9] == 'n', "the three lines of a run that are no pair: its head, its end with its count, not whole");
		CK(!movedlist_head(mark, sizeof mark, "") && !movedlist_head(mark, sizeof mark, "A1") && !movedlist_head(mark, sizeof mark, "1 2") &&
		   !movedlist_head(mark, sizeof mark, "1\t2") && !movedlist_head(mark, sizeof mark, "0123456789012345678901234567890123456789") &&
		   !movedlist_head(mark, sizeof mark, NULL) && !movedlist_end(mark, sizeof mark, "A1", 1) && !movedlist_end(mark, sizeof mark, id1, -1) &&
		   !movedlist_not_whole(mark, sizeof mark, "1 2") && !movedlist_head(mark, 20, id1),
		   "what is no id has none of them: empty, a capital, a space, a tab, too long; nor a count under 0, nor too little room");
	}

	printf("the list read back\n");
	{
		/* A list written by hand: `text` is its parts, a space between:
		 * "i1" a head with id 1, "e1:2" an end with id 1 and count 2, "n1"
		 * not whole, "a>b" a pair under card 1, "X" a line that is none,
		 * "C" what a cut leaves of a line (no line break; last) */
		#define ID1 "100-aa"
		#define ID2 "200-bb"
		#define ID3 "300-cc"
		static const char *const ids[] = { "", ID1, ID2, ID3 };
		#define LISTED(text) do { \
			const char *m_ = (text); \
			out = fopen(list, "w"); \
			while (*m_) { \
				size_t w_ = strcspn(m_, " "); \
				char word_[128]; \
				snprintf(word_, sizeof word_, "%.*s", (int)w_, m_); \
				if (word_[0] == 'i' && word_[1] >= '1' && word_[1] <= '3' && !word_[2]) movedlist_head(line, sizeof line, ids[word_[1] - '0']); \
				else if (word_[0] == 'e' && word_[2] == ':') movedlist_end(line, sizeof line, ids[word_[1] - '0'], atoi(word_ + 3)); \
				else if (word_[0] == 'n' && word_[1] >= '1' && word_[1] <= '3' && !word_[2]) movedlist_not_whole(line, sizeof line, ids[word_[1] - '0']); \
				else if (!strcmp(word_, "X")) snprintf(line, sizeof line, "no line at all\n"); \
				else if (!strcmp(word_, "C")) { movedlist_line(line, sizeof line, false, at(C1, "Music/y"), at(C1, "Music/z")); line[strlen(line) - 9] = '\0'; } \
				else { \
					char *gt_ = strchr(word_, '>'); \
					*gt_ = '\0'; \
					movedlist_line(line, sizeof line, false, word_[0] == '/' ? word_ : at(C1, word_), at(C1, gt_ + 1)); \
				} \
				fputs(line, out); \
				m_ += w_; \
				while (*m_ == ' ') m_++; \
			} \
			fclose(out); \
			begin(); \
		} while (0)
		const char *done[2] = { ID1, ID3 };

		snprintf(list, sizeof list, "%s/list", TOP);
		begin();
		CK(!movedlist_load(list, C1, C2, NULL, 0, &F, &r), "no file: no list");
		LISTED("i1 Music/a>Music/b Music/b>Music/c Music/x>Music/y e1:3");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && r.whole && r.runs == 1 && !strcmp(r.id[0], ID1) && r.lines == 3 && r.broken == 0 &&
		   movedfold_end(&F) == 2, "a run with its head, its pairs and its end: whole, its id, three lines taken");
		LISTED("i1 Music/a>Music/b e1:1 i2 Music/b>Music/c e2:1");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && r.whole && r.runs == 2 && !strcmp(r.id[0], ID1) && !strcmp(r.id[1], ID2) &&
		   movedfold_end(&F) == 1 && !strcmp(F.p[0].from, at(C1, "Music/a")) && !strcmp(F.p[0].to, at(C1, "Music/c")),
		   "two runs: whole, their ids in their order, and one history (a chain from the first into the second)");
		LISTED("i1 Music/a>Music/b Music/b>Music/c");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && !r.whole && r.lines == 2, "a run with no end (the power went, the keeper was killed): not whole");
		LISTED("i1 Music/a>Music/b C");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && !r.whole && r.lines == 1 && r.broken == 1, "the same with half a line at its end: the half line is no line, and the list is not whole");
		LISTED("i1 Music/a>Music/b e1:2");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && !r.whole, "an end that counts more lines than the run has (one was lost): not whole");
		LISTED("i1 Music/a>Music/b Music/b>Music/c e1:1");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && !r.whole, "or fewer: not whole");
		LISTED("i1 Music/a>Music/b e2:1");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && !r.whole, "an end with another run's id: not whole");
		LISTED("i1 Music/a>Music/b n1 e1:1");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && !r.whole && r.broken == 0, "a run that says \"not whole\": not whole, though each line of it is one");
		LISTED("i1 Music/a>Music/b X Music/b>Music/c e1:2");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && !r.whole && r.broken == 1 && r.lines == 2, "a line that is none in the middle of a run: a move may be missing, not whole");
		LISTED("Music/a>Music/b i1 Music/b>Music/c e1:1");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && !r.whole && r.lines == 1, "a pair before any head: no run's, and the list is not whole");
		LISTED("i1 Music/a>Music/b i2 Music/b>Music/c e2:1");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && !r.whole && r.runs == 2, "a head while the run before it has no end: not whole");
		LISTED("i1 Music/a>Music/b e1:1 e1:1");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && !r.whole, "an end with no run open: not whole");
		LISTED("i1 ZyperOS/zyperos.db>Music/db Music/a>Music/b e1:2");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && !r.whole && r.form == 1 && r.lines == 1, "a pair with a path of no form, which no keeper writes: skipped, and the list is not whole");
		LISTED("i1 /etc/passwd>Music/p e1:1");
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && !r.whole && r.form == 1 && r.lines == 0, "the same for a first place on no card");
		LISTED("i1 Music/a>Music/b e1:1 i2 Music/b>Music/c e2:1 i3 Music/x>Music/y e3:1");
		CK(movedlist_load(list, C1, C2, done, 2, &F, &r) && r.whole && r.done == 2 && r.runs == 1 && !strcmp(r.id[0], ID2) && r.lines == 1 &&
		   movedfold_end(&F) == 1 && !strcmp(F.p[0].from, at(C1, "Music/b")),
		   "runs that were said already are left out by their ids: the one between them is read alone, and the list is whole");
		LISTED("i1 Music/a>Music/b e1:1 i3 Music/x>Music/y e3:1");
		CK(movedlist_load(list, C1, C2, done, 2, &F, &r) && r.whole && r.done == 2 && r.runs == 0 && r.lines == 0 && movedfold_end(&F) == 0,
		   "a list of such runs alone: whole, and nothing to say");
		LISTED("i1 Music/a>Music/b i3 Music/x>Music/y e3:1");
		CK(movedlist_load(list, C1, C2, done, 2, &F, &r) && !r.whole, "a run that was said is held to its end all the same");
		begin();
		CK(symlink(list, at(TOP, "list-link")) == 0 && access(at(TOP, "list-link"), R_OK) == 0 &&
		   !movedlist_load(at(TOP, "list-link"), C1, C2, NULL, 0, &F, &r), "a link at the list's name, which leads to a true list, is no list");
		CK(mkfifo(at(TOP, "list-pipe"), 0600) == 0 && !movedlist_load(at(TOP, "list-pipe"), C1, C2, NULL, 0, &F, &r),
		   "a pipe at the list's name is no list, and the reader is not held by it");
		out = fopen(list, "w");
		movedlist_head(line, sizeof line, ID1); fputs(line, out);
		for (i = 0; i < MOVEDLIST_MOST + 5; i++) {
			snprintf(long_from, sizeof long_from, "%s/In/%d", C1, i);
			snprintf(long_to, sizeof long_to, "%s/Out/%d", C1, i);
			movedlist_line(line, sizeof line, false, long_from, long_to);
			fputs(line, out);
		}
		movedlist_end(line, sizeof line, ID1, MOVEDLIST_MOST + 5); fputs(line, out);
		fclose(out);
		begin();
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && r.lines == MOVEDLIST_MOST && r.over == 5 && r.broken == 0 && !r.whole,
		   "a list past the most: %d lines taken, the rest not, and the list is not whole", MOVEDLIST_MOST);
		out = fopen(list, "w");
		for (i = 0; i < MOVEDLIST_RUNS + 1; i++) {
			snprintf(from, sizeof from, "%d-ab", 1000 + i);
			movedlist_head(line, sizeof line, from); fputs(line, out);
			movedlist_end(line, sizeof line, from, 0); fputs(line, out);
		}
		fclose(out);
		begin();
		CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && r.runs == MOVEDLIST_RUNS && !r.whole, "more runs than a reading takes: not whole");
		{
			const unsigned long junk = MOVEDLIST_BYTES / 2 + 1000;
			unsigned long k;

			out = fopen(list, "w");
			movedlist_head(line, sizeof line, ID1); fputs(line, out);
			movedlist_end(line, sizeof line, ID1, 0); fputs(line, out);
			for (k = 0; k < junk; k++) fputs("x\n", out);
			fclose(out);
			begin();
			CK(movedlist_load(list, C1, C2, NULL, 0, &F, &r) && !r.whole && r.broken > 1000 && (unsigned long)r.broken < junk - 100,
			   "a list longer than the longest true one is not read to its end, and is not whole");
		}
		#undef LISTED
	}

	printf("the proof of a go\n");
	dir_at(C1, "Music"); dir_at(C1, "Music/Old"); dir_at(C1, "Roms");
	file_at(C1, "Music/b.mp3");
	begin(); said("Music/a.mp3", "Music/b.mp3", false);
	CK(proved() == 1 && pair_is(0, "Music/a.mp3", "Music/b.mp3"), "the last place is there, a file, and the first is gone: true");
	begin(); said("Music/a.mp3", "Music/nowhere.mp3", false);
	CK(proved() == 0, "the last place is not there: left out");
	begin(); said("Music/x", "Music/Old", false);
	CK(proved() == 0, "said a file, and the last place is a folder: left out");
	begin(); said("Music/x", "Music/b.mp3", true);
	CK(proved() == 0, "said a folder, and the last place is a file: left out");
	begin(); said("Music/Older", "Music/Old", true);
	CK(proved() == 1, "said a folder, and it is one: true");
	file_at(C1, "Music/still.mp3");
	begin(); said("Music/still.mp3", "Music/b.mp3", false);
	CK(proved() == 0, "the first place is there still, and the go did not fill it: left out");
	file_at(C1, "Music/one.mp3"); file_at(C1, "Music/two.mp3");
	begin(); said("Music/one.mp3", "Music/t", false); said("Music/two.mp3", "Music/one.mp3", false); said("Music/t", "Music/two.mp3", false);
	CK(proved() == 2 && F.p[0].group == F.p[1].group, "a swap: each first place has the other thing, which the go itself put there: both true");
	begin(); said("Music/one.mp3", "Music/t", false); said("Music/two.mp3", "Music/one.mp3", false); said("Music/t", "Music/gone.mp3", false);
	gone_at(C1, "Music/two.mp3");
	CK(proved() == 1 && pair_is(0, "Music/two.mp3", "Music/one.mp3"),
	   "a pair whose last place is not there goes; the other one stays, since the pair that goes filled nothing of it");
	begin(); said("Music/still.mp3", "Music/nowhere", false); said("Music/q", "Music/still.mp3", false);
	gone_at(C1, "Music/q");
	CK(proved() == 1 && pair_is(0, "Music/q", "Music/still.mp3"), "and a pair that was only filled by one that went: asked again, each by itself");
	file_at(C1, "Music/p"); file_at(C1, "Music/q"); file_at(C1, "Music/r");
	begin(); said("Music/p", "Music/q", false); said("Music/r", "Music/p", false);
	CK(proved() == 0, "a first place filled by a pair that is itself no truth (its own first place is there still): both left out, in any order");
	link_to(at(C1, "Music/b.mp3"), at(C1, "Music/link.mp3"));
	link_to(at(C1, "Music"), at(C1, "MusicLink"));
	begin(); said("Music/a.mp3", "Music/link.mp3", false); said("Music/a2.mp3", "MusicLink/b.mp3", false);
	CK(proved() == 0, "a last place that is a link, and one reached through a link: left out");
	begin(); movedfold_add(&F, at(C1, "Music/a.mp3"), at(C1, "ZyperOS/b.mp3"), false);
	dir_at(C1, "ZyperOS"); file_at(C1, "ZyperOS/b.mp3");
	CK(proved() == 0, "a last place in a folder of the system's, which is there and a file: left out, the form is judged again");
	begin(); movedfold_add(&F, at(C1, "ZyperOS/gone.db"), at(C1, "Music/b.mp3"), false);
	CK(proved() == 0, "a first place in a folder of the system's: left out");
	begin(); movedfold_add(&F, at(C1, ".userdata/gone.db"), at(C1, "Music/b.mp3"), false);
	CK(proved() == 0, "also where that folder is not on the card, so the first place is gone in truth: its form alone leaves it out");
	dir_at(C1, "Bios"); file_at(C1, "Bios/b.bin");
	begin(); movedfold_add(&F, at(C1, "Music/gone.bin"), at(C1, "Bios/b.bin"), false);
	CK(proved() == 0, "a last place in a folder an app cannot write, which is there and a file: left out");
	dir_at(C1, "Roms/Ports"); dir_at(C1, "Roms/GBA"); file_at(C1, "Roms/Ports/run.sh"); file_at(C1, "Roms/GBA/moved.sh"); file_at(C1, "Roms/GBA/game.gba");
	begin(); movedfold_add(&F, at(C1, "Roms/Ports/run.sh"), at(C1, "Roms/GBA/moved.sh"), false);
	movedfold_add(&F, at(C1, "Roms/GBA/gone.gba"), at(C1, "Roms/GBA/game.gba"), false);
	CK(proved() == 1 && pair_is(0, "Roms/GBA/gone.gba", "Roms/GBA/game.gba"), "a first place in a games root's ports, which is there: left out, and the pair beside it stays");
	dir_at(C1, "Roms/Ports/in"); dir_at(C1, "Roms/GBA"); dir_at(C1, "Roms/GBA/Moved");
	begin(); movedfold_add(&F, at(C1, "Roms/Ports"), at(C1, "Roms/GBA/Moved"), true);
	movedfold_add(&F, at(C1, "Roms/GBA/Gone"), at(C1, "Roms/Ports/in"), true);
	CK(proved() == 0, "the same where another pair of the go says it filled that place: a place that nothing proves is excused by no pair");
	link_to(at(C1, "Music/b.mp3"), at(C1, "Music/from-link.mp3"));
	file_at(C1, "Music/z.mp3");
	begin(); said("Music/from-link.mp3", "Music/z.mp3", false); said("Music/zz.mp3", "Music/from-link.mp3", false);
	CK(proved() == 0, "a first place that is a link, with a pair that says it filled it: left out, and that pair too, whose last place is a link");
	dir_at(C1, "Music/Sub"); link_to(at(C1, "Music/b.mp3"), at(C1, "Music/Sub/link.mp3"));
	begin(); said("Music/Sub/link.mp3", "Music/z.mp3", false); said("Music/Sub-gone", "Music/Sub", true);
	CK(proved() == 1 && pair_is(0, "Music/Sub-gone", "Music/Sub"),
	   "a first place that is a link, in a folder that a true pair of the go put there: the folder's pair stays and excuses nothing of the link's");
	begin(); movedfold_add(&F, "/etc/hosts-moved", at(C1, "Music/b.mp3"), false);
	CK(proved() == 0, "a first place on no card: left out");
	dir_at(C2, "Roms"); dir_at(C2, "Roms/GBA"); file_at(C2, "Roms/GBA/a.gba");
	begin(); movedfold_add(&F, at(C1, "Roms/GBA/a.gba"), at(C2, "Roms/GBA/a.gba"), false);
	CK(movedfold_end(&F) == 1 && movedlist_prove(&F, C1, C2) == 1, "a pair from one card to the other: true");
	begin(); movedfold_add(&F, at(C1, "Roms/GBA/a.gba"), at(C2, "Roms/GBA/a.gba"), false);
	CK(movedfold_end(&F) == 1 && movedlist_prove(&F, C1, NULL) == 0, "and left out while the second card is not in: nothing proves it");
	begin(); said("music/A.MP3", "MUSIC/B.MP3", false);
	CK(proved() == 1 && !strcmp(F.p[0].to, at(C1, "Music/b.mp3")), "a last place said in other capitals than its folders list: true, and written as they list it");
	begin(); said("Music/Albums", "Music/Old", true); said("Music/Old/x.mp3", "Music/b.mp3", false);
	CK(proved() == 2 && pair_is(0, "Music/Albums/x.mp3", "Music/b.mp3") && pair_is(1, "Music/Albums", "Music/Old"),
	   "a folder moved and a file moved out of it: the two folded pairs, each true");
	{
		/* A long row of pairs, each one's first place a folder that is
		 * there and that the NEXT pair filled (its last place is in it).
		 * The last pair's first place is there and nothing filled it. */
		enum { ROW = 600 };
		char a[64], b[64];

		dir_at(C1, "Row");
		for (i = 0; i < ROW; i++) {
			snprintf(a, sizeof a, "Row/d%d", i); dir_at(C1, a);
			snprintf(a, sizeof a, "Row/d%d/in", i); dir_at(C1, a);
		}
		dir_at(C1, "Row/x");
		begin();
		said("Row/d0", "Row/x", true);
		for (i = 1; i < ROW; i++) {
			snprintf(a, sizeof a, "Row/d%d", i);
			snprintf(b, sizeof b, "Row/d%d/in", i - 1);
			said(a, b, true);
		}
		CK(movedfold_end(&F) == ROW && movedlist_prove(&F, C1, C2) == 0,
		   "%d pairs, each made true only by the next, and the last one no truth: all go, and it takes two walks a pair", ROW);
		snprintf(a, sizeof a, "Row/d%d/in", ROW - 1); gone_at(C1, a);
		snprintf(a, sizeof a, "Row/d%d", ROW - 1); gone_at(C1, a);
		begin();
		said("Row/d0", "Row/x", true);
		for (i = 1; i < ROW; i++) {
			snprintf(a, sizeof a, "Row/d%d", i);
			snprintf(b, sizeof b, "Row/d%d/in", i - 1);
			said(a, b, true);
		}
		CK(movedfold_end(&F) == ROW && movedlist_prove(&F, C1, C2) == ROW, "the same row with the last one true (its first place is gone): all stay");
	}
	file_at(C1, "Music/ABBA");
	begin(); said("Music/abba", "Music/ABBA", false);
	CK(proved() == 1 && pair_is(0, "Music/abba", "Music/ABBA"), "a change of capitals alone: the first place is the thing under its new spelling, which the pair itself put there: true");
	begin(); said("Music/abba", "Music/t9", false); said("Music/t9", "Music/ABBA", false);
	CK(proved() == 1 && pair_is(0, "Music/abba", "Music/ABBA"), "the same by a third name");
	dir_at(C1, "Music/Queen");
	begin(); said("Music/queen", "Music/Queen", true);
	CK(proved() == 1, "and for a folder");
	begin(); said("Music/abba", "Music/z.mp3", false);
	CK(proved() == 0, "a first place that is there in other capitals and that no pair put there: the move never was, left out");
	dir_at(C1, "Home"); file_at(C1, "Home/x"); dir_at(C1, "Away");
	begin(); said("Home", "Away", true); said("Away/x", "Home/x", false);
	CK(proved() == 2 && pair_is(0, "Home/x", "Home/x") && pair_is(1, "Home", "Away"),
	   "a folder moved and a file of it brought home: the file's shield and the folder's pair, both true; the folder's first place is there for the file");
	gone_at(C1, "Home/x");
	begin(); said("Home", "Away", true); said("Away/x", "Home/x", false);
	CK(proved() == 0, "the same said, and the file is not at home: the shield goes, and the folder's pair with it, whose first place nothing fills now");
	{
		/* Many moves in one folder: the folder is read once for all of
		 * them, not once for each */
		enum { MANY = 3000 };
		char a[64], b[64];

		dir_at(C1, "Many");
		for (i = 0; i < MANY; i++) {
			snprintf(b, sizeof b, "Many/new-%d.mp3", i);
			file_at(C1, b);
		}
		begin();
		for (i = 0; i < MANY; i++) {
			snprintf(a, sizeof a, "Many/old-%d.mp3", i);
			snprintf(b, sizeof b, "Many/new-%d.mp3", i);
			said(a, b, false);
		}
		CK(proved() == MANY, "%d files renamed in one folder: all true, in the time this check may take", MANY);
	}
	dir_at(C1, "Fo"); file_at(C1, "Fo/c"); file_at(C1, "Fo/b");
	begin(); said("Fo/b/x", "Fo/c", false); said("Fo/d", "Fo/b", false);
	CK(proved() == 2, "a file moved out of a folder, the folder gone, and a FILE moved to the folder's name: the first place is gone, as nothing is under a file; both pairs true");
	link_to(at(C1, "Music"), at(C1, "Fo/ln")); file_at(C1, "Fo/c2");
	begin(); said("Fo/ln/x", "Fo/c2", false);
	CK(proved() == 0, "a link on the way to a first place proves nothing still: left out");
	dir_at(C1, "Sh"); dir_at(C1, "Sh/c"); dir_at(C1, "Sh/c/d");
	begin(); said("Sh/c/b", "Sh/d/c", false); said("Sh/c", "Sh/t", true); said("Sh/t", "Sh/c/d", true);
	CK(proved() == 2 && pair_is(0, "Sh/c/b", "Sh/c/b") && pair_is(1, "Sh/c", "Sh/c/d"),
	   "a pair that is not true (its last place is not there) while its folder's pair stays: it becomes a shield, so the folder does not carry its mark to a place the thing never had");
	begin(); said("Sh/c/b", "Sh/d/c", false); said("Sh/q", "Sh/c/d", true);
	CK(proved() == 1 && pair_is(0, "Sh/q", "Sh/c/d"), "the same pair with no folder's pair that would carry it: it goes, and leaves no shield");
	begin(); said("Sh/c/b", "Sh/d/c", false); said("Sh/c", "Sh/nowhere", true);
	CK(proved() == 0, "and with a folder's pair that goes too: no shield for a pair that does not stay");
	begin();
	CK(proved() == 0, "no pair: nothing to prove");

	movedfold_free(&F);
	printf("movedlist: %d failed\n", fails);
	return fails != 0;
}
