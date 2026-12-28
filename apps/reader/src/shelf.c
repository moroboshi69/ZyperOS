/* SPDX-License-Identifier: MIT */
/* shelf.c: the library: every book of the card's Books folder, and the
 * shelf that shows them as the system's shelves show games, in Covers, Grid
 * and List (DESIGN.md 11.1, 11.39, 11.47; the lab's picks, 2026-12-22).
 *
 * A start reads the folders and the list of what is known (kept.h), and no
 * book. A book that is new, or whose file changed, stands under its file's
 * name and is read after the shelf shows, one at a time (shelf_more), on a
 * thread of its own: a text of megabytes is read and made into a book
 * whole, and the loop that hears PAUSE, POWER and the buttons does not wait
 * for that. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "app.h"

#define BOOKS_MOST 4000
#define DEPTH_MOST 6
#define COVER_KEPT_MOST (1u << 20)      /* a cover's bytes at most to be kept beside the list */
#define COVER_READ_MOST (24u << 20)     /* and at most to be read from its book for one showing */
#define WRITE_EVERY 5                   /* books read between two writes of the list: a cut, or a player who leaves, loses these at most */

long shelf_opened, shelf_opened_early, shelf_covers_read;

static char *dup(const char *s)
{
	char *out = malloc(strlen(s) + 1);

	if (out)
		strcpy(out, s);
	return out;
}

/* A book opened by the shelf, and counted */
static bk_epub *open_book(const reader *a, const char *path, bk_err *why)
{
	shelf_opened++;
	shelf_opened_early += !a->shelf_shown;
	return bk_book_open(path, why);
}

static const char *file_name(const char *path)
{
	const char *slash = strrchr(path, '/');

	return slash ? slash + 1 : path;
}

/* A book's file, found in its folder. What is known of this very file (its
 * path, its size and its time) is taken as it is; any other waits to be
 * read, and stands on the shelf until then under its file's name. */
static void add(reader *a, const char *root, const char *rel, bool whole, const struct stat *st)
{
	char path[1200];
	shelf_book *more, b = { .size = (long long)st->st_size, .time = (long long)st->st_mtime };
	kept_book *k;

	if (a->n_shelf >= BOOKS_MOST)
		return;
	snprintf(path, sizeof(path), "%s/%s", root, rel);
	b.path = dup(whole ? path : rel);
	k = b.path ? kept_find(&a->known, b.path) : NULL;
	if (k && k->size == b.size && k->time == b.time) {
		k->here = true;
		b.title = dup(k->title);
		b.author = dup(k->author);
		b.bad = k->bad;
		b.has_cover = k->cover;
	} else {
		b.title = dup(file_name(rel));
		b.author = dup("");
		b.unread = true;
	}
	more = b.path && b.title && b.author ? realloc(a->shelf, (size_t)(a->n_shelf + 1) * sizeof(*more)) : NULL;
	if (!more) {
		free(b.path);
		free(b.title);
		free(b.author);
		return;
	}
	a->shelf = more;
	a->shelf[a->n_shelf++] = b;
}

static void walk(reader *a, const char *root, const char *rel, int depth, bool whole)
{
	char dir[1200], sub[1100];
	struct dirent *e;
	DIR *d;

	snprintf(dir, sizeof(dir), "%s%s%s", root, rel[0] ? "/" : "", rel);
	if (!(d = opendir(dir)))
		return;
	while ((e = readdir(d)) != NULL) {
		size_t len = strlen(e->d_name);
		struct stat st;

		if (e->d_name[0] == '.' || len > 255)
			continue;
		snprintf(sub, sizeof(sub), "%s%s%s", rel, rel[0] ? "/" : "", e->d_name);
		snprintf(dir, sizeof(dir), "%s/%s", root, sub);
		if (stat(dir, &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode)) {
			if (depth < DEPTH_MOST)
				walk(a, root, sub, depth + 1, whole);
		} else if (bk_book_name(e->d_name)) {
			add(a, root, sub, whole, &st);
		}
	}
	closedir(d);
}

static void info_open(reader *a);

static reader *sorting;

static const char *last_name(const char *author)
{
	const char *space = strrchr(author, ' ');

	return space ? space + 1 : author;
}

static int by_order(const void *x, const void *y)
{
	const shelf_book *p = &sorting->shelf[*(const int *)x], *q = &sorting->shelf[*(const int *)y];
	int way = 0;

	/* The Other Folder card is the last, whatever the order */
	if (p->other != q->other)
		return p->other - q->other;
	if (sorting->st.set.sort == SORT_RECENT) {
		book_state *sp = store_find(&sorting->st, p->path), *sq = store_find(&sorting->st, q->path);
		long lp = sp ? sp->last : 0, lq = sq ? sq->last : 0;

		way = lp > lq ? -1 : lp < lq ? 1 : 0;
	} else if (sorting->st.set.sort == SORT_AUTHOR) {
		way = strcasecmp(last_name(p->author), last_name(q->author));
	}
	return way ? way : strcasecmp(p->title, q->title);
}

void shelf_sort(reader *a)
{
	for (int i = 0; i < a->n_shelf; i++)
		a->order[i] = i;
	sorting = a;
	qsort(a->order, (size_t)a->n_shelf, sizeof(int), by_order);
}

/* The version of Books that runs, as its manifest has it ("0" where that
 * cannot be read): what the list of known books is written by */
static void version_of(reader *a, char *out, size_t room)
{
	const char *dir = zy_dir(a->app, ZY_DIR_APP);
	char path[1200], line[200];
	FILE *f;

	snprintf(out, room, "0");
	snprintf(path, sizeof(path), "%s/zyper.manifest", dir ? dir : ".");
	if (!(f = fopen(path, "r")))
		return;
	while (fgets(line, sizeof(line), f))
		if (strncmp(line, "version ", 8) == 0) {
			line[strcspn(line, "\r\n")] = 0;
			snprintf(out, room, "%s", line + 8);
			break;
		}
	fclose(f);
}

/* Whether the folder a known book was found in is there: the card's Books
 * folder for a book named from it, the picked folder for one with a whole
 * path */
static bool folder_there(reader *a, const char *path)
{
	const char *root = zy_dir(a->app, ZY_DIR_CARD);
	struct stat st;

	if (path[0] != '/')
		return root && stat(root, &st) == 0 && S_ISDIR(st.st_mode);
	for (int i = 0; zy_picked(a->app, i); i++) {
		const char *picked = zy_picked(a->app, i);
		const size_t n = strlen(picked);

		if (strncmp(path, picked, n) == 0 && path[n] == '/')
			return stat(picked, &st) == 0 && S_ISDIR(st.st_mode);
	}
	/* (a folder that is not picked any more: its books are not the shelf's) */
	return true;
}

bool shelf_scan(reader *a)
{
	const char *root = zy_dir(a->app, ZY_DIR_CARD);

	shelf_book other = { .other = 1 }, *more;

	shelf_free(a);
	if (!a->known_read && zy_dir(a->app, ZY_DIR_CACHE)) {
		char file[1200];

		/* (no list, or one that is damaged, is an empty one: every book is read, and the list is made again) */
		snprintf(file, sizeof(file), "%s/shelf", zy_dir(a->app, ZY_DIR_CACHE));
		kept_read(file, &a->known);
		/* A book another version of Books could not open is asked again by this one */
		version_of(a, file, sizeof(file));
		if (kept_by(&a->known, file))
			a->known_changed = true;
	}
	a->known_read = true;
	a->shelf_said = false;
	for (int i = 0; i < a->known.n; i++)
		a->known.books[i].here = false;
	if (root)
		walk(a, root, "", 0, false);
	/* And each folder the player picked (Other Folder), which the system
	 * gives again at every start */
	for (int i = 0; zy_picked(a->app, i); i++)
		if (!root || strcmp(zy_picked(a->app, i), root) != 0)
			walk(a, zy_picked(a->app, i), "", 0, true);
	/* A book the list has and the folders have not: where its folder is
	 * there, the book is gone, and so is what was known of it, its cover
	 * too at the list's next writing. Where the folder itself is not
	 * there its card is out, and what is known of its books is kept for
	 * the card's return. */
	for (int i = a->known.n - 1; i >= 0; i--) {
		kept_book *k = &a->known.books[i];

		if (k->here)
			continue;
		/* (the system does not name a picked folder that is not there,
		 * so its books are taken for gone and read again at its return) */
		if (folder_there(a, k->path)) {
			kept_drop(&a->known, k->path);
			a->known_changed = true;
		} else {
			k->here = true;
		}
	}
	/* The last card: the way to pick one, where the system has a picker
	 * to ask (not on a computer) */
	if (zy_can_pick(a->app)) {
		other.path = dup("");
		other.title = dup(T("Other Folder"));
		other.author = dup("");
		more = other.path && other.title && other.author ? realloc(a->shelf, (size_t)(a->n_shelf + 1) * sizeof(*more)) : NULL;
		if (more) {
			a->shelf = more;
			a->shelf[a->n_shelf++] = other;
		} else {
			free(other.path);
			free(other.title);
			free(other.author);
		}
	}
	a->order = malloc((size_t)(a->n_shelf + 1) * sizeof(int));
	if (!a->order) {
		/* No order, no shelf: nothing reads a book through it */
		shelf_free(a);
		return false;
	}
	shelf_sort(a);
	a->cursor = 0;
	a->glide = 0;
	a->sorting = -1;
	return true;
}

