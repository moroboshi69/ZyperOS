/* SPDX-License-Identifier: GPL-3.0-only */
#include "movedlist.h"

#include "cardown.h"
#include "sendask.h"
#include "zyrun.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* ---- the form ------------------------------------------------------------- */

/* A path under a card's top, by what an app's box lets it WRITE there
 * (src/zyrun.h, "A card in the box"; the one table is src/cardown.h). A
 * path an app may name for a send is one it may read, and that is more:
 * the folders the system runs programs from are read by an app and never
 * written. An app cannot have moved a thing out of one or into one, so a
 * pair with such a place is no pair, said or folded:
 *   - a kept folder at the top (Emulators, Bios, Ports, and a folder of a
 *     system whose games are programs),
 *   - in a games root, its ports and those systems' folders, and what
 *     stands right in the root (the root is read only at its own top),
 *   - the folders such a system loads programs from inside one of the
 *     player's folders (Saves/openbor),
 *   - and a name at a card's top itself that is not free (cardown_free): a
 *     games root, a folder the system makes for the player's files (Saves,
 *     Music), a computer's own. The system renames none of them for an
 *     app, and such a folder holds the kept ones. */
static bool app_writes(const char *rel)
{
	char first[256], second[256] = "";
	const size_t a = strcspn(rel, "/");
	const char *in;
	enum cardown whose;
	size_t b, i;

	if (!a || a >= sizeof first) return false;
	memcpy(first, rel, a);
	first[a] = '\0';
	if (rel[a] == '/') {
		if ((b = strcspn(rel + a + 1, "/")) >= sizeof second) return false;
		memcpy(second, rel + a + 1, b);
		second[b] = '\0';
	}
	whose = cardown_top(first);
	if ((whose != CARDOWN_PLAYER && whose != CARDOWN_GAMES) || cardown_ports(first)) return false;
	if (!second[0]) return cardown_free(first);
	/* A games root is read only at its own top: what stands right in it (a
	 * system's folder, a loose file) is not an app's to move, only what is
	 * in a folder of it; and never in its ports or a folder of programs */
	if (whose == CARDOWN_GAMES && (!rel[a + 1 + strlen(second)] || cardown_ports(second) || cardown_runs(second))) return false;
	for (i = 0; (in = cardown_runs_in(first, i)); i++)
		if (cardown_same(second, in)) return false;
	return true;
}

static enum movedlist_pair real_of(const char *seen, const char *root1, const char *root2, char out[MOVEDLIST_PATH])
{
	const char *rel = NULL, *root;
	int card = 0;

	switch (sendask_map(seen, &card, &rel)) {
	case SENDASK_OK: break;
	/* Under no card, or a folder of the system's: nothing an app moves */
	case SENDASK_PLACE:
	case SENDASK_OWN: return MOVEDLIST_CANNOT;
	/* A hidden name, a step back, a name or a path the system does not
	 * take: an app can have made such a move, and the list cannot hold it */
	default: return MOVEDLIST_UNHEARD;
	}
	if (!app_writes(rel)) return MOVEDLIST_CANNOT;
	/* Its card has just left: a move that was made, and cannot be written */
	root = card == 2 ? root2 : root1;
	if (!root || root[0] != '/' || snprintf(out, MOVEDLIST_PATH, "%s/%s", root, rel) >= MOVEDLIST_PATH) return MOVEDLIST_UNHEARD;
	return MOVEDLIST_PAIR;
}

enum movedlist_pair movedlist_real(const char *seen_from, const char *seen_to, const char *root1, const char *root2,
                                   char from[MOVEDLIST_PATH], char to[MOVEDLIST_PATH])
{
	const enum movedlist_pair a = real_of(seen_from, root1, root2, from), b = real_of(seen_to, root1, root2, to);

	/* A place an app cannot have moved a thing from or to decides: the
	 * move never was, whatever the other path is */
	return a == MOVEDLIST_CANNOT || b == MOVEDLIST_CANNOT ? MOVEDLIST_CANNOT :
	       a == MOVEDLIST_PAIR && b == MOVEDLIST_PAIR ? MOVEDLIST_PAIR : MOVEDLIST_UNHEARD;
}

