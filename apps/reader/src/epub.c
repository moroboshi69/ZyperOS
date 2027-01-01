/* SPDX-License-Identifier: MIT */
/* epub.c: an EPUB's container, package, navigation file and NCX (epub.h),
 * read with the reader's own tokens (markup.h) from its own unzip. */
#include "epub.h"

#include <stdlib.h>
#include <string.h>

#include "markup.h"

#define CONTAINER_MOST (256u << 10)
#define PACKAGE_MOST (8u << 20)
#define PAGE_MOST (32u << 20)
#define ITEMS_MOST 20000
#define NAV_MOST 20000

static char *dup_n(const char *s, size_t n)
{
	char *out = malloc(n + 1);

	if (out) {
		memcpy(out, s, n);
		out[n] = 0;
	}
	return out;
}

static int hex(int c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

/* What is after a "#", its entities already read: folded, with no space at
 * either end, as the ids it is compared with are */
static char *part_copy(const char *text, size_t n)
{
	char *out = malloc(n + 1);
	size_t w;

	if (!out)
		return NULL;
	w = bk_markup_decode(text, n, 1, 1, out);
	if (w && out[w - 1] == ' ')
		out[--w] = 0;
	if (out[0] == ' ')
		memmove(out, out + 1, w);
	return out;
}

char *bk_epub_path(const char *dir, const char *href, size_t href_n, char **part)
{
	size_t dir_n = strlen(dir), w, from = 0, path_n;
	const char *hash;
	char *text = malloc(href_n + 1), *out = malloc(dir_n + href_n + 2);

	if (part)
		*part = NULL;
	if (!text || !out)
		goto none;
	/* Entities first (an href is an attribute, and "&#233;" has a "#" of
	 * its own), then the part, then the path's %XX escapes */
	w = bk_markup_decode(href, href_n, 0, 0, text);
	hash = memchr(text, '#', w);
	if (part) {
		*part = hash ? part_copy(hash + 1, w - (size_t)(hash + 1 - text)) : dup_n("", 0);
		if (!*part)
			goto none;
	}
	if (hash)
		w = (size_t)(hash - text);
	/* A path from the top ("/x") leaves the folder; any other is in it */
	memcpy(out, dir, dir_n);
	if (w && text[0] == '/')
		dir_n = 0;
	path_n = dir_n;
	for (size_t i = 0; i < w; i++) {
		int hi, lo;

		if (text[i] == '%' && i + 2 < w && (hi = hex((unsigned char)text[i + 1])) >= 0
		    && (lo = hex((unsigned char)text[i + 2])) >= 0 && (hi || lo)) {
			out[path_n++] = (char)(hi << 4 | lo);
			i += 2;
		} else {
			out[path_n++] = text[i] == '\\' ? '/' : text[i];
		}
	}
	out[path_n] = 0;
	free(text);
	/* Work out "." and "..", a name at a time, in place */
	w = 0;
	while (from <= path_n) {
		size_t to = from;

		while (to < path_n && out[to] != '/')
			to++;
		if (to - from == 2 && out[from] == '.' && out[from + 1] == '.') {
			/* Up one name, and never above the top */
			while (w && out[w - 1] == '/')
				w--;
			while (w && out[w - 1] != '/')
				w--;
		} else if (to > from && !(to - from == 1 && out[from] == '.')) {
			memmove(out + w, out + from, to - from);
			w += to - from;
			if (to < path_n)
				out[w++] = '/';
		}
		from = to + 1;
	}
	while (w && out[w - 1] == '/' && path_n && out[path_n - 1] != '/')
		w--;
	out[w] = 0;
	return out;
none:
	free(text);
	free(out);
	if (part) {
		free(*part);
		*part = NULL;
	}
	return NULL;
}

/* The folder a path is in, with its "/": "OEBPS/content.opf" is in "OEBPS/" */
static char *folder_of(const char *path)
{
	const char *slash = strrchr(path, '/');

	return dup_n(path, slash ? (size_t)(slash + 1 - path) : 0);
}

static char *attr_copy(const bk_token *t, const char *name)
{
	const bk_attr *a = bk_attr_get(t, name);

	return a && a->value ? bk_markup_copy(a->value, a->value_n) : dup_n("", 0);
}

/* Whether a list of words with spaces between them has `word` */
static int has_word(const char *list, const char *word)
{
	size_t n = strlen(word);

	for (const char *p = list; (p = strstr(p, word)) != NULL; p += n)
		if ((p == list || p[-1] == ' ') && (p[n] == 0 || p[n] == ' '))
			return 1;
	return 0;
}

/* The list's ids in order, each with the item it names: a package may have
 * thousands of files and as many places in its order, and each place is
 * looked up here and not along the list */
typedef struct {
	const char *id;
	int item;
} id_entry;

static int id_order(const void *a, const void *b)
{
	const id_entry *x = a, *y = b;
	int d = strcmp(x->id, y->id);

	return d ? d : (x->item > y->item) - (x->item < y->item);
}

static int id_find(const void *id, const void *entry)
{
	return strcmp(id, ((const id_entry *)entry)->id);
}

/* The ids of the book's items from malloc, their count in *n: the first
 * item in the list has an id that two share, and an item with none is not
 * in it. NULL with no memory. */
static id_entry *ids_make(const bk_epub *b, int *n)
{
	id_entry *ids = malloc(((size_t)b->n_items + 1) * sizeof(*ids));
	int all = 0, kept = 0;

	if (!ids)
		return NULL;
	for (int i = 0; i < b->n_items; i++)
		if (b->items[i].id[0])
			ids[all++] = (id_entry){ b->items[i].id, i };
	qsort(ids, (size_t)all, sizeof(*ids), id_order);
	for (int i = 0; i < all; i++)
		if (!kept || strcmp(ids[kept - 1].id, ids[i].id) != 0)
			ids[kept++] = ids[i];
	*n = kept;
	return ids;
}

static int item_by_id(const id_entry *ids, int n, const char *id)
{
	const id_entry *at = bsearch(id, ids, (size_t)n, sizeof(*ids), id_find);

	return at ? at->item : -1;
}

/* Room for one more in a list of `n`: it doubles as it fills, so a long
 * list is not copied again for each entry. NULL with no memory, and the
 * list is then as it was. */
static void *room_for_one(void *list, int n, size_t each)
{
	if (n & (n - 1))
		return list;    /* not full: its room is the next power of two */
	return realloc(list, (n ? (size_t)n * 2 : 1) * each);
}

/* Take the text up to the close of the tag just read as one string, the
 * tags inside it read past: "<dc:title>A <i>B</i></dc:title>" is "A B".
 * A tag that is never closed, or not within what a title can be, gives the
 * text right after it and nothing is read past: a careless file's
 * "<title>A<creator>B" is "A", and the creator is still to come. NULL with
 * no memory. */
#define FIELD_TOKENS 64

static char *text_until_close(bk_markup *m, const bk_token *open)
{
	bk_markup start = *m;
	char *all = dup_n("", 0);
	size_t all_n = 0;
	bk_token t;
	int depth = 1, tokens = 0;

	while (all && depth > 0) {
		if (!bk_markup_next(m, &t) || ++tokens > FIELD_TOKENS) {
			/* No close: back to the start, for the text right there,
			 * and that is the end of it whatever the next token is */
			char *first;

			*m = start;
			free(all);
			if (bk_markup_next(m, &t) && t.kind == BK_TOK_TEXT)
				return bk_markup_copy(t.text, t.text_n);
			*m = start;
			first = dup_n("", 0);
			return first;
		}
		if (t.kind == BK_TOK_OPEN && !t.closed && t.name_n == open->name_n
		    && memcmp(t.name, open->name, t.name_n) == 0) {
			depth++;
		} else if (t.kind == BK_TOK_CLOSE && t.name_n == open->name_n
		           && memcmp(t.name, open->name, t.name_n) == 0) {
			depth--;
		} else if (t.kind == BK_TOK_TEXT) {
			char *more = realloc(all, all_n + t.text_n + 1);

			if (!more) {
				free(all);
				all = NULL;
				break;
			}
			all = more;
			memcpy(all + all_n, t.text, t.text_n);
			all_n += t.text_n;
			all[all_n] = 0;
		}
	}
	if (all) {
		char *clean = bk_markup_copy(all, all_n);

		free(all);
		all = clean;
	}
	return all;
}

/* The package: who the book is, its files, their order */
static bk_err read_package(bk_epub *b, const char *dir, const char *text, size_t n)
{
	bk_markup m;
	bk_token t;
	char *cover_id = NULL, *ncx_id = NULL, **spine_ids = NULL;
	id_entry *ids = NULL;
	int n_spine_ids = 0, n_ids = 0, in_meta = 0, cover_item = -1;
	bk_err e = BK_OK;

	bk_markup_start(&m, text, n);
	while (e == BK_OK && bk_markup_next(&m, &t)) {
		if (t.kind == BK_TOK_CLOSE) {
			if (bk_name_is(t.name, t.name_n, "metadata"))
				in_meta = 0;
			continue;
		}
		if (t.kind != BK_TOK_OPEN)
			continue;
		if (bk_name_is(t.name, t.name_n, "metadata")) {
			in_meta = !t.closed;
		} else if (in_meta && !t.closed && (bk_name_is(t.name, t.name_n, "title")
		           || bk_name_is(t.name, t.name_n, "creator") || bk_name_is(t.name, t.name_n, "language")
		           || bk_name_is(t.name, t.name_n, "description"))) {
			/* The first of each is the book's; a second title is a subtitle */
			char **into = bk_name_is(t.name, t.name_n, "title") ? &b->title
			            : bk_name_is(t.name, t.name_n, "creator") ? &b->author
			            : bk_name_is(t.name, t.name_n, "language") ? &b->language : &b->about;
			char *got = text_until_close(&m, &t);

			if (!got)
				e = BK_NO_MEMORY;
			else if (!*into && got[0])
				*into = got;
			else
				free(got);
		} else if (bk_name_is(t.name, t.name_n, "meta")) {
			const bk_attr *name = bk_attr_get(&t, "name");

			if (name && name->value && bk_name_is(name->value, name->value_n, "cover") && !cover_id
			    && !(cover_id = attr_copy(&t, "content")))
				e = BK_NO_MEMORY;
		} else if (bk_name_is(t.name, t.name_n, "item") && b->n_items < ITEMS_MOST) {
			const bk_attr *href = bk_attr_get(&t, "href");
			bk_item *more, it = { 0 };
			char *props;

			if (!href || !href->value || !href->value_n)
				continue;
			it.id = attr_copy(&t, "id");
			it.type = attr_copy(&t, "media-type");
			it.path = bk_epub_path(dir, href->value, href->value_n, NULL);
			props = attr_copy(&t, "properties");
			more = room_for_one(b->items, b->n_items, sizeof(*more));
			if (!it.id || !it.type || !it.path || !props || !more) {
				free(it.id);
				free(it.type);
				free(it.path);
				free(props);
				if (more)
					b->items = more;
				e = BK_NO_MEMORY;
				continue;
			}
			b->items = more;
			if (has_word(props, "nav") && b->nav < 0)
				b->nav = b->n_items;
			if (has_word(props, "cover-image") && cover_item < 0)
				cover_item = b->n_items;
			if (strcmp(it.type, "application/x-dtbncx+xml") == 0 && b->ncx < 0)
				b->ncx = b->n_items;
			free(props);
			b->items[b->n_items++] = it;
		} else if (bk_name_is(t.name, t.name_n, "spine")) {
			const bk_attr *dirn = bk_attr_get(&t, "page-progression-direction");

			if (dirn && dirn->value && bk_name_is(dirn->value, dirn->value_n, "rtl"))
				b->right_to_left = 1;
			if (!ncx_id && !(ncx_id = attr_copy(&t, "toc")))
				e = BK_NO_MEMORY;
		} else if (bk_name_is(t.name, t.name_n, "itemref") && n_spine_ids < ITEMS_MOST) {
			char **more = room_for_one(spine_ids, n_spine_ids, sizeof(*more));
			char *id = attr_copy(&t, "idref");

			if (more)
				spine_ids = more;
			if (!more || !id) {
				free(id);
				e = BK_NO_MEMORY;
			} else {
				spine_ids[n_spine_ids++] = id;
			}
		}
	}
	/* The order: each name the spine gives that the list has. A package
	 * with no spine that holds is read in its list's order. */
	if (e == BK_OK && b->n_items) {
		b->spine = malloc((size_t)(n_spine_ids + b->n_items) * sizeof(*b->spine));
		ids = ids_make(b, &n_ids);
		if (!b->spine || !ids)
			e = BK_NO_MEMORY;
	}
	if (e == BK_OK && b->spine) {
		for (int i = 0; i < n_spine_ids; i++) {
			int it = item_by_id(ids, n_ids, spine_ids[i]);

			if (it >= 0)
				b->spine[b->n_spine++] = it;
		}
		if (!b->n_spine)
			for (int i = 0; i < b->n_items; i++)
				if (strstr(b->items[i].type, "html"))
					b->spine[b->n_spine++] = i;
		if (ncx_id && item_by_id(ids, n_ids, ncx_id) >= 0)
			b->ncx = item_by_id(ids, n_ids, ncx_id);
		/* The cover: EPUB 3's mark, EPUB 2's meta, then a picture named so */
		if (cover_item < 0 && cover_id)
			cover_item = item_by_id(ids, n_ids, cover_id);
		for (int i = 0; i < b->n_items && cover_item < 0; i++)
			if (strncmp(b->items[i].type, "image/", 6) == 0
			    && (strstr(b->items[i].id, "cover") || strstr(b->items[i].path, "cover")))
				cover_item = i;
		if (cover_item >= 0 && strncmp(b->items[cover_item].type, "image/", 6) == 0)
			b->cover = cover_item;
	}
	for (int i = 0; i < n_spine_ids; i++)
		free(spine_ids[i]);
	free(spine_ids);
	free(ids);
	free(cover_id);
	free(ncx_id);
	return e;
}

static bk_err nav_add(bk_epub *b, const char *dir, char *title, const bk_attr *href, int depth)
{
	bk_nav *more, nv = { .title = title, .depth = depth < 0 ? 0 : depth > 8 ? 8 : depth };

	if (!title)
		return BK_NO_MEMORY;
	if (!title[0] || !href || !href->value || b->n_toc >= NAV_MOST) {
		free(title);
		return BK_OK;
	}
	nv.path = bk_epub_path(dir, href->value, href->value_n, &nv.part);
	more = room_for_one(b->toc, b->n_toc, sizeof(*more));
	if (more)
		b->toc = more;
	if (!nv.path || !more) {
		free(nv.title);
		free(nv.path);
		free(nv.part);
		return BK_NO_MEMORY;
	}
	b->toc[b->n_toc++] = nv;
	return BK_OK;
}

/* EPUB 3: the <nav> whose type is "toc" (the first, where none says so),
 * its lists inside lists, a link an entry */
static bk_err read_nav(bk_epub *b, const char *dir, const char *text, size_t n)
{
	bk_err e = BK_OK;

	for (int pass = 0; pass < 2 && e == BK_OK && !b->n_toc; pass++) {
		bk_markup m;
		bk_token t;
		int inside = 0, lists = 0;

		bk_markup_start(&m, text, n);
		while (e == BK_OK && bk_markup_next(&m, &t)) {
			if (t.kind == BK_TOK_OPEN && bk_name_is(t.name, t.name_n, "nav")) {
				const bk_attr *type = bk_attr_get(&t, "type");
				char *words = type && type->value ? bk_markup_copy(type->value, type->value_n) : NULL;

				/* The second pass takes any nav: a book with none marked */
				inside = pass == 1 || (words && has_word(words, "toc"));
				lists = 0;
				free(words);
			} else if (t.kind == BK_TOK_CLOSE && bk_name_is(t.name, t.name_n, "nav")) {
				if (inside && b->n_toc)
					break;
				inside = 0;
			} else if (!inside) {
				continue;
			} else if (t.kind == BK_TOK_OPEN && bk_name_is(t.name, t.name_n, "ol")) {
				lists++;
			} else if (t.kind == BK_TOK_CLOSE && bk_name_is(t.name, t.name_n, "ol")) {
				if (lists)
					lists--;
			} else if (t.kind == BK_TOK_OPEN && !t.closed && bk_name_is(t.name, t.name_n, "a")) {
				bk_token a = t;

				e = nav_add(b, dir, text_until_close(&m, &a), bk_attr_get(&a, "href"), lists - 1);
			}
		}
	}
	return e;
}

/* EPUB 2: the NCX's navMap, a navPoint inside a navPoint, each with a
 * label's text and a content's src */
static bk_err read_ncx(bk_epub *b, const char *dir, const char *text, size_t n)
{
	bk_markup m;
	bk_token t;
	char *label = NULL;
	int depth = 0, inside = 0, in_label = 0, label_depth = 0;
	bk_err e = BK_OK;

	bk_markup_start(&m, text, n);
	while (e == BK_OK && bk_markup_next(&m, &t)) {
		if (t.kind == BK_TOK_TEXT)
			continue;
		if (bk_name_is(t.name, t.name_n, "navMap")) {
			inside = t.kind == BK_TOK_OPEN && !t.closed;
		} else if (!inside) {
			continue;
		} else if (bk_name_is(t.name, t.name_n, "navPoint")) {
			if (t.kind == BK_TOK_OPEN && !t.closed)
				depth++;
			else if (t.kind == BK_TOK_CLOSE && depth)
				depth--;
		} else if (bk_name_is(t.name, t.name_n, "navLabel")) {
			in_label = t.kind == BK_TOK_OPEN && !t.closed;
		} else if (in_label && t.kind == BK_TOK_OPEN && !t.closed && bk_name_is(t.name, t.name_n, "text")) {
			free(label);
			label = text_until_close(&m, &t);
			label_depth = depth;
			if (!label)
				e = BK_NO_MEMORY;
		} else if (t.kind == BK_TOK_OPEN && bk_name_is(t.name, t.name_n, "content") && label
		           && label_depth == depth) {
			e = nav_add(b, dir, label, bk_attr_get(&t, "src"), depth - 1);
			label = NULL;
		}
	}
	free(label);
	return e;
}

static bk_epub *epub_new(void)
{
	bk_epub *b = calloc(1, sizeof(*b));

	if (b)
		b->cover = b->nav = b->ncx = -1;
	return b;
}

/* "" for what the book does not say, so no part asks whether it is NULL */
static bk_err fill_blanks(bk_epub *b)
{
	char **each[] = { &b->title, &b->author, &b->language, &b->about };

	for (size_t i = 0; i < sizeof(each) / sizeof(each[0]); i++)
		if (!*each[i] && !(*each[i] = dup_n("", 0)))
			return BK_NO_MEMORY;
	return BK_OK;
}

bk_epub *bk_epub_from_parts(const char *dir, const char *package, size_t package_n,
                            const char *nav, size_t nav_n, const char *ncx, size_t ncx_n)
{
	bk_epub *b = epub_new();
	bk_err e;

	if (!b)
		return NULL;
	e = read_package(b, dir, package, package_n);
	if (e == BK_OK && nav)
		e = read_nav(b, dir, nav, nav_n);
	if (e == BK_OK && !b->n_toc && ncx)
		e = read_ncx(b, dir, ncx, ncx_n);
	if (e == BK_OK)
		e = fill_blanks(b);
	if (e != BK_OK) {
		bk_epub_close(b);
		return NULL;
	}
	return b;
}

/* A file of the archive as UTF-8, whatever it was written in */
static char *zip_text(bk_zip *z, int i, size_t most, size_t *n, bk_err *why)
{
	size_t raw_n;
	void *raw = bk_zip_read(z, i, most, &raw_n, why);
	char *text;

	if (!raw)
		return NULL;
	text = bk_to_utf8(raw, raw_n, n);
	free(raw);
	if (!text && why)
		*why = BK_NO_MEMORY;
	return text;
}

/* Whether the archive's encryption list locks more than fonts. The two
 * ways a font is scrambled are named; every other method is a lock. -1
 * where there is no memory to read a method's name: that says nothing of
 * the book. */
static int is_locked(const char *text, size_t n)
{
	bk_markup m;
	bk_token t;

	bk_markup_start(&m, text, n);
	while (bk_markup_next(&m, &t)) {
		const bk_attr *a;
		char *how;
		int font;

		if (t.kind != BK_TOK_OPEN || !bk_name_is(t.name, t.name_n, "EncryptionMethod"))
			continue;
		a = bk_attr_get(&t, "Algorithm");
		how = a && a->value ? bk_markup_copy(a->value, a->value_n) : NULL;
		if (a && a->value && !how)
			return -1;
		font = how && (strstr(how, "idpf.org/2008/embedding") || strstr(how, "ns.adobe.com/pdf/enc#RC"));
		free(how);
		if (!font)
			return 1;
	}
	return 0;
}

bk_epub *bk_epub_open(const char *path, bk_err *why)
{
	bk_err e = BK_OK;
	bk_zip *z = bk_zip_open(path, &e);

	if (why)
		*why = e;
	return bk_epub_open_zip(z, why);
}

bk_epub *bk_epub_open_zip(bk_zip *z, bk_err *why)
{
	bk_err e = z ? BK_OK : why && *why != BK_OK ? *why : BK_NO_FILE;
	bk_epub *b = NULL;
	char *text = NULL, *package = NULL, *dir = NULL;
	size_t n = 0;
	int i;

	if (!z)
		goto done;
	/* A zip with no container is some other zip */
	i = bk_zip_find(z, "META-INF/container.xml");
	if (i < 0) {
		e = BK_NOT_A_BOOK;
		goto done;
	}
	if (!(text = zip_text(z, i, CONTAINER_MOST, &n, &e)))
		goto done;
	{
		bk_markup m;
		bk_token t;

		bk_markup_start(&m, text, n);
		while (!package && bk_markup_next(&m, &t)) {
			const bk_attr *full = t.kind == BK_TOK_OPEN && bk_name_is(t.name, t.name_n, "rootfile")
			                      ? bk_attr_get(&t, "full-path") : NULL;

			if (full && full->value && full->value_n
			    && !(package = bk_epub_path("", full->value, full->value_n, NULL))) {
				e = BK_NO_MEMORY;
				goto done;
			}
		}
	}
	free(text);
	text = NULL;
	if (!package || (i = bk_zip_find(z, package)) < 0) {
		e = BK_DAMAGED;
		goto done;
	}
	i = bk_zip_find(z, "META-INF/encryption.xml");
	if (i >= 0) {
		int locked;

		if (!(text = zip_text(z, i, CONTAINER_MOST, &n, &e)))
			goto done;
		locked = is_locked(text, n);
		free(text);
		text = NULL;
		if (locked) {
			e = locked < 0 ? BK_NO_MEMORY : BK_LOCKED;
			goto done;
		}
	}
	if (!(text = zip_text(z, bk_zip_find(z, package), PACKAGE_MOST, &n, &e)))
		goto done;
	if (!(dir = folder_of(package)) || !(b = epub_new())) {
		e = BK_NO_MEMORY;
		goto done;
	}
	e = read_package(b, dir, text, n);
	free(text);
	text = NULL;
	if (e == BK_OK && !b->n_spine)
		e = BK_DAMAGED;
	/* The contents. A book whose contents file does not open, or is not
	 * there, is still a book: it is read with no contents. */
	for (int pass = 0; pass < 2 && e == BK_OK && !b->n_toc; pass++) {
		int item = pass ? b->ncx : b->nav, at;
		char *in;
		bk_err part = BK_OK;

		if (item < 0 || (at = bk_zip_find(z, b->items[item].path)) < 0)
			continue;
		text = zip_text(z, at, PACKAGE_MOST, &n, &part);
		if (!text) {
			if (part == BK_READ || part == BK_NO_MEMORY)
				e = part;
			continue;
		}
		in = folder_of(b->items[item].path);
		e = !in ? BK_NO_MEMORY : pass ? read_ncx(b, in, text, n) : read_nav(b, in, text, n);
		free(in);
		free(text);
		text = NULL;
	}
	if (e == BK_OK)
		e = fill_blanks(b);
done:
	free(text);
	free(package);
	free(dir);
	if (why)
		*why = e;
	if (e != BK_OK) {
		bk_epub_close(b);
		bk_zip_close(z);
		return NULL;
	}
	b->zip = z;
	return b;
}

void bk_epub_close(bk_epub *b)
{
	if (!b)
		return;
	for (int i = 0; i < b->n_items; i++) {
		free(b->items[i].id);
		free(b->items[i].path);
		free(b->items[i].type);
	}
	for (int i = 0; i < b->n_toc; i++) {
		free(b->toc[i].title);
		free(b->toc[i].path);
		free(b->toc[i].part);
	}
	free(b->items);
	free(b->spine);
	free(b->toc);
	free(b->title);
	free(b->author);
	free(b->language);
	free(b->about);
	bk_zip_close(b->zip);
	free(b);
}

char *bk_epub_text(bk_epub *b, int i, size_t *n, bk_err *why)
{
	int at;

	if (n)
		*n = 0;
	if (!b || !b->zip || i < 0 || i >= b->n_spine
	    || (at = bk_zip_find(b->zip, b->items[b->spine[i]].path)) < 0) {
		if (why)
			*why = b && b->zip && i >= 0 && i < b->n_spine ? BK_DAMAGED : BK_NO_FILE;
		return NULL;
	}
	return zip_text(b->zip, at, PAGE_MOST, n, why);
}