int shelf_books(const reader *a)
{
	return a->n_shelf && a->shelf[a->n_shelf - 1].other ? a->n_shelf - 1 : a->n_shelf;
}

void book_file(const reader *a, const char *path, char *out, size_t room)
{
	if (path[0] == '/')
		snprintf(out, room, "%s", path);
	else
		snprintf(out, room, "%s/%s", zy_dir(a->app, ZY_DIR_CARD), path);
}

/* ---- What is known of the books, read and kept after the shelf shows ---- */

/* A book's kept cover, as a path. False where the app has no cache. */
static bool cover_file(const reader *a, const shelf_book *b, char *out, size_t room)
{
	const char *cache = zy_dir(a->app, ZY_DIR_CACHE);
	char name[KEPT_NAME];

	if (!cache)
		return false;
	kept_cover_name(b->path, b->size, b->time, name);
	return snprintf(out, room, "%s/covers/%s", cache, name) < (int)room;
}

/* The cover of a book that is open, kept as the book has it in `file` (""
 * where the app has no cache), in the folder `dir`: the book's cover mark.
 * *loose where a cover that should be kept could not be: it is read from
 * the book in this run, and the next start reads the book again. It runs
 * on the reading thread, and knows nothing of the shelf. */
static int cover_keep(const char *file, const char *dir, bk_epub *e, bool *loose)
{
	int at = e->cover >= 0 ? bk_zip_find(e->zip, e->items[e->cover].path) : -1;
	bk_err why = BK_OK;
	size_t n = 0;
	void *bytes;
	bool kept;

	if (at < 0)
		return KEPT_NO_COVER;
	if (bk_zip_size(e->zip, at) > COVER_KEPT_MOST)
		return KEPT_COVER_IN_BOOK;
	bytes = bk_zip_read(e->zip, at, COVER_KEPT_MOST, &n, &why);
	if (bytes ? !n : why != BK_READ && why != BK_NO_MEMORY) {
		/* (nothing in it, or damaged: a book with no cover) */
		free(bytes);
		return KEPT_NO_COVER;
	}
	kept = bytes && file[0];
	if (kept) {
		/* (there from the second cover on; one that cannot be made is said by the file's writing) */
		mkdir(dir, 0755);
		kept = kept_write_file(file, bytes, n);
	}
	free(bytes);
	*loose = !kept;
	return kept ? KEPT_COVER : KEPT_COVER_IN_BOOK;
}

/* One book has another name now: it goes to its place in the shelf's order,
 * and the cursor stays on the book it is on */
static void place_again(reader *a, int which)
{
	int on = a->order[a->cursor], was = 0, lo = 0, hi = a->n_shelf - 1;

	while (a->order[was] != which)
		was++;
	memmove(&a->order[was], &a->order[was + 1], (size_t)(a->n_shelf - 1 - was) * sizeof(int));
	sorting = a;
	while (lo < hi) {
		int mid = (lo + hi) / 2;

		if (by_order(&which, &a->order[mid]) < 0)
			hi = mid;
		else
			lo = mid + 1;
	}
	memmove(&a->order[lo + 1], &a->order[lo], (size_t)(a->n_shelf - 1 - lo) * sizeof(int));
	a->order[lo] = which;
	/* A shelf the player has not touched yet shows its first card, whatever
	 * is read into its place before it; one the player moved on stays on
	 * the player's book */
	if (!a->shelf_touched) {
		a->cursor = 0;
		return;
	}
	for (a->cursor = 0; a->order[a->cursor] != on;)
		a->cursor++;
}

/* ---- One book read for the shelf, off the loop ----
 *
 * The thread gets copies of what it needs and gives back what it found;
 * it touches nothing of the shelf, which can be read again, sorted or
 * closed while it works. One book at a time. The loop asks at each still
 * turn whether it is done (shelf_more) and puts the answer on the shelf by
 * the book's path, size and time: a book that left the shelf in between,
 * or changed, has no answer. */
typedef struct {
	SDL_Thread *thread;
	SDL_atomic_t done;
	/* What it is asked */
	char *path;             /* the shelf's name of the book */
	char file[1200];        /* the book's file */
	char cover[1200];       /* where its cover is kept; "" with no cache */
	char covers[1200];      /* the folder of covers */
	long long size, time;
	int slow_ms;            /* for a check: the reading takes this long at least */
	bool cover_only;        /* the book is known: only its cover's bytes are asked, one too large to keep */
	SDL_atomic_t rest;      /* it is to give way: a cover is not wanted any more (shelf_rest), or the loop
	                         * opens a book itself and wants the memory (shelf_way) */
	/* What it found */
	char *title, *author;   /* NULL: the book did not open */
	bk_err why;
	int has_cover;
	bool loose;
	void *bytes;            /* the cover's, for cover_only */
	size_t n;
} shelf_job;

static shelf_job *job;          /* the one that runs, or waits to be taken */

static int job_run(void *data)
{
	shelf_job *j = data;
	bk_epub *e = bk_book_open_stop(j->file, &j->why, &j->rest.value);

	if (e && j->cover_only) {
		int at = e->cover >= 0 ? bk_zip_find(e->zip, e->items[e->cover].path) : -1;

		/* (one that is not wanted any more is not read out of the book) */
		if (at >= 0 && !SDL_AtomicGet(&j->rest))
			j->bytes = bk_zip_read(e->zip, at, COVER_READ_MOST, &j->n, NULL);
		bk_epub_close(e);
	} else if (e) {
		j->title = dup(e->title);
		j->author = dup(e->author);
		if (j->title && j->author) {
			j->has_cover = cover_keep(j->cover, j->covers, e, &j->loose);
		} else {
			free(j->title);
			free(j->author);
			j->title = j->author = NULL;
			j->why = BK_NO_MEMORY;
		}
		bk_epub_close(e);
	}
	/* (the check's slow reading gives way as a long one does) */
	for (int ms = 0; ms < j->slow_ms && !SDL_AtomicGet(&j->rest); ms += 10)
		SDL_Delay(10);
	SDL_AtomicSet(&j->done, 1);
	return 0;
}

static void job_free(shelf_job *j)
{
	free(j->path);
	free(j->title);
	free(j->author);
	free(j->bytes);
	free(j);
}

/* The thread started on a book of the shelf. False where there is none to
 * start (no memory): the book then stays under its file's name in this run. */
