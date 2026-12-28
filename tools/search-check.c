/* Search Games' matching, held on a build machine (src/search.h): what a
 * query finds, in what order, and what it never finds.
 *
 * Links src/search.c and nothing else. */
#include "../src/search.h"

#include <stdio.h>
#include <string.h>

static int fails;

static void ck(int cond, const char *what)
{
	if (!cond) { printf("  FAIL %s\n", what); fails++; }
}

static const sr_item LIB[] = {
	{ "The Legend of Zelda: A Link to the Past", "Legend of Zelda, The - A Link to the Past (USA)", 0, 0 },
	{ "Super Mario World", "Super Mario World (USA)", 0, 1 },
	{ "Mario Kart DS", "Mario Kart DS (USA) (En,Fr,De,Es,It)", 1, 0 },
	{ "Pokémon Emerald", "Pokemon - Emerald Version (USA, Europe)", 2, 0 },
	{ "Super Mario Bros. 3", "Super Mario Bros. 3 (USA) (Rev 1)", 3, 0 },
	{ "Dr. Mario", "Dr. Mario (Japan, USA)", 3, 1 },
	{ "Contra", "Contra (USA)", 3, 2 },
	{ "Final Fantasy VII", "Final Fantasy VII (USA) (Disc 1)", 4, 0 },
};
#define NLIB ((int)(sizeof LIB / sizeof LIB[0]))

static int find(const char *q, sr_item *out, int max)
{
	return sr_search(q, LIB, NLIB, out, max);
}

/* A title with each language's own letters, its file's name, and words of it as
 * the on-screen keyboard can type them: a-z, 0-9 and ASCII's signs, no accent
 * and no other script (LAYER in src/keyboard.c) */
static const struct {
	const char *lang, *title, *name, *typed[3];
} WORDS[] = {
	{ "English", "Assassin\u2019s Creed\u2122 \u2013 Pok\u00e9mon", "a", { "assassin's", "creed", "pokemon" } },
	{ "Spanish", "El Se\u00f1or del Oc\u00e9ano: \u00a1\u00daltima Misi\u00f3n!", "b", { "senor", "oceano ultima", "mision" } },
	{ "Portuguese", "Cora\u00e7\u00e3o de Drag\u00e3o: A Li\u00e7\u00e3o", "c", { "coracao", "dragao", "licao" } },
	{ "French", "Le C\u0153ur de No\u00ebl et l\u2019\u00cele Myst\u00e8re", "d", { "coeur", "noel", "l'ile mystere" } },
	{ "German", "Die Stra\u00dfe der K\u00f6nige: \u00dcberfall", "e", { "strasse", "konige", "uberfall" } },
	{ "Italian", "Citt\u00e0 Perduta: Perch\u00e9 Cos\u00ec", "f", { "citta", "perche", "cosi" } },
	{ "Vietnamese", "\u0110\u01b0\u1eddng \u0110ua R\u1ef1c L\u1eeda: C\u1edd T\u01b0\u1edbng", "g", { "duong dua", "ruc lua", "co tuong" } },
	{ "Japanese in Latin letters", "\u014ckami to Sh\u014dgun \uff26\uff26\uff17", "h", { "okami", "shogun", "ff7" } },
	{ "Japanese", "\u30d5\u30a1\u30a4\u30ca\u30eb\u30d5\u30a1\u30f3\u30bf\u30b8\u30fc", "Final Fantasy III (Japan)", { "final", "fantasy iii", "japan" } },
	{ "Korean", "\ub85d\ub9e8 X", "Mega Man X (Korea)", { "mega man", "x", "korea" } },
	{ "Chinese", "\u541e\u98df\u5929\u5730", "Tenchi wo Kurau (China)", { "tenchi", "kurau", "china" } },
	{ "a Mac's file names", "L'E\u0301te\u0301 Dernier", "Poke\u0301mon E\u0301meraude", { "pokemon", "emeraude", "ete" } },
};

