/* The launcher's reading of an app's moves, for tools/moves-fuzz.py: the
 * list at a file read, folded and proven (src/movedlist.h), and the go
 * given back as text; and the lines a keeper writes. */
#include "movedlist.h"
#include <stdio.h>
#include <string.h>
#define ID "1-0000000000000001"
/* the list at file -> "part\tfrom\tto\n"...; -1 no list, -2 a list that is not whole; prove 0: the fold alone */
int go(const char *file, const char *r1, const char *r2, int prove, char *out, int cap)
{
	struct movedfold f; struct movedlist_read s; int i, at = 0, part = 0, n = 0, g;
	movedfold_init(&f); out[0] = 0;
	if (!movedlist_load(file, r1, r2 && r2[0] ? r2 : NULL, NULL, 0, &f, &s)) return -1;
	if (!s.whole) { movedfold_free(&f); return -2; }
	movedfold_end(&f);
	if (prove) movedlist_prove(&f, r1, r2 && r2[0] ? r2 : NULL);
	while ((g = movedfold_part(&f, at)) > 0) {
		for (i = 0; i < g && n < cap; i++) n += snprintf(out + n, (size_t)(cap - n), "%d\t%s\t%s\n", part, f.p[at + i].from, f.p[at + i].to);
		at += g; part++;
	}
	movedfold_free(&f);
	return at;
}
int line(char *out, int cap, int dir, const char *a, const char *b) { return (int)movedlist_line(out, (size_t)cap, dir, a, b); }
int head(char *out, int cap) { return (int)movedlist_head(out, (size_t)cap, ID); }
int tail(char *out, int cap, int n) { return (int)movedlist_end(out, (size_t)cap, ID, n); }