static bool job_start(reader *a, const shelf_book *b, bool cover_only)
{
	const char *cache = zy_dir(a->app, ZY_DIR_CACHE), *slow = getenv("BOOKS_READ_SLOW");
	shelf_job *j = calloc(1, sizeof(*j));

	if (!j || !(j->path = dup(b->path))) {
		free(j);
		return false;
	}
	book_file(a, b->path, j->file, sizeof(j->file));
	if (cache && cover_file(a, b, j->cover, sizeof(j->cover)))
		snprintf(j->covers, sizeof(j->covers), "%s/covers", cache);
	else
		j->cover[0] = 0;
	j->size = b->size;
	j->time = b->time;
	j->slow_ms = slow ? atoi(slow) : 0;
	j->cover_only = cover_only;
	/* (the unzip code's two tables, which every open file shares, are made before a second thread reads with them) */
	bk_zip_tables();
	shelf_opened++;
	shelf_opened_early += !a->shelf_shown;
	if (!(j->thread = SDL_CreateThread(job_run, "books-shelf", j))) {
		fprintf(stderr, "books: no thread to read a book for the shelf: %s\n", SDL_GetError());
		job_free(j);
		return false;
	}
	job = j;
	return true;
}

/* What the thread found of a book, on the shelf and in the list. One that
 * does not open still stands on the shelf, with its mark. */
static void book_known(reader *a, int which, const shelf_job *j)
{
	shelf_book *b = &a->shelf[which];
	const bool opened = j->title != NULL;
	char *title, *author;
	kept_book *k;
	bool renamed;

	b->unread = false;
	/* A card that gave no bytes, or no memory for them, says nothing of
	 * the book: it keeps the name it stands under and gets no mark, and
	 * what the list has of it stays */
	if (!opened && (j->why == BK_READ || j->why == BK_NO_FILE || j->why == BK_NO_MEMORY))
		return;
	title = dup(opened && j->title[0] ? j->title : file_name(b->path));
	author = dup(opened ? j->author : "");
	if (!title || !author) {
		free(title);
		free(author);
		return;
	}
	renamed = strcmp(title, b->title) != 0 || strcmp(author, b->author) != 0;
	free(b->title);
	free(b->author);
	b->title = title;
	b->author = author;
	b->has_cover = opened ? j->has_cover : KEPT_NO_COVER;
	b->cover_tried = 0;
	/* (one that opens here keeps a mark A gave it in this run: A found more than this opening tells, not_opened) */
	if (!opened)
		b->bad = (int)j->why;
	k = kept_put(&a->known, b->path, b->size, b->time, title, author, opened ? 0 : (int)j->why, b->has_cover);
	if (k) {
		k->loose = j->loose;
		a->known_changed = true;
	}
	if (renamed)
		place_again(a, which);
	a->redraw = true;
}

/* The thread's answer taken, and the thread ended */
static void job_take(reader *a)
{
	shelf_job *j = job;

	job = NULL;
	SDL_WaitThread(j->thread, NULL);
	for (int i = 0; i < a->n_shelf; i++) {
		shelf_book *b = &a->shelf[i];

		if (b->other || b->size != j->size || b->time != j->time || strcmp(b->path, j->path) != 0)
			continue;
		if (!j->cover_only && b->unread) {
			/* One that gave way before it had the book says nothing of
			 * it: the book waits to be read, as before */
			if (j->title || !SDL_AtomicGet(&j->rest))
				book_known(a, i, j);
			else
				a->shelf_said = false;
		} else if (j->cover_only && b->cover_wanted) {
			b->cover_wanted = false;
			/* One that gave way: the cover is asked again by the
			 * drawing that next shows it, which is asked for here */
			a->redraw = true;
			if (SDL_AtomicGet(&j->rest))
				break;
			/* The bytes are decoded on the library's own thread, and
			 * come as a picture (shelf_image). With none, or with no
			 * place among the pictures that are started, the cloth
			 * card stays for this run. */
			b->cover_tried = 1;
			if (j->bytes) {
				shelf_covers_read++;
				if ((b->cover_id = zy_image_start(a->app, j->bytes, j->n, 512)) != 0) {
					b->cover_tried = 0;
					a->covers_coming++;
				}
			}
		}
		break;
	}
	job_free(j);
}

/* The list on the card, and no cover beside it that is no book's */
static void known_write(reader *a)
{
	const char *cache = zy_dir(a->app, ZY_DIR_CACHE);
	char path[1200];

	a->known_changed = false;
	a->read_since = 0;
	if (!cache)
		return;
	snprintf(path, sizeof(path), "%s/shelf", cache);
	/* (one that is not written costs the next start its books' reading, and nothing else) */
	if (kept_write(path, &a->known) && !job) {
		/* (not while a book is read: its cover is on the card before
		 * the book is in the list, and would go as no book's) */
		snprintf(path, sizeof(path), "%s/covers", cache);
		kept_sweep(path, &a->known);
	}
}

/* The loop is about to open a book itself, for a page or for a book's own
 * page. A text of megabytes takes several times its size while it is made
 * into a book, and two at once are more than a handheld has: the thread
 * gives way (it stops at its next step, a piece of the file or a token of
 * it), the loop waits for that, and takes what there is. A book whose
 * reading was stopped waits to be read again. */
static void shelf_way(reader *a)
{
	if (!job)
		return;
	SDL_AtomicSet(&job->rest, 1);
	job_take(a);
}

void shelf_keep(reader *a)
{
	if (a->known_changed)
		known_write(a);
}

bool shelf_reading(void)
{
	return job != NULL;
}

void shelf_rest(void)
{
	if (job && job->cover_only)
		SDL_AtomicSet(&job->rest, 1);
}

bool shelf_more(reader *a)
{
	bool took = false;

	if (job) {
		/* Still read: the loop turns on, and asks again */
		if (!SDL_AtomicGet(&job->done))
			return false;
		job_take(a);
		if (++a->read_since >= WRITE_EVERY)
			shelf_keep(a);
		/* (and the next one starts in this same turn) */
		took = true;
	}
	if (a->shelf_said)
		return took;
	/* The one nearest to the cursor first: it is what the player looks at */
	for (int far = 0; far < a->n_shelf; far++)
		for (int side = -1; side <= 1; side += 2) {
			int i = a->cursor + side * far;
			shelf_book *b = i < 0 || i >= a->n_shelf ? NULL : &a->shelf[a->order[i]];

			if (!b || (!b->unread && !b->cover_wanted))
				continue;
			/* (with no thread to read it, the book stays as it stands in this run) */
			if (!job_start(a, b, !b->unread)) {
				if (!b->unread)
					b->cover_tried = 1;
				b->unread = b->cover_wanted = false;
			}
			return true;
		}
	/* None is left. What the last one brought is drawn first: a cover
	 * that turns out to be no picture sends its book back here, and the
	 * shelf is done only when a drawn shelf asks for nothing more. */
	if (took)
		return true;
	/* (nor while a cover is on its way from the decoder) */
	if (a->covers_coming)
		return false;
	shelf_keep(a);
	zy_mark(a->app, "shelf");
	a->shelf_said = true;
	return true;
}

void shelf_unread(reader *a, const char *path)
{
	char whole[1200];
	struct stat st;

	book_file(a, path, whole, sizeof(whole));
	/* No file where it was: its card is out. A file that is there and
	 * does not read is said as it is. */
	zy_popup(a->app, stat(whole, &st) != 0 ? T("This book's card is out. Put it back in.") : T("The book could not be read. Check the card."));
	a->card_moved = true;
}

/* A book that did not open: one whose file did not give its bytes is no
 * damaged book (its card is out), nor is one there was no memory for, and
 * any other stands on the shelf with its mark and says why */
static void not_opened(reader *a, shelf_book *b, bk_err why)
{
	if (why == BK_READ || why == BK_NO_FILE) {
		shelf_unread(a, b->path);
		a->screen = SCREEN_SHELF;
	} else if (why == BK_NO_MEMORY) {
		/* (the handheld's state, not the book's: it gets no mark, and opens at the next try that has the memory) */
		zy_popup(a->app, T("Not enough memory to open this book."));
		a->screen = SCREEN_SHELF;
	} else {
		b->bad = why ? (int)why : (int)BK_DAMAGED;
		a->screen = SCREEN_PROBLEM;
	}
	zy_sound(a->app, ZY_SOUND_DENY);
}

/* A book opened for its pages, after the shelf's thread gave way */
static bool open_page(reader *a, const shelf_book *b, bk_err *why)
{
	shelf_way(a);
	return book_open(a, b->path, why);
}