/* `path` under `root`, below it: what is after the top's slash */
static const char *below(const char *path, const char *root)
{
	const size_t n = root ? strlen(root) : 0;

	return n && root[0] == '/' && !strncmp(path, root, n) && path[n] == '/' && path[n + 1] ? path + n + 1 : NULL;
}

bool movedlist_form(const char *real, const char *root1, const char *root2, int *card, const char **rel)
{
	char seen[sizeof ZYRUN_CARD2 + 1 + SENDASK_PATH_MOST + 1];
	const char *r, *unused;
	int c, got;

	if (!real) return false;
	/* The longer top first: one card's top can begin as the other's does */
	if (root2 && root1 && strlen(root2) > strlen(root1) && (r = below(real, root2))) c = 2;
	else if ((r = below(real, root1))) c = 1;
	else if ((r = below(real, root2))) c = 2;
	else return false;
	if (strlen(r) > SENDASK_PATH_MOST) return false;
	snprintf(seen, sizeof seen, "%s/%s", c == 2 ? ZYRUN_CARD2 : ZYRUN_CARD, r);
	if (sendask_map(seen, &got, &unused) != SENDASK_OK || got != c || !app_writes(r)) return false;
	if (card) *card = c;
	if (rel) *rel = r;
	return true;
}

/* ---- a line --------------------------------------------------------------- */

static uint32_t sum_of(const char *s, size_t n)
{
	uint32_t h = 2166136261u;
	size_t i;

	for (i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 16777619u;
	return h;
}

static bool writable(const char *p)
{
	size_t i;

	if (!p || p[0] != '/') return false;
	for (i = 0; p[i]; i++)
		if ((unsigned char)p[i] < 0x20 || p[i] == 0x7f) return false;
	return i < MOVEDLIST_PATH;
}

/* "SSSSSSSS " and `n` bytes of text that stand at out + 9 already, with the
 * line break: the line's length */
static size_t summed(char *out, int n)
{
	char sum[9];

	snprintf(sum, sizeof sum, "%08x", (unsigned)sum_of(out + 9, (size_t)n));
	memcpy(out, sum, 8);
	out[8] = ' ';
	out[9 + n] = '\n';
	out[10 + n] = '\0';
	return (size_t)n + 10;
}

/* A whole line's kind and the text after it; 0 where its sum is not true */
static char kind_of(const char *line, const char **text)
{
	const size_t len = strlen(line);
	char sum[9];
	size_t i;

	if (len < 11 || line[8] != ' ' || line[10] != '\t') return 0;
	for (i = 0; i < 8; i++)
		if (!((line[i] >= '0' && line[i] <= '9') || (line[i] >= 'a' && line[i] <= 'f'))) return 0;
	snprintf(sum, sizeof sum, "%08x", (unsigned)sum_of(line + 9, len - 9));
	if (memcmp(sum, line, 8) != 0) return 0;
	*text = line + 11;
	return line[9];
}

size_t movedlist_line(char *out, size_t cap, bool dir, const char *from, const char *to)
{
	int n;

	if (!writable(from) || !writable(to) || cap < 16) return 0;
	n = snprintf(out + 9, cap - 9, "%c\t%s\t%s", dir ? 'd' : 'f', from, to);
	if (n < 0 || (size_t)n + 9 + 2 > cap) return 0;
	return summed(out, n);
}

bool movedlist_line_read(char *line, bool *dir, const char **from, const char **to)
{
	const char *text;
	const char k = kind_of(line, &text);
	char *tab;

	if (k != 'f' && k != 'd') return false;
	if (!(tab = strchr(line + 11, '\t')) || strchr(tab + 1, '\t')) return false;
	*tab = '\0';
	*dir = k == 'd';
	*from = text;
	*to = tab + 1;
	return writable(*from) && writable(*to);
}

/* ---- a run's head, its end, and "not whole" ------------------------------- */

static bool id_ok(const char *id)
{
	size_t i;

	if (!id || !id[0]) return false;
	for (i = 0; id[i]; i++)
		if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'z') || id[i] == '-')) return false;
	return i < MOVEDLIST_ID;
}