/* Every word typed finds its game, among the games of every other language */
static void every_language(void)
{
	enum { N = sizeof WORDS / sizeof WORDS[0] };
	sr_item lib[N], r[N];
	char what[160];
	int i, k, j, n;

	for (i = 0; i < N; i++) lib[i] = (sr_item){ WORDS[i].title, WORDS[i].name, i, 0 };
	for (i = 0; i < N; i++)
		for (k = 0; k < 3; k++) {
			const char *q = WORDS[i].typed[k], *c;
			int here = 0;

			for (c = q; *c; c++)
				if (*c < ' ' || *c > '~') here = -1;
			ck(!here, "a word the keyboard cannot type");
			n = sr_search(q, lib, N, r, N);
			for (j = 0; j < n; j++) here |= r[j].shelf == i;
			snprintf(what, sizeof what, "%s: \"%s\" finds its game", WORDS[i].lang, q);
			ck(here == 1, what);
		}
}

int main(void)
{
	char b[128];
	sr_item r[NLIB];
	int n;

	printf("folding:\n");
	sr_fold("  Pokémon: Emerald!!  ", b, sizeof b);
	ck(!strcmp(b, "pokemon emerald"), "case, accents and punctuation go");
	sr_fold("ÀÉÎÕÜÇÑ", b, sizeof b);
	ck(!strcmp(b, "aeiouc" "n"), "Latin capitals with accents too");
	sr_fold("Dr. Mario", b, sizeof b);
	ck(!strcmp(b, "dr mario"), "a dot is a space");
	sr_fold("abcdef", b, 4);
	ck(!strcmp(b, "abc"), "cut to the buffer");

	sr_fold("\u30ed\u30c3\u30af\u30de\u30f3\u30fb\u30a8\u30b0\u30bc\u3000\uff08\uff12\uff09", b, sizeof b);
	ck(!strcmp(b, "\u30ed\u30c3\u30af\u30de\u30f3 \u30a8\u30b0\u30bc 2"), "Japanese letters stay, its signs are spaces");
	sr_fold("\u30ed\u30c3", b, 5);
	ck(!strcmp(b, "\u30ed"), "cut between two letters, never in one");
	sr_fold("a\xff\xe3\x83", b, sizeof b);
	ck(!strcmp(b, "a\xff\xe3\x83"), "bytes that are no letter kept, and none read past the end");

	printf("each language, by what the keyboard types:\n");
	every_language();

	printf("what a query finds:\n");
	n = find("mario", r, NLIB);
	ck(n == 4, "every title with the word, from every system");
	ck(n >= 1 && !strcmp(r[0].title, "Mario Kart DS"), "a title it starts first");
	ck(n == 4 && !strcmp(r[3].title, "Super Mario World"), "then the rest by title");
	n = find("zelda link", r, NLIB);
	ck(n == 1 && r[0].shelf == 0 && r[0].game == 0, "every word, in any order and place");
	n = find("pokemon", r, NLIB);
	ck(n == 1 && r[0].shelf == 2, "without its accent");
	n = find("POKÉMON emer", r, NLIB);
	ck(n == 1, "with it, in capitals, and a word cut short");
	n = find("rev 1", r, NLIB);
	ck(n == 1 && !strcmp(r[0].title, "Super Mario Bros. 3"), "a dump's tags, in its file name");
	n = find("disc", r, NLIB);
	ck(n == 1 && r[0].shelf == 4, "file name only, still found");
	n = find("mario usa", r, NLIB);
	ck(n == 4, "a word in the title and one in the file name");
	n = find("contra", r, NLIB);
	ck(n == 1, "one word, one game");
	n = find("metroid", r, NLIB);
	ck(n == 0, "nothing for a game that is not there");
	n = find("mario zelda", r, NLIB);
	ck(n == 0, "every word, not any");
	ck(find("", r, NLIB) == 0 && find("  !!  ", r, NLIB) == 0,
	   "nothing for nothing typed");

	printf("how many are listed:\n");
	n = find("a", r, NLIB);
	ck(n == NLIB, "every game it finds, however many (each title here has an a)");
	ck(r[NLIB - 1].title != NULL, "and every one is filled in");
	n = find("a", r, 2);
	ck(n == NLIB && r[0].title && r[1].title, "the count is all it found, past what fits in `out`");

	printf("the order:\n");
	n = find("final", r, NLIB);
	ck(n == 1, "Final Fantasy VII");
	n = find("dr", r, NLIB);
	ck(n >= 1 && !strcmp(r[0].title, "Dr. Mario"), "a title that starts with it first");
	if (fails) { printf("search-check: %d FAILED\n", fails); return 1; }
	printf("search-check: ok\n");
	return 0;
}