/* A book that opened. Whatever an earlier try found of it, it has no mark
 * now: the mark leaves the shelf and the list at once, and the shelf reads
 * the book again for its name and its cover. What the shelf has found of
 * its books goes on the card as a page opens: nothing is read then, since
 * the thread gave way before the book was opened (shelf_way). */
static void opened(reader *a, shelf_book *b)
{
	if (b->bad) {
		b->bad = 0;
		b->unread = true;
		a->shelf_said = false;
		kept_drop(&a->known, b->path);
		a->known_changed = true;
	}
	shelf_keep(a);
	a->screen = SCREEN_PAGE;
	zy_sound(a->app, ZY_SOUND_ACCEPT);
}

/* A on the Other Folder card: the reader's state goes on the card, and the
 * system ends the reader for its folder picker and starts it again */
static void pick(reader *a)
{
	book_keep(a);
	/* (it is on the shelf: the start after the picker is on the shelf, where the picked folder's books are) */
	if (!store_save(a->app, &a->st, false)) {
		/* The reader ends for the picker: with no save, the places of this run would end with it */
		zy_popup(a->app, T("Your page was not saved. Check the card."));
		zy_sound(a->app, ZY_SOUND_DENY);
		return;
	}
	/* (the card is there only where the system has a picker: a request
	 * that cannot be written is all that is refused here) */
	if (!zy_pick_folder(a->app))
		zy_sound(a->app, ZY_SOUND_DENY);
}

void shelf_free(reader *a)
{
	free(a->about);
	a->about = NULL;
	for (int i = 0; i < a->n_shelf; i++) {
		free(a->shelf[i].path);
		free(a->shelf[i].title);
		free(a->shelf[i].author);
		zy_image_close(a->shelf[i].cover);
		if (a->shelf[i].cover_id)
			zy_image_cancel(a->app, a->shelf[i].cover_id);
	}
	a->covers_coming = 0;
	free(a->shelf);
	free(a->order);
	a->shelf = NULL;
	a->order = NULL;
	a->n_shelf = 0;
	a->covers_open = 0;
}

bool shelf_close(reader *a)
{
	bool left = false;

	/* A reading that ended is taken in, and one that goes on is asked to
	 * stop. The reader does not wait for it: a read that hangs on a card
	 * must not hold the end. That thread ends with the program (main
	 * leaves without the C library's last sweep of open files, which
	 * could wait for it), and what it holds is its own. */
	if (job && SDL_AtomicGet(&job->done)) {
		job_take(a);
	} else if (job) {
		SDL_AtomicSet(&job->rest, 1);
		SDL_DetachThread(job->thread);
		left = true;
	}
	/* What the books' reading found goes on the card, so that a shelf of
	 * large books left early is not read from its start again */
	shelf_keep(a);
	job = NULL;
	shelf_free(a);
	kept_free(&a->known);
	return left;
}

/* Covers that are open at once, more than any view shows: a shelf of
 * hundreds of books must not keep hundreds of covers. The one shown longest
 * ago gives its place, and is opened again when its book is next shown. */
#define COVERS_MOST 64

/* Room for one more open cover */
static void cover_room(reader *a)
{
	shelf_book *old = NULL;

	if (a->covers_open < COVERS_MOST)
		return;
	for (int i = 0; i < a->n_shelf; i++)
		if (a->shelf[i].cover && (!old || a->shelf[i].cover_shown < old->cover_shown))
			old = &a->shelf[i];
	if (old) {
		zy_image_close(old->cover);
		old->cover = NULL;
		old->cover_tried = 0;
		a->covers_open--;
	}
}

bool shelf_image(reader *a, unsigned id)
{
	for (int i = 0; id && i < a->n_shelf; i++) {
		shelf_book *b = &a->shelf[i];

		if (b->cover_id != id)
			continue;
		b->cover_id = 0;
		a->covers_coming--;
		b->cover_tried = 1;
		cover_room(a);
		/* (NULL for bytes that are no picture: the cloth card stays) */
		if ((b->cover = zy_image_take(a->app, id)) != NULL) {
			zy_image_size(b->cover, &b->cover_w, &b->cover_h);
			a->covers_open++;
		}
		a->redraw = true;
		return true;
	}
	return false;
}

/* A book's cover, opened when it is shown; NULL for none */
static zy_image *cover_of(reader *a, shelf_book *b)
{
	char path[1200];
	struct stat st;

	if (!b->has_cover)
		return NULL;
	b->cover_shown = ++a->cover_clock;
	if (b->cover_tried)
		return b->cover;
	if (b->has_cover == KEPT_COVER && (!cover_file(a, b, path, sizeof(path)) || stat(path, &st) != 0)) {
		/* The cache was emptied (Storage does): the book waits to be read
		 * again, which keeps its cover again. Where that did not bring it
		 * either, it is read from the book. */
		if (!b->cover_lost) {
			b->cover_lost = b->unread = true;
			a->shelf_said = false;
			b->has_cover = KEPT_NO_COVER;
			return NULL;
		}
		b->has_cover = KEPT_COVER_IN_BOOK;
	}
	if (b->has_cover == KEPT_COVER_IN_BOOK) {
		/* A cover too large to keep is in its book, and a book is not
		 * read in a drawing: the shelf's thread reads it, the library's
		 * decodes it, and the cloth card stands until it comes */
		if (!b->cover_wanted && !b->cover_id) {
			b->cover_wanted = true;
			a->shelf_said = false;
		}
		return NULL;
	}
	cover_room(a);
	b->cover_tried = 1;
	/* As large as the shelf shows one, and no larger kept in memory */
	b->cover = zy_image_open_file(a->app, path, 512);
	if (!b->cover) {
		kept_book *k = kept_find(&a->known, b->path);
		int w = 0, h = 0;

		/* A file whose head reads as a picture did not open for
		 * another reason (no memory, no texture): the cloth card for
		 * this run, and the file stays */
		if (zy_image_probe(a->app, path, &w, &h))
			return NULL;

		/* A kept cover that is no picture: the file goes, and the book
		 * is read once more for it, as for one that is gone. A cover
		 * that is no picture after that either is the book's own: it
		 * has none to show until its file changes. */
		remove(path);
		b->has_cover = KEPT_NO_COVER;
		b->cover_tried = 0;
		if (!b->cover_lost) {
			b->cover_lost = b->unread = true;
			a->shelf_said = false;
		} else if (k) {
			k->cover = KEPT_NO_COVER;
			a->known_changed = true;
		}
		return NULL;
	}
	zy_image_size(b->cover, &b->cover_w, &b->cover_h);
	a->covers_open++;
	return b->cover;
}

/* A book in a box h high, its foot's middle at (cx, foot): its cover in its
 * own shape, or a card the reader draws for a book with none */