void movedlist_id_new(char id[MOVEDLIST_ID])
{
	unsigned char r[8] = { 0 };
	struct timespec t = { 0, 0 };
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);

	clock_gettime(CLOCK_REALTIME, &t);
	if (fd < 0 || read(fd, r, sizeof r) != (ssize_t)sizeof r) {
		/* No random number to be had: the clock's small part and the
		 * process, which differ from one run of an app to the next */
		const unsigned long long mix = (unsigned long long)t.tv_nsec * 2654435761u + (unsigned long long)getpid();

		memcpy(r, &mix, sizeof r);
	}
	if (fd >= 0) close(fd);
	snprintf(id, MOVEDLIST_ID, "%lld-%02x%02x%02x%02x%02x%02x%02x%02x", (long long)t.tv_sec, r[0], r[1], r[2], r[3], r[4], r[5],
	         r[6], r[7]);
}

size_t movedlist_head(char *out, size_t cap, const char *id)
{
	if (!id_ok(id) || cap < MOVEDLIST_MARK) return 0;
	return summed(out, snprintf(out + 9, cap - 9, "i\t%s", id));
}

size_t movedlist_end(char *out, size_t cap, const char *id, int lines)
{
	if (!id_ok(id) || lines < 0 || cap < MOVEDLIST_MARK) return 0;
	return summed(out, snprintf(out + 9, cap - 9, "e\t%s\t%d", id, lines));
}

size_t movedlist_not_whole(char *out, size_t cap, const char *id)
{
	if (!id_ok(id) || cap < MOVEDLIST_MARK) return 0;
	return summed(out, snprintf(out + 9, cap - 9, "n\t%s", id));
}

/* ---- the list read -------------------------------------------------------- */

bool movedlist_load(const char *file, const char *root1, const char *root2, const char *const *done, int ndone,
                    struct movedfold *f, struct movedlist_read *said)
{
	static char line[MOVEDLIST_LINE];
	char run[MOVEDLIST_ID] = "";
	const char *from, *to, *text;
	unsigned long bytes = 0;
	size_t n = 0;
	bool dir, long_line = false, in_run = false, skipped = false;
	struct stat st;
	int c, fd, i, count = 0;
	FILE *in;

	memset(said, 0, sizeof *said);
	said->whole = true;
	/* The list is a plain file of the card: never one reached by a link,
	 * and never a pipe or a device, which would hold the reader */
	if ((fd = open(file, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)) < 0) return false;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || !(in = fdopen(fd, "r"))) {
		close(fd);
		return false;
	}
	while ((c = getc(in)) != EOF) {
		/* A list longer than the longest true one is not read on */
		if (++bytes > MOVEDLIST_BYTES) {
			said->whole = false;
			n = 0;
			long_line = false;
			break;
		}
		if (c != '\n') {
			if (n < sizeof line - 1) line[n++] = (char)c;
			else long_line = true;
			continue;
		}
		line[n] = '\0';
		n = 0;
		if (long_line) {
			long_line = false;
			said->broken++;
			continue;
		}
		switch (kind_of(line, &text)) {
		case 'i':
			/* A run begins. One before it that has no end lost its end */
			if (!id_ok(text)) { said->broken++; break; }
			if (in_run) said->whole = false;
			snprintf(run, sizeof run, "%s", text);
			in_run = true;
			count = 0;
			for (i = 0, skipped = false; i < ndone && !skipped; i++) skipped = done[i] && !strcmp(done[i], run);
			if (skipped) said->done++;
			else if (said->runs < MOVEDLIST_RUNS) snprintf(said->id[said->runs++], MOVEDLIST_ID, "%s", run);
			else said->whole = false;
			break;
		case 'e': {
			/* A run's end: its own id, and as many lines as it wrote */
			char want[MOVEDLIST_ID + 16];

			snprintf(want, sizeof want, "%s\t%d", run, count);
			if (!in_run || strcmp(text, want) != 0) said->whole = false;
			in_run = false;
			break;
		}
		case 'n':
			said->whole = false;
			break;
		case 'f':
		case 'd':
			if (!movedlist_line_read(line, &dir, &from, &to)) { said->broken++; break; }
			if (!in_run) { said->whole = false; break; }
			count++;
			if (skipped) break;
			if (!movedlist_form(from, root1, root2, NULL, NULL) || !movedlist_form(to, root1, root2, NULL, NULL)) said->form++;
			/* Past the most, which is the fold's own (MOVEDLIST_MOST), or no memory */
			else if (!movedfold_add(f, from, to, dir)) said->over++;
			else said->lines++;
			break;
		default:
			said->broken++;
		}
	}
	/* What a cut left of a line; a run with no end */
	if (n || long_line) said->broken++;
	if (in_run || said->broken || said->form || said->over) said->whole = false;
	fclose(in);
	return true;
}