static void draw_book(reader *a, shelf_book *b, int cx, int top, int h, bool focus, float fade)
{
	const zy_theme *th = zy_theme_of(a->app);
	zy_image *im = cover_of(a, b);
	int w = im && b->cover_h ? h * b->cover_w / b->cover_h : h * 2 / 3;

	if (w > h)
		w = h;
	if (focus)
		ui_lift(a, cx - w / 2, top, w, h, 6);
	if (b->other) {
		/* No book: a plain card with a folder drawn on it */
		int u = w / 10, fx = cx - 3 * u, fy = top + h / 2 - 2 * u;

		zy_fill_round(a->app, cx - w / 2, top, w, h, 6, th->edge);
		zy_fill_round(a->app, cx - w / 2 + 3, top + 3, w - 6, h - 6, 4, th->surface);
		zy_fill_round(a->app, fx, fy - u, 5 * u / 2, 2 * u, u / 3, th->text_dim);
		zy_fill_round(a->app, fx, fy, 6 * u, 4 * u, u / 3, th->text_dim);
		zy_fill_round(a->app, fx + u / 2, fy + u, 5 * u, 5 * u / 2, u / 4, th->surface);
	} else if (im) {
		zy_image_draw(im, cx - w / 2, top, w, h, ZY_IMAGE_SMOOTH);
	} else {
		/* A cloth card: a quiet color of its own from its name, the name
		 * on it, and the accent's short line under the name */
		static const zy_color cloth[6] = { { 86, 96, 110, 255 }, { 122, 106, 88, 255 }, { 74, 104, 92, 255 },
			{ 112, 84, 96, 255 }, { 92, 92, 120, 255 }, { 104, 110, 84, 255 } };
		unsigned hash = 0;
		zy_font *f = zy_font_open(a->app, NULL, (float)h * 0.085f, ZY_FONT_BOLD);
		zy_color paper = { 245, 244, 238, 255 };
		const char *t = b->title;
		size_t left = strlen(t);
		float y = (float)top + (float)h * 0.42f, line = (float)h * 0.105f;
		int lines = 0;

		for (const char *p = b->path; *p; p++)
			hash = hash * 31 + (unsigned char)*p;
		zy_fill_round(a->app, cx - w / 2, top, w, h, 6, cloth[hash % 6]);
		while (f && left && lines < 4) {
			size_t fit, took = zy_font_break(f, t, left, (float)w * 0.82f, &fit, NULL);

			if (!took)
				break;
			zy_font_draw(f, (float)(cx - w / 2) + (float)w * 0.09f, y, paper, t, fit);
			t += took;
			left -= took;
			y += line;
			lines++;
		}
		zy_fill_round(a->app, cx - w / 2 + w * 9 / 100, (int)(y - line * 0.55f), w * 14 / 100, h > 200 ? 4 : 2, 1, th->accent);
		zy_font_close(f);
	}
	if (b->bad) {
		/* It does not open: the warning's disc at its corner */
		int r = h > 200 ? 20 : 12;

		zy_fill_round(a->app, cx + w / 2 - 12 - 2 * r, top + 12, 2 * r, 2 * r, r, th->surface);
		zy_fill_round(a->app, cx + w / 2 - 12 - r - 2, top + 12 + r / 2, 4, r * 2 / 3, 2, th->warning);
		zy_fill_round(a->app, cx + w / 2 - 12 - r - 2, top + 12 + r * 4 / 3 + 2, 4, 4, 2, th->warning);
	}
	if (fade > 0)
		zy_fill_round(a->app, cx - w / 2 - 1, top - 1, w + 2, h + 2, 6, ui_fade(th->ground, fade));
}

/* The line under a book's name: who wrote it, and how far it is read */
static void fact(reader *a, shelf_book *b, int x, int y, int w)
{
	const zy_theme *th = zy_theme_of(a->app);
	book_state *st = store_find(&a->st, b->path);
	int permille = st ? st->permille : 0, after = 0, tw = 0;
	char words[32] = "";

	if (b->other) {
		/* (a line of words as long as the language makes it: it slides where the place is narrower) */
		zy_text_fit(a->app, ZY_TEXT_SUPPORT, x, y, w, th->text_dim, T("Read books kept in another folder"), ZY_FIT_SLIDE);
		return;
	}
	if (b->bad) {
		zy_text_fit(a->app, ZY_TEXT_SUPPORT, x, y, w, th->warning, T("Cannot be opened"), ZY_FIT_SLIDE);
		return;
	}
	/* What stands after the author has its room first, and the author's
	 * name the rest of the line's `w`: a long name ends in dots before the
	 * bar, and the bar is never past the line's end */
	if (permille >= 1000) {
		zy_text_size(a->app, ZY_TEXT_SUPPORT, T("Finished"), &tw, NULL);
		after = tw;
	} else if (permille > 0) {
		snprintf(words, sizeof(words), "%d%%", permille < 10 ? 1 : (permille + 5) / 10);
		zy_text_size(a->app, ZY_TEXT_SUPPORT, words, &tw, NULL);
		after = 142 + tw;
	}
	if (b->author[0]) {
		int room = w - (after ? after + 20 : 0);

		if (room > 420)
			room = 420;
		if (room > 40)
			x += zy_text_fit(a->app, ZY_TEXT_SUPPORT, x, y, room, th->text_dim, b->author, ZY_FIT_ELLIPSIS) + 20;
	}
	if (permille >= 1000) {
		zy_text(a->app, ZY_TEXT_SUPPORT, x, y, th->text_dim, T("Finished"));
	} else if (permille > 0) {
		zy_fill_round(a->app, x, y + 10, 128, ZY_BAR, ZY_BAR / 2, th->track);
		zy_fill_round(a->app, x, y + 10, 8 + 120 * permille / 1000, ZY_BAR, ZY_BAR / 2, th->accent_ink);
		zy_text(a->app, ZY_TEXT_SUPPORT, x + 142, y, th->text_dim, words);
	}
}

static const char *a_word(reader *a, shelf_book *b)
{
	book_state *st = store_find(&a->st, b->path);

	return b->other ? T("Choose") : b->bad ? T("Open") : st && st->permille > 0 && st->permille < 1000 ? T("Continue") : T("Read");
}

static void foot(reader *a)
{
	static const char *const next[VIEWS] = { "Grid", "List", "Covers" };
	zy_hint hints[4] = { { ZY_B, T("Apps") }, { ZY_START, T(next[a->st.set.view]) }, { ZY_Y, T("Sort") }, { ZY_X, zy_details_word(a->app) } };

	/* (the Other Folder card is no book: Details has no row for it) */
	zy_legend(a->app, hints, a->shelf[a->order[a->cursor]].other ? 3 : 4);
}

static void heading(reader *a)
{
	static const char *const by[SORTS] = { "", "By Title", "By Author" };
	char left[96], right[32];

	snprintf(left, sizeof(left), "%s%s%s", T("Books"), a->st.set.sort ? " / " : "", a->st.set.sort ? T(by[a->st.set.sort]) : "");
	/* The books are counted, the Other Folder card is not */
	right[0] = 0;
	if (a->cursor < shelf_books(a))
		snprintf(right, sizeof(right), "%d / %d", a->cursor + 1, shelf_books(a));
	ui_heading(a, left, right);
}

/* The name of the book in focus and its fact, at the left, and A's word */
static void band(reader *a, shelf_book *b, int name_mid)
{
	const zy_theme *th = zy_theme_of(a->app);
	const zy_screen *sc = zy_screen_of(a->app);

	ui_slide_face(a, ui_name_face(a), ZY_MARGIN, (float)name_mid + 13, (float)(sc->units_w - 2 * ZY_MARGIN - 260), th->text, b->title);
	fact(a, b, ZY_MARGIN, name_mid + 28, zy_screen_of(a->app)->units_w - 2 * ZY_MARGIN);
	ui_action(a, name_mid + 14, a_word(a, b));
}

/* Where the cover row stands, on its way to the cursor (move, 160 ms) */
static float row_at(reader *a)
{
	float t = (float)(zy_time(a->app) - a->glide_at) / (float)ZY_MS_MOVE;

	if (t >= 1 || a->glide_at == 0)
		return (float)a->cursor;
	return a->glide_from + ((float)a->cursor - a->glide_from) * zy_ease(ZY_MS_MOVE_CURVE, t);
}

bool shelf_moving(const reader *a)
{
	return a->glide_at && zy_time(a->app) - a->glide_at < (Uint32)ZY_MS_MOVE + 40;
}

static void covers(reader *a)
{
	/* The row's places: the book in focus, and each next one smaller,
	 * nearer and fainter (DESIGN.md 11.1's cover row) */
	static const float tall[5] = { 328, 264, 224, 196, 180 }, away[5] = { 0, 232, 396, 532, 650 }, faint[5] = { 0, 0.05f, 0.42f, 0.68f, 0.9f };
	const zy_screen *sc = zy_screen_of(a->app);
	float at = row_at(a);

	heading(a);
	/* The far ones first, so the near ones stand over them */
	for (int pass = 4; pass >= 0; pass--)
		for (int i = 0; i < a->n_shelf; i++) {
			float d = (float)i - at, far = d < 0 ? -d : d, part;
			int slot = (int)far;

			if (slot != pass || far > 3.6f || (far > 2.6f && sc->units_w < 1200))
				continue;
			part = far - (float)slot;
			{
				float h = tall[slot] + (tall[slot + 1] - tall[slot]) * part, x = away[slot] + (away[slot + 1] - away[slot]) * part;
				float f = faint[slot] + (faint[slot + 1] - faint[slot]) * part;

				draw_book(a, &a->shelf[a->order[i]], sc->units_w / 2 + (int)(d < 0 ? -x : x), 364 - (int)(h / 2), (int)h,
				          i == a->cursor && far < 0.5f, f);
			}
		}
	band(a, &a->shelf[a->order[a->cursor]], 566);
}