/* ---- the proof ------------------------------------------------------------ */

/* The names of one folder, read once for the whole proof: a list of 4096
 * moves in one folder would else read that folder 8192 times */
struct folder {
	char *path;
	char **name;
	int n;
	bool bad;   /* it could not be read whole, or holds more than a folder may here */
};

struct seen {
	struct folder *d;
	int n, cap;
};

#define FOLDER_MOST 65536

static int fold_cmp(const char *a, const char *b)
{
	for (;; a++, b++) {
		const int x = *a >= 'A' && *a <= 'Z' ? *a + 32 : (unsigned char)*a, y = *b >= 'A' && *b <= 'Z' ? *b + 32 : (unsigned char)*b;

		if (x != y) return x < y ? -1 : 1;
		if (!x) return 0;
	}
}

static int name_cmp(const void *a, const void *b)
{
	const char *x = *(char *const *)a, *y = *(char *const *)b;
	const int c = fold_cmp(x, y);

	return c ? c : strcmp(x, y);
}

static void seen_free(struct seen *s)
{
	int i, j;

	for (i = 0; i < s->n; i++) {
		for (j = 0; j < s->d[i].n; j++) free(s->d[i].name[j]);
		free(s->d[i].name);
		free(s->d[i].path);
	}
	free(s->d);
	memset(s, 0, sizeof *s);
}

/* The folder at the real path `path`, which the walk has found to be a
 * true folder; NULL with no memory */
static struct folder *seen_folder(struct seen *s, const char *path)
{
	struct folder *d;
	struct dirent *e;
	int lo = 0, hi = s->n, cap = 0, fd;
	DIR *dir;

	while (lo < hi) {
		const int mid = (lo + hi) / 2, c = strcmp(s->d[mid].path, path);

		if (!c) return &s->d[mid];
		if (c < 0) lo = mid + 1;
		else hi = mid;
	}
	if (s->n == s->cap) {
		const int more = s->cap ? s->cap * 2 : 16;

		if (!(d = realloc(s->d, (size_t)more * sizeof *d))) return NULL;
		s->d = d;
		s->cap = more;
	}
	d = &s->d[lo];
	memmove(d + 1, d, (size_t)(s->n - lo) * sizeof *d);
	memset(d, 0, sizeof *d);
	if (!(d->path = strdup(path))) {
		memmove(d, d + 1, (size_t)(s->n - lo) * sizeof *d);
		return NULL;
	}
	s->n++;
	fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	dir = fd >= 0 ? fdopendir(fd) : NULL;
	if (!dir) {
		if (fd >= 0) close(fd);
		d->bad = true;
		return d;
	}
	errno = 0;
	while ((e = readdir(dir))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		if (d->n == cap) {
			char **more = d->n < FOLDER_MOST ? realloc(d->name, (size_t)(cap ? cap * 2 : 64) * sizeof *more) : NULL;

			if (!more) { d->bad = true; break; }
			d->name = more;
			cap = cap ? cap * 2 : 64;
		}
		if (!(d->name[d->n] = strdup(e->d_name))) { d->bad = true; break; }
		d->n++;
		errno = 0;
	}
	/* A list that ended with an error is no list to go by */
	if (errno) d->bad = true;
	closedir(dir);
	/* An empty folder has no names at all, and qsort is not to be given
	 * a null pointer, also for no elements */
	if (d->n > 1) qsort(d->name, (size_t)d->n, sizeof *d->name, name_cmp);
	return d;
}