static int grid_across(reader *a)
{
	/* As many as the screen has room for, a cell 152 wide and 24 between two: 7 on a wide screen, 5 on 4:3, 4 on a square one */
	const int fit = (zy_screen_of(a->app)->units_w - 2 * 24 + 24) / (152 + 24);

	return fit > 7 ? 7 : fit < 1 ? 1 : fit;
}

static void grid(reader *a)
{
	const zy_screen *sc = zy_screen_of(a->app);
	int across = grid_across(a), cw = 152, ch = 228, x0 = (sc->units_w - (across * cw + (across - 1) * 24)) / 2;
	int row = a->cursor / across;

	if (row < a->grid_top)
		a->grid_top = row;
	if (row > a->grid_top + 1)
		a->grid_top = row - 1;
	for (int pass = 0; pass < 2; pass++)
		for (int i = 0; i < a->n_shelf; i++) {
			int r = i / across - a->grid_top, focus = i == a->cursor;

			if (r < 0 || r > 1 || focus != pass)
				continue;
			draw_book(a, &a->shelf[a->order[i]], x0 + (i % across) * (cw + 24) + cw / 2, 112 + r * (ch + 24) - (focus ? 8 : 0),
			          focus ? ch + 16 : ch, focus, 0);
		}
	band(a, &a->shelf[a->order[a->cursor]], 628);
}

static void list(reader *a)
{
	const zy_theme *th = zy_theme_of(a->app);
	const zy_screen *sc = zy_screen_of(a->app);
	int lw = sc->units_w > 1200 ? 620 : 448, bx = 40 + lw + 48, bw = sc->units_w - ZY_MARGIN - bx;
	shelf_book *b = &a->shelf[a->order[a->cursor]];

	heading(a);
	if (a->cursor < a->list_top)
		a->list_top = a->cursor;
	if (a->cursor > a->list_top + 7)
		a->list_top = a->cursor - 7;
	for (int k = 0; k < 8 && a->list_top + k < a->n_shelf; k++) {
		int i = a->list_top + k, y = 200 + k * 56;
		shelf_book *row = &a->shelf[a->order[i]];
		book_state *st = store_find(&a->st, row->path);
		char words[16] = "";

		if (i == a->cursor) {
			ui_lift(a, 40, y, lw, 56, ZY_RADIUS_ROW);
			zy_fill_round(a->app, 40, y, lw, 56, ZY_RADIUS_ROW, th->surface);
		}
		if (st && st->permille > 0 && st->permille < 1000)
			snprintf(words, sizeof(words), "%d%%", st->permille < 10 ? 1 : (st->permille + 5) / 10);
		if (i == a->cursor)
			ui_slide(a, ZY_TEXT_META, 64, y + 28 - ZY_TYPE_META * 2 / 5, lw - 48 - (words[0] ? 80 : 0), th->text, row->title);
		else
			zy_text_fit(a->app, ZY_TEXT_META, 64, y + 28 - ZY_TYPE_META * 2 / 5, lw - 48 - (words[0] ? 80 : 0), th->text_soft, row->title,
			            ZY_FIT_ELLIPSIS);
		if (words[0]) {
			int w = 0;

			zy_text_size(a->app, ZY_TEXT_SUPPORT, words, &w, NULL);
			zy_text(a->app, ZY_TEXT_SUPPORT, 40 + lw - 24 - w, y + 28 - ZY_TYPE_SUPPORT * 2 / 5, th->text_dim, words);
		}
	}
	draw_book(a, b, bx + bw / 2, 196, 300, true, 0);
	fact(a, b, bx, 520, bw);
	{
		const char *word = a_word(a, b);
		int w = 0;

		zy_text_size(a->app, ZY_TEXT_SUPPORT, word, &w, NULL);
		zy_glyph(a->app, ZY_A, bx + (bw - w - 54) / 2, 572, 40, true);
		zy_text(a->app, ZY_TEXT_SUPPORT, bx + (bw - w - 54) / 2 + 54, 592 - ZY_TYPE_SUPPORT * 2 / 5, th->text_soft, word);
	}
}

static void nothing(reader *a)
{
	const zy_theme *th = zy_theme_of(a->app);
	zy_hint hints[2] = { { ZY_B, T("Apps") }, { ZY_A, T("Other Folder") } };
	int y;

	ui_heading(a, T("Books"), "");
	y = 300 + ui_centered(a, ZY_TEXT_LABEL, 300, th->text, T("No Books Yet")) + 92 - ZY_LINE_LABEL;
	y += ui_centered(a, ZY_TEXT_META, y, th->text_soft, T("Put your books in the Books folder on the card.")) + 8;
	ui_centered(a, ZY_TEXT_META, y, th->text_soft, T("Or send them with File Transfer, into Books."));
	zy_legend(a->app, hints, zy_can_pick(a->app) ? 2 : 1);
}

void shelf_draw(reader *a)
{
	const zy_theme *th = zy_theme_of(a->app);
	const zy_screen *sc = zy_screen_of(a->app);
	static const char *const sorts[SORTS] = { "Recent", "Title", "Author" };

	SDL_SetRenderDrawColor(zy_renderer(a->app), th->ground.r, th->ground.g, th->ground.b, 255);
	SDL_RenderClear(zy_renderer(a->app));
	zy_statusbar(a->app);
	if (!shelf_books(a)) {
		nothing(a);
		return;
	}
	if (a->st.set.view == VIEW_GRID)
		grid(a);
	else if (a->st.set.view == VIEW_LIST)
		list(a);
	else
		covers(a);
	foot(a);
	if (a->sorting >= 0) {
		int x = (sc->units_w - ui_panel_w(a)) / 2, y = 176;

		zy_fill_round(a->app, 0, 0, sc->units_w, sc->units_h, 0, th->scrim);
		ui_panel(a, x, y, ui_panel_w(a), 124 + 3 * 72 + 30, T("Sort By"));
		for (int i = 0; i < SORTS; i++) {
			ui_row(a, x + 26, y + 124 + i * 72, ui_panel_w(a) - 52, T(sorts[i]), NULL, i == a->sorting);
			/* The one that is on: a dot at the row's end */
			if (i == a->st.set.sort)
				zy_fill_round(a->app, x + ui_panel_w(a) - 26 - 26 - 16, y + 124 + i * 72 + 28, 16, 16, 8,
				              i == a->sorting ? th->on_accent : th->accent_ink);
		}
	}
}

/* ---- A book's own page: X on the shelf ---- */

/* The four facts under the page's one action, between rules: each a small
 * name over its value. A cell is as wide as its words need, and what the
 * row has over that is shared out. Where the four do not fit one row (a
 * square screen, a language with long words) they stand in two rows of
 * two. Progress is measured by its widest value, Finished, so that the
 * places do not move when a book is marked as finished on this page. */
#define FACTS 4
#define FACTS_TOP 416
#define FACT_TALL 84
#define FACT_INSET 20   /* a cell's words from the rule at its left */
#define FACT_GAP 8      /* and from the next cell's rule */
typedef struct {
	const char *name[FACTS];
	char value[FACTS][32];
	int x[FACTS], y[FACTS], w[FACTS], rows;
} book_facts;