/* The name the folder lists for `asked`: 1 with it in *listed (the same
 * bytes; or, where none has the same bytes, the one name that differs in
 * capitals alone), 0 where it lists none, -1 where more than one differs in
 * capitals alone or the folder could not be read, and NULL in *listed for
 * both: src/sendask.h's sendask_listed, on a folder read once */
static int listed_in(const struct folder *d, const char *asked, const char **listed)
{
	int lo = 0, hi = d->n, first, n;

	*listed = NULL;
	if (d->bad) return -1;
	while (lo < hi) {
		const int mid = (lo + hi) / 2;

		if (fold_cmp(d->name[mid], asked) < 0) lo = mid + 1;
		else hi = mid;
	}
	first = lo;
	for (n = 0; first + n < d->n && !fold_cmp(d->name[first + n], asked); n++)
		if (!strcmp(d->name[first + n], asked)) {
			*listed = d->name[first + n];
			return 1;
		}
	if (n != 1) return n ? -1 : 0;
	*listed = d->name[first];
	return 1;
}

enum at_card { THERE_FILE, THERE_DIR, GONE, NO_PROOF };

/* What is at a real path of the right form, walked from its card's top
 * with no link gone through, each step a name its folder lists, judged in
 * the list's spelling, a folder (the last a file or a folder) open to the
 * app: src/sendask.h's walk, on folders read once. Its path as the folders
 * list it into `listed`. */
static enum at_card look(struct seen *s, const char *real, const char *root1, const char *root2, char listed[MOVEDLIST_PATH])
{
	const char *rel, *root, *p, *name;
	char step[256];
	struct stat st;
	size_t used;
	int card, depth;

	listed[0] = '\0';
	if (!movedlist_form(real, root1, root2, &card, &rel)) return NO_PROOF;
	root = card == 2 ? root2 : root1;
	if (lstat(root, &st) != 0 || !S_ISDIR(st.st_mode)) return NO_PROOF;
	used = (size_t)snprintf(listed, MOVEDLIST_PATH, "%s", root);
	if (used >= MOVEDLIST_PATH) return NO_PROOF;
	for (p = rel, depth = 0;; depth++) {
		const size_t len = strcspn(p, "/");
		const bool last = !p[len];
		const struct folder *d = seen_folder(s, listed);
		int r;

		if (!d || !len || len >= sizeof step) return NO_PROOF;
		memcpy(step, p, len);
		step[len] = '\0';
		if (!(r = listed_in(d, step, &name))) return GONE;
		if (r < 0) return NO_PROOF;
		/* Judged in the list's spelling: the top's own rule, a dot below it */
		if (depth ? name[0] == '.' : !cardown_sent(name)) return NO_PROOF;
		if (used + 1 + strlen(name) >= MOVEDLIST_PATH) return NO_PROOF;
		listed[used++] = '/';
		memcpy(listed + used, name, strlen(name) + 1);
		used += strlen(name);
		if (lstat(listed, &st) != 0) return errno == ENOENT ? GONE : NO_PROOF;
		if (!sendask_open_to_app(&st)) return NO_PROOF;
		if (last) return S_ISDIR(st.st_mode) ? THERE_DIR : S_ISREG(st.st_mode) ? THERE_FILE : NO_PROOF;
		/* A plain file where a folder was: nothing is under a file, so
		 * the place is gone. A link on the way proves nothing. */
		if (S_ISREG(st.st_mode)) return GONE;
		if (!S_ISDIR(st.st_mode)) return NO_PROOF;
		p += len + 1;
	}
}

int movedlist_prove(struct movedfold *f, const char *root1, const char *root2)
{
	static char listed[MOVEDLIST_PATH];
	struct seen seen = { NULL, 0, 0 };
	bool *there = NULL, *out = NULL, *placed = NULL;
	int *fills = NULL, *todo = NULL;
	char **asked = NULL, *spelled;
	const int n = f->n;
	int i, j, waits = 0;

	if (!n) return 0;
	there = calloc((size_t)n, sizeof *there);
	out = calloc((size_t)n, sizeof *out);
	placed = calloc((size_t)n, sizeof *placed);
	fills = calloc((size_t)n, sizeof *fills);
	todo = calloc((size_t)n, sizeof *todo);
	asked = calloc((size_t)n, sizeof *asked);
	if (!there || !out || !placed || !fills || !todo || !asked) {
		/* Nothing to prove with: nothing is said */
		while (f->n) movedfold_drop(f, 0);
		goto done;
	}
	/* Each last place: of the form, there, of the kind said, and no link on
	 * the way (look). One walk a pair. */
	for (i = 0; i < n; i++) {
		if (look(&seen, f->p[i].to, root1, root2, listed) != (f->p[i].dir ? THERE_DIR : THERE_FILE)) {
			out[i] = true;
			continue;
		}
		placed[i] = true;
		if (strcmp(listed, f->p[i].to) != 0) {
			/* Written as its folders list it. A shield's two places stay one */
			const bool shield = !strcmp(f->p[i].from, f->p[i].to);
			char *twice = shield ? strdup(listed) : NULL;

			if ((spelled = strdup(listed)) && (!shield || twice)) {
				free(f->p[i].to);
				f->p[i].to = spelled;
				if (shield) {
					free(f->p[i].from);
					f->p[i].from = twice;
				}
			} else {
				free(spelled);
				free(twice);
			}
		}
	}
	/* Each first place: gone, or a file or a folder that the go that is
	 * left filled again. A first place that nothing proves (no form, a
	 * link there or on the way, a card that is not in) is no pair's,
	 * whatever fills it: only a true file or folder is excused by a pair
	 * that put it there. One more walk a pair, and no file is looked at
	 * after it: a list is a file of a card, and a long one that other
	 * hands wrote must not hold the launcher. What is at a first place is
	 * asked once; then each pair that goes takes away one of the reasons
	 * of those it filled, and one left with no reason goes too. Only a
	 * pair whose own last place stood the proof fills anything.
	 *
	 * A first place that its folder lists in OTHER CAPITALS is not there
	 * by its own name: a card of the FAT kinds holds the two to be one
	 * name, and what stands there is the thing in the spelling listed. So
	 * the question is what filled THAT: after "abba" to "ABBA" it is the
	 * pair's own last place, and with no pair that put it there the move
	 * never was. */
	for (i = 0; i < n; i++) {
		enum at_card at;
		bool proof;

		if (!placed[i]) continue;
		at = look(&seen, f->p[i].from, root1, root2, listed);
		proof = at != NO_PROOF;
		there[i] = at != GONE;
		if (there[i] && proof && strcmp(listed, f->p[i].from) != 0 && !(asked[i] = strdup(listed))) proof = false;
		for (j = 0; there[i] && proof && j < n; j++)
			fills[i] += placed[j] && movedfold_fills_path(f, j, asked[i] ? asked[i] : f->p[i].from);
		if (!proof || (there[i] && !fills[i])) {
			out[i] = true;
			todo[waits++] = i;
		}
	}
	while (waits) {
		j = todo[--waits];
		for (i = 0; i < n; i++)
			if (placed[i] && there[i] && !out[i] && movedfold_fills_path(f, j, asked[i] ? asked[i] : f->p[i].from) && --fills[i] == 0) {
				out[i] = true;
				todo[waits++] = i;
			}
	}
	/* A pair that is not true goes. But where a folder's pair that stays
	 * would carry its first place, it becomes a shield instead: else the
	 * folder would take what is kept for that place to a place the thing
	 * never had. Its mark stays where it was, which is the answer for a
	 * thing of which nothing is proven. */
	for (i = 0; i < n; i++) {
		there[i] = false;
		for (j = 0; out[i] && !there[i] && j < n; j++) there[i] = !out[j] && movedfold_carries(f, j, i);
	}
	for (i = n - 1; i >= 0; i--)
		if (out[i] && !(there[i] && movedfold_shield(f, i))) movedfold_drop(f, i);
done:
	for (i = 0; asked && i < n; i++) free(asked[i]);
	free(asked);
	free(there);
	free(out);
	free(placed);
	free(fills);
	free(todo);
	seen_free(&seen);
	return f->n;
}