static void facts_of(reader *a, const shelf_book *b, int x, int w, book_facts *f)
{
	book_state *st = store_find(&a->st, b->path);
	int permille = st ? st->permille : 0, need[FACTS], all = 0, per, tw = 0;
	/* A page a minute and a half at this text's rate: about 1500 bytes of
	 * a book's file are a minute of reading */
	long minutes = a->about_text / 1500;
	char number[32];

	/* (words of their own: "Read" is also what A does, "Size" also the text's) */
	f->name[0] = T("Progress");
	f->name[1] = T("Length");
	f->name[2] = T("Format");
	f->name[3] = T("File Size");
	snprintf(f->value[0], sizeof(f->value[0]), "%s", permille >= 1000 ? T("Finished") : "");
	if (permille < 1000)
		snprintf(f->value[0], sizeof(f->value[0]), "%d%%", permille > 0 && permille < 10 ? 1 : (permille + 5) / 10);
	snprintf(number, sizeof(number), "%ld", minutes >= 60 ? (minutes + 30) / 60 : minutes < 1 ? 1 : minutes);
	ui_words(a, minutes >= 60 ? "{1} h" : "{1} min", number, NULL, f->value[1], sizeof(f->value[1]));
	snprintf(f->value[2], sizeof(f->value[2]), "%s", bk_book_kind(b->path));
	snprintf(f->value[3], sizeof(f->value[3]), "%.1f MB", (double)a->about_bytes / (1024.0 * 1024.0));
	for (int i = 0; i < FACTS; i++) {
		need[i] = 0;
		if (zy_text_size(a->app, ZY_TEXT_CHROME, f->name[i], &tw, NULL))
			need[i] = tw;
		if (zy_text_size(a->app, ZY_TEXT_META, f->value[i], &tw, NULL) && tw > need[i])
			need[i] = tw;
		if (!i && zy_text_size(a->app, ZY_TEXT_META, T("Finished"), &tw, NULL) && tw > need[i])
			need[i] = tw;
		need[i] += FACT_INSET + FACT_GAP;
		all += need[i];
	}
	f->rows = all <= w ? 1 : 2;
	per = FACTS / f->rows;
	for (int row = 0; row < f->rows; row++) {
		int took = 0, at = x, spare;

		for (int i = row * per; i < (row + 1) * per; i++)
			took += need[i];
		spare = w - took;
		for (int i = row * per; i < (row + 1) * per; i++) {
			/* (a row whose words are wider than it has cells of one width, and a value is cut with the sign) */
			f->w[i] = spare >= 0 ? need[i] + spare / per : w / per;
			f->x[i] = at;
			f->y[i] = FACTS_TOP + row * FACT_TALL;
			at += f->w[i];
		}
	}
}

static void info_open(reader *a)
{
	shelf_book *b = &a->shelf[a->order[a->cursor]];
	const zy_screen *sc = zy_screen_of(a->app);
	char path[1200], *about = NULL;
	struct stat st;
	bk_epub *e;

	free(a->about);
	a->about = NULL;
	a->about_bytes = a->about_text = 0;
	book_file(a, b->path, path, sizeof(path));
	if (stat(path, &st) == 0)
		a->about_bytes = (long)st.st_size;
	shelf_way(a);
	if ((e = open_book(a, path, NULL)) != NULL) {
		for (int i = 0; i < e->n_spine; i++) {
			int at = bk_zip_find(e->zip, e->items[e->spine[i]].path);

			a->about_text += at < 0 ? 0 : (long)bk_zip_size(e->zip, at);
		}
		about = dup(e->about);
		bk_epub_close(e);
	}
	/* What the book says of itself has the lines between the facts and the keys, three at most */
	if (about) {
		zy_hint hints[2] = { { ZY_B, T("Back") }, { ZY_X, zy_details_word(a->app) } };
		const int x = ZY_MARGIN + 256 + 40;
		book_facts f;
		int lines;

		facts_of(a, b, x, sc->units_w - x - ZY_MARGIN, &f);
		lines = (zy_legend_measure(a->app, hints, 2) - ZY_FOOT_GAP - (FACTS_TOP + f.rows * FACT_TALL + 24)) / ZY_LINE_META;
		if (lines > 0)
			a->about = ui_fit_lines(a, ZY_TEXT_META, about, sc->units_w - 2 * ZY_MARGIN, lines > 3 ? 3 : lines);
		free(about);
	}
}

/* For the checks: the rows the facts stand in, and how many of the four have a name or a value wider than its cell */
void info_say(reader *a)
{
	const int x = ZY_MARGIN + 256 + 40;
	book_facts f;
	int cut = 0, tw = 0;

	facts_of(a, &a->shelf[a->order[a->cursor]], x, zy_screen_of(a->app)->units_w - x - ZY_MARGIN, &f);
	for (int i = 0; i < FACTS; i++) {
		const int room = f.w[i] - (f.x[i] > x ? FACT_INSET : 0) - FACT_GAP;

		cut += (zy_text_size(a->app, ZY_TEXT_CHROME, f.name[i], &tw, NULL) && tw > room) ||
		       (zy_text_size(a->app, ZY_TEXT_META, f.value[i], &tw, NULL) && tw > room);
	}
	fprintf(stderr, "books: a book's page has its facts in %d rows, %d of them cut, and %s of the book's own words\n", f.rows, cut,
		a->about && a->about[0] ? "some" : "none");
}

void info_draw(reader *a)
{
	const zy_theme *th = zy_theme_of(a->app);
	const zy_screen *sc = zy_screen_of(a->app);
	shelf_book *b = &a->shelf[a->order[a->cursor]];
	int x = ZY_MARGIN + 256 + 40, w = sc->units_w - x - ZY_MARGIN, y;
	book_facts f;
	zy_hint hints[2] = { { ZY_B, T("Back") }, { ZY_X, zy_details_word(a->app) } };

	SDL_SetRenderDrawColor(zy_renderer(a->app), th->ground.r, th->ground.g, th->ground.b, 255);
	SDL_RenderClear(zy_renderer(a->app));
	zy_statusbar(a->app);
	draw_book(a, b, ZY_MARGIN + 128, 112, 384, true, 0);
	y = 108 + zy_text_box(a->app, ZY_TEXT_TITLE, x, 108, w, ZY_TEXT_LEFT | ZY_TEXT_MEASURE, th->text, b->title);
	if (y > 108 + 2 * ZY_LINE_TITLE) {
		/* A name longer than two lines slides on one */
		ui_slide(a, ZY_TEXT_TITLE, x, 108, w, th->text, b->title);
		y = 108 + ZY_LINE_TITLE;
	} else {
		zy_text_box(a->app, ZY_TEXT_TITLE, x, 108, w, ZY_TEXT_LEFT, th->text, b->title);
	}
	zy_text_fit(a->app, ZY_TEXT_META, x, y + 4, w, th->text_dim, b->author, ZY_FIT_ELLIPSIS);
	/* The one action: A reads */
	zy_fill_round(a->app, x, 328, 288, 72, ZY_RADIUS_ROW, th->accent);
	{
		const char *word = a_word(a, b);
		int tw = 0, gw = 0, gh = 0;

		zy_text_size(a->app, ZY_TEXT_MENU, word, &tw, NULL);
		zy_glyph_size(a->app, ZY_A, 40, &gw, &gh);
		zy_glyph(a->app, ZY_A, x + (288 - tw - gw - 14) / 2, 328 + 16, 40, false);
		zy_text(a->app, ZY_TEXT_MENU, x + (288 - tw - gw - 14) / 2 + gw + 14, 328 + 36 - ZY_TYPE_MENU * 2 / 5, th->on_accent, word);
	}
	/* The facts between rules */
	facts_of(a, b, x, w, &f);
	for (int row = 0; row <= f.rows; row++)
		zy_fill_round(a->app, x, FACTS_TOP + row * FACT_TALL, w, 2, 1, th->edge);
	for (int i = 0; i < FACTS; i++) {
		const int inset = f.x[i] > x ? FACT_INSET : 0;

		if (inset)
			zy_fill_round(a->app, f.x[i], f.y[i], 2, FACT_TALL, 1, th->edge);
		zy_text(a->app, ZY_TEXT_CHROME, f.x[i] + inset, f.y[i] + 10, th->text_dim, f.name[i]);
		zy_text_fit(a->app, ZY_TEXT_META, f.x[i] + inset, f.y[i] + 40, f.w[i] - inset - FACT_GAP, th->text, f.value[i], ZY_FIT_ELLIPSIS);
	}
	if (a->about && a->about[0])
		zy_text_box(a->app, ZY_TEXT_META, ZY_MARGIN, FACTS_TOP + f.rows * FACT_TALL + 24, sc->units_w - 2 * ZY_MARGIN, ZY_TEXT_LEFT, th->text_soft, a->about);
	zy_legend(a->app, hints, 2);
}

/* A book's file taken from the card, after the question. The book that is
 * open behind the shelf, if it is this one, is closed first. */
static void book_delete(reader *a, shelf_book *b)
{
	char words[400], path[1200];
	zy_question q = { .heading = T("Delete Book"), .words = words, .safe = T("Cancel"), .other = T("Delete"), .loses = true };

	ui_words(a, "Delete {1}? The file goes from the card. This cannot be undone.", b->title, NULL, words, sizeof(words));
	if (zy_ask(a->app, &q) != ZY_ANSWER_OTHER)
		return;
	book_file(a, b->path, path, sizeof(path));
	if (a->book_path && strcmp(a->book_path, b->path) == 0) {
		book_close(a);
		free(a->st.open);
		a->st.open = NULL;
	}
	if (remove(path) == 0) {
		int was = a->cursor;

		zy_popup(a->app, T("Deleted"));
		kept_drop(&a->known, b->path);
		a->known_changed = true;
		shelf_scan(a);
		/* The cursor stays where the book was: on the next one */
		a->cursor = was < a->n_shelf ? was : a->n_shelf ? a->n_shelf - 1 : 0;
	} else {
		zy_popup(a->app, T("It was not deleted. Check the card."));
	}
	a->screen = SCREEN_SHELF;
}

/* X on a book, on the shelf and on its own page: the system's Details menu for
 * it (zy_details). What marks a book or takes it away is a row there, never a
 * button of its own: its page (from the shelf), Finished with On or Off as
 * its value (as the system's Favorite has), and Delete. The Other Folder
 * card is no book and has no row: the SDK says so with its deny sound. */
static void book_details(reader *a)
{
	shelf_book *b = &a->shelf[a->order[a->cursor]];
	book_state *st = b->other ? NULL : store_find(&a->st, b->path);
	const char *rows[2], *values[2] = { NULL, NULL };
	zy_details_menu menu = { .heading = b->title, .rows = rows, .values = values };
	int about = -1, mark = -1, took;

	if (!b->other) {
		if (a->screen == SCREEN_SHELF && !b->bad)
			rows[about = menu.n++] = T("About This Book");
		if (!b->bad) {
			values[menu.n] = st && st->permille >= 1000 ? T("On") : T("Off");
			rows[mark = menu.n++] = T("Finished");
		}
		menu.flags = ZY_DETAILS_WITH_DELETE;
	}
	/* (it stands over the frame the renderer holds) */
	if (a->screen == SCREEN_INFO)
		info_draw(a);
	else
		shelf_draw(a);
	took = zy_details(a->app, &menu);
	/* (the menu showed the shelf under it) */
	a->shelf_shown = true;
	if (took == ZY_DETAILS_DELETE) {
		if (a->screen == SCREEN_INFO)
			info_draw(a);
		else
			shelf_draw(a);
		book_delete(a, b);
	} else if (about >= 0 && took == about) {
		info_open(a);
		a->screen = SCREEN_INFO;
	} else if (mark >= 0 && took == mark) {
		/* Finished, or not read at all: the reader's word against the
		 * book's own count. Made where there is none: a state never
		 * moves once made (store.c) */
		book_state *made;

		/* The book that is open behind the shelf, if it is this one, is
		 * closed first: the page it stands on is kept at every save, and
		 * would be kept over the mark */
		if (a->book_path && strcmp(a->book_path, b->path) == 0)
			book_close(a);
		made = store_book(&a->st, b->path);
		if (made) {
			made->permille = made->permille >= 1000 ? 0 : 1000;
			if (!made->permille)
				made->where = (place){ 0, 0, 0 };
		}
	}
}

void info_key(reader *a, zy_button_id button)
{
	shelf_book *b = &a->shelf[a->order[a->cursor]];
	bk_err why = BK_OK;

	if (button == ZY_B) {
		a->screen = SCREEN_SHELF;
		zy_sound(a->app, ZY_SOUND_BACK);
	} else if (button == ZY_A) {
		if (open_page(a, b, &why)) {
			opened(a, b);
		} else {
			not_opened(a, b, why);
		}
	} else if (button == ZY_X) {
		book_details(a);
	} else {
		ui_no_job(a, button);
	}
}

static void step(reader *a, int by, bool held)
{
	int to = a->cursor + by;

	/* The shelf goes round for a press; a held direction stops at its end
	 * and says so once (DESIGN.md 1) */
	if ((to < 0 || to >= a->n_shelf) && held) {
		if (!a->at_end)
			zy_sound(a->app, ZY_SOUND_EDGE);
		a->at_end = true;
		return;
	}
	a->at_end = false;
	if (to < 0 || to >= a->n_shelf)
		to = by > 0 ? 0 : a->n_shelf - 1;
	if (to == a->cursor) {
		zy_sound(a->app, ZY_SOUND_EDGE);
		return;
	}
	a->glide_from = row_at(a);
	a->glide_at = zy_time(a->app);
	a->cursor = to;
	zy_sound(a->app, ZY_SOUND_MOVE);
}

void shelf_key(reader *a, zy_button_id button, bool held)
{
	int view = a->st.set.view;

	a->shelf_touched = true;

	if (a->sorting >= 0) {
		if (button == ZY_UP || button == ZY_DOWN) {
			a->sorting = (a->sorting + (button == ZY_DOWN ? 1 : SORTS - 1)) % SORTS;
			zy_sound(a->app, ZY_SOUND_MOVE);
		} else if (button == ZY_A) {
			a->st.set.sort = a->sorting;
			a->sorting = -1;
			shelf_sort(a);
			a->cursor = a->grid_top = a->list_top = 0;
			a->glide_at = 0;
			zy_sound(a->app, ZY_SOUND_ACCEPT);
		} else if (button == ZY_B || button == ZY_Y) {
			a->sorting = -1;
			zy_sound(a->app, ZY_SOUND_BACK);
		}
		return;
	}
	if (button == ZY_B) {
		a->leave = true;
		zy_sound(a->app, ZY_SOUND_BACK);
		return;
	}
	if (!shelf_books(a)) {
		/* No book yet: A is the one thing to do, where there is a picker */
		if (button == ZY_A && zy_can_pick(a->app))
			pick(a);
		else
			ui_no_job(a, button);
		return;
	}
	if (button == ZY_START) {
		a->st.set.view = (view + 1) % VIEWS;
		a->glide_at = 0;
		zy_sound(a->app, ZY_SOUND_ACCEPT);
	} else if (button == ZY_Y) {
		a->sorting = a->st.set.sort;
		zy_sound(a->app, ZY_SOUND_ACCEPT);
	} else if (button == ZY_A) {
		shelf_book *b = &a->shelf[a->order[a->cursor]];
		bk_err why = BK_OK;

		if (b->other) {
			pick(a);
		} else if (open_page(a, b, &why)) {
			opened(a, b);
		} else {
			not_opened(a, b, why);
		}
	} else if (view == VIEW_COVERS && (button == ZY_LEFT || button == ZY_RIGHT)) {
		step(a, button == ZY_LEFT ? -1 : 1, held);
	} else if (view == VIEW_LIST && (button == ZY_UP || button == ZY_DOWN)) {
		step(a, button == ZY_UP ? -1 : 1, held);
	} else if (view == VIEW_GRID && (button == ZY_LEFT || button == ZY_RIGHT || button == ZY_UP || button == ZY_DOWN)) {
		int across = grid_across(a), to = a->cursor + (button == ZY_LEFT ? -1 : button == ZY_RIGHT ? 1 : button == ZY_UP ? -across : across);

		if (to >= a->n_shelf && button == ZY_DOWN && a->cursor / across < (a->n_shelf - 1) / across)
			to = a->n_shelf - 1;
		if (to < 0 || to >= a->n_shelf) {
			zy_sound(a->app, ZY_SOUND_EDGE);
		} else {
			a->cursor = to;
			zy_sound(a->app, ZY_SOUND_MOVE);
		}
	} else if (button == ZY_X) {
		book_details(a);
	}
}
