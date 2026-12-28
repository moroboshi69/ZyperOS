/* SPDX-License-Identifier: MIT */
#include "other.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "markup.h"
#include "unzip.h"

/* A file larger than this is no book. A text or a page is read whole and
 * made into pages in memory, and what is not UTF-8 is three times its size
 * as UTF-8: 8 MB is three times the longest novels. A FictionBook has its
 * pictures inside it as base64, so it may be larger. */
#define TEXT_MOST (8u << 20)
#define FILE_MOST (16u << 20)
/* The most one piece of what is made here grows to (a part, the archive):
 * a file of nothing but signs to write out would be many times its size */
#define BYTES_MOST ((size_t)64 << 20)
#define PART_BYTES (48u << 10)  /* a part of a plain text ends at the paragraph that passes this */
#define PARTS_MOST 2000

enum { KIND_EPUB, KIND_TXT, KIND_HTML, KIND_FB2, KIND_FB2_ZIP, KIND_NONE };

static int kind_of(const char *name)
{
	static const struct { const char *end; int kind; } ends[] = { { ".epub", KIND_EPUB }, { ".txt", KIND_TXT },
		{ ".html", KIND_HTML }, { ".htm", KIND_HTML }, { ".xhtml", KIND_HTML }, { ".fb2", KIND_FB2 }, { ".fb2.zip", KIND_FB2_ZIP } };
	size_t n = strlen(name);

	for (size_t i = 0; i < sizeof(ends) / sizeof(ends[0]); i++) {
		size_t e = strlen(ends[i].end);

		if (n > e && strcasecmp(name + n - e, ends[i].end) == 0)
			return ends[i].kind;
	}
	return KIND_NONE;
}

int bk_book_name(const char *name)
{
	return kind_of(name) != KIND_NONE;
}

const char *bk_book_kind(const char *name)
{
	static const char *const words[] = { "EPUB", "TXT", "HTML", "FB2", "FB2", "" };

	return words[kind_of(name)];
}

/* ---- Bytes that grow ---- */

typedef struct {
	unsigned char *b;
	size_t n, room;
	int failed;
} bytes;

/* Where this thread's reading is asked to give way (bk_book_open_stop), or
 * NULL: nothing grows after that, and the long walks end */
static __thread const volatile int *stop_at;

static int stopped(void)
{
	return stop_at && *stop_at;
}

static void put(bytes *o, const void *p, size_t n)
{
	if (o->failed)
		return;
	if (stopped()) {
		o->failed = 1;
		return;
	}
	if (n > o->room - o->n) {
		size_t room = o->room ? o->room : 4096;
		unsigned char *more;

		if (n > BYTES_MOST || o->n > BYTES_MOST - n) {
			o->failed = 1;
			return;
		}
		while (n > room - o->n) {
			if (room > SIZE_MAX / 2) {
				o->failed = 1;
				return;
			}
			room *= 2;
		}
		if (!(more = realloc(o->b, room))) {
			o->failed = 1;
			return;
		}
		o->b = more;
		o->room = room;
	}
	memcpy(o->b + o->n, p, n);
	o->n += n;
}

static void puts_(bytes *o, const char *text)
{
	put(o, text, strlen(text));
}

static void put16(bytes *o, unsigned v)
{
	unsigned char b[2] = { (unsigned char)v, (unsigned char)(v >> 8) };

	put(o, b, 2);
}

static void put32(bytes *o, uint32_t v)
{
	unsigned char b[4] = { (unsigned char)v, (unsigned char)(v >> 8), (unsigned char)(v >> 16), (unsigned char)(v >> 24) };

	put(o, b, 4);
}

/* Text as a page's: the three signs a page reads as its own written out
 * (a quote is one only inside a tag, and no text goes there), and no
 * control character but a space for a tab */
static void put_text(bytes *o, const char *text, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		unsigned char c = (unsigned char)text[i];

		if (c == '&')
			puts_(o, "&amp;");
		else if (c == '<')
			puts_(o, "&lt;");
		else if (c == '>')
			puts_(o, "&gt;");
		else if (c == '\t')
			put(o, " ", 1);
		else if (c >= 0x20 && c != 0x7F)
			put(o, &c, 1);
	}
}

/* ---- An archive made here: every file stored as it is ---- */

typedef struct {
	bytes out;
	struct made_file {
		char name[24];
		uint32_t crc, size, at;
	} *files;
	int count, room;
} made;

static void made_add(made *m, const char *name, const void *data, size_t n)
{
	struct made_file *f;

	if (m->out.failed || n > 0xFFFFFFFFu - m->out.n - 1024 || strlen(name) >= sizeof(f->name)) {
		m->out.failed = 1;
		return;
	}
	if (m->count == m->room) {
		int room = m->room ? m->room * 2 : 16;
		struct made_file *more = realloc(m->files, (size_t)room * sizeof(*more));

		if (!more) {
			m->out.failed = 1;
			return;
		}
		m->files = more;
		m->room = room;
	}
	f = &m->files[m->count++];
	snprintf(f->name, sizeof(f->name), "%s", name);
	f->crc = (uint32_t)bk_crc32(0, data, n);
	f->size = (uint32_t)n;
	f->at = (uint32_t)m->out.n;
	put32(&m->out, 0x04034b50u);
	put16(&m->out, 20);
	put16(&m->out, 0x0800);     /* names in UTF-8 */
	put16(&m->out, 0);          /* stored */
	put16(&m->out, 0);
	put16(&m->out, 0x21);       /* 1980-01-01 */
	put32(&m->out, f->crc);
	put32(&m->out, f->size);
	put32(&m->out, f->size);
	put16(&m->out, (unsigned)strlen(name));
	put16(&m->out, 0);
	puts_(&m->out, name);
	put(&m->out, data, n);
}

/* The archive's list and its end; the bytes are the caller's (from malloc),
 * NULL where memory ran out */
static void *made_end(made *m, size_t *n)
{
	uint32_t list = (uint32_t)m->out.n;

	for (int i = 0; i < m->count && !m->out.failed; i++) {
		const struct made_file *f = &m->files[i];

		put32(&m->out, 0x02014b50u);
		put16(&m->out, 20);
		put16(&m->out, 20);
		put16(&m->out, 0x0800);
		put16(&m->out, 0);
		put16(&m->out, 0);
		put16(&m->out, 0x21);
		put32(&m->out, f->crc);
		put32(&m->out, f->size);
		put32(&m->out, f->size);
		put16(&m->out, (unsigned)strlen(f->name));
		put16(&m->out, 0);
		put16(&m->out, 0);
		put16(&m->out, 0);
		put16(&m->out, 0);
		put32(&m->out, 0);
		put32(&m->out, f->at);
		puts_(&m->out, f->name);
	}
	put32(&m->out, 0x06054b50u);
	put16(&m->out, 0);
	put16(&m->out, 0);
	put16(&m->out, (unsigned)m->count);
	put16(&m->out, (unsigned)m->count);
	put32(&m->out, (uint32_t)m->out.n - 4 - 8 - list);
	put32(&m->out, list);
	put16(&m->out, 0);
	free(m->files);
	m->files = NULL;
	if (m->out.failed || m->count > 65535) {
		free(m->out.b);
		return NULL;
	}
	*n = m->out.n;
	return m->out.b;
}

static const char PAGE_HEAD[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>";
static const char PAGE_BODY[] = "</title></head><body>";
static const char PAGE_END[] = "</body></html>";

/* The package: the name, and each part in its order */
static void made_package(made *m, const char *title, int parts)
{
	bytes o = { 0 };
	char line[96];

	puts_(&o, "<?xml version=\"1.0\" encoding=\"UTF-8\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\">"
	          "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>");
	put_text(&o, title, strlen(title));
	puts_(&o, "</dc:title></metadata><manifest>");
	for (int i = 0; i < parts; i++) {
		snprintf(line, sizeof(line), "<item id=\"t%d\" href=\"t%d.xhtml\" media-type=\"application/xhtml+xml\"/>", i, i);
		puts_(&o, line);
	}
	puts_(&o, "</manifest><spine>");
	for (int i = 0; i < parts; i++) {
		snprintf(line, sizeof(line), "<itemref idref=\"t%d\"/>", i);
		puts_(&o, line);
	}
	puts_(&o, "</spine></package>");
	if (o.failed)
		m->out.failed = 1;
	else
		made_add(m, "book.opf", o.b, o.n);
	free(o.b);
}

static void made_start(made *m)
{
	static const char container[] = "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
	                                "<rootfiles><rootfile full-path=\"book.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>";

	made_add(m, "mimetype", "application/epub+zip", 20);
	made_add(m, "META-INF/container.xml", container, sizeof(container) - 1);
}

/* ---- Plain text ---- */

static void part_end(made *m, bytes *part, int *parts)
{
	char name[24];

	puts_(part, PAGE_END);
	snprintf(name, sizeof(name), "t%d.xhtml", *parts);
	if (part->failed)
		m->out.failed = 1;
	else
		made_add(m, name, part->b, part->n);
	(*parts)++;
	part->n = 0;
}

static void part_start(bytes *part, const char *title)
{
	puts_(part, PAGE_HEAD);
	put_text(part, title, strlen(title));
	puts_(part, PAGE_BODY);
}

static void *from_text(const char *title, const char *text, size_t n, size_t *out_n)
{
	made m = { 0 };
	bytes part = { 0 };
	size_t lines = 0, blanks = 0, at = 0;
	int parts = 0, in_p = 0, by_blank;

	/* A text that parts its paragraphs with blank lines has many of them */
	for (size_t i = 0, start = 0; i <= n; i++)
		if (i == n || text[i] == '\n') {
			size_t k = start;

			while (k < i && (text[k] == ' ' || text[k] == '\t' || text[k] == '\r'))
				k++;
			lines++;
			blanks += k == i && i < n;
			start = i + 1;
		}
	by_blank = blanks * 40 >= lines;
	made_start(&m);
	part_start(&part, title);
	while (at <= n) {
		size_t end = at, from = at, to;

		while (end < n && text[end] != '\n' && text[end] != '\f')
			end++;
		to = end;
		while (from < to && (text[from] == ' ' || text[from] == '\t' || text[from] == '\r'))
			from++;
		while (to > from && (text[to - 1] == ' ' || text[to - 1] == '\t' || text[to - 1] == '\r'))
			to--;
		if (from == to || !by_blank) {
			/* A paragraph ends: at a blank line, or at every line's end */
			if (in_p)
				puts_(&part, "</p>");
			in_p = 0;
			if (part.n > PART_BYTES && parts < PARTS_MOST - 1) {
				part_end(&m, &part, &parts);
				part_start(&part, title);
			}
		}
		if (from < to) {
			puts_(&part, in_p ? " " : "<p>");
			in_p = 1;
			put_text(&part, text + from, to - from);
		}
		at = end + 1;
	}
	if (in_p)
		puts_(&part, "</p>");
	part_end(&m, &part, &parts);
	free(part.b);
	made_package(&m, title, parts);
	return made_end(&m, out_n);
}

/* ---- A web page ---- */

/* The page's own title, from malloc; NULL where it has none */
static char *page_title(const char *text, size_t n)
{
	bk_markup mk;
	bk_token t;
	int tokens = 0;

	bk_markup_start(&mk, text, n);
	/* A title is in a page's head: near its start, or it has none */
	while (tokens++ < 400 && bk_markup_next(&mk, &t)) {
		if (t.kind == BK_TOK_OPEN && bk_name_is(t.name, t.name_n, "body"))
			return NULL;
		if (t.kind == BK_TOK_OPEN && bk_name_is(t.name, t.name_n, "title") && !t.closed) {
			char *title;

			if (!bk_markup_next(&mk, &t) || t.kind != BK_TOK_TEXT)
				return NULL;
			title = bk_markup_copy(t.text, t.text_n);
			if (title && !title[0]) {
				free(title);
				return NULL;
			}
			return title;
		}
	}
	return NULL;
}

static void *from_page(const char *title, const char *text, size_t n, size_t *out_n)
{
	made m = { 0 };
	char *own = page_title(text, n);

	made_start(&m);
	made_add(&m, "t0.xhtml", text, n);
	made_package(&m, own ? own : title, 1);
	free(own);
	return made_end(&m, out_n);
}

/* ---- A FictionBook (.fb2) ---- */

#define FB2_IDS_MOST 30000
#define FB2_PICTURES_MOST 2000
#define FB2_NAV_MOST 3000

/* A name the file gives a place in its text, or a picture's bytes */
typedef struct {
	const char *id;         /* as the file writes it: in the file's text */
	size_t n;
	int part;               /* the part it is in; -1 for a picture's bytes */
	int picture;            /* which picture; -1 for a place in the text */
	int note;               /* in the body of notes */
} fb2_id;

/* The file is walked twice, the same way: first for where each name is
 * (a link may come before its place, a picture's bytes after the page that
 * shows it), then for the pages, which are written with what was found */
typedef struct {
	const char *title;      /* the file's name, for a book that names none */
	int final;              /* the second walk */
	made *m;
	fb2_id *ids;
	int n_ids, room_ids;
	char (*types)[24];      /* each picture's kind, as the file says it */
	int n_pictures, cover;  /* the cover is one of the pictures, or -1 */
	bytes part, nav, name, author, language, about, heading;
	const char *part_from;  /* where in the file the part being written starts */
	int parts, part_has, bodies;
	int pend[8], n_pend;    /* names whose place is the next block */
	int n_nav, nav_depth, nav_open;
	long looked;            /* names compared for links so far: a file made to cost time gets no more */
	int failed;
} fb2;

/* Text as the file has it: its signs are XML's already, but for a CDATA's */
static void put_tok(bytes *o, const bk_token *t)
{
	if (t->raw)
		put_text(o, t->text, t->text_n);
	else
		put(o, t->text, t->text_n);
}

static int has_words(const bytes *b)
{
	for (size_t i = 0; i < b->n; i++)
		if (b->b[i] > ' ')
			return 1;
	return 0;
}

/* The number of the name an open tag has: made in the first walk, and the
 * same one in the second, which meets the same names in the same order */
static int fb2_id_at(fb2 *f, const bk_attr *id, int *seen)
{
	if (f->final)
		return *seen < f->n_ids && f->ids[*seen].id == id->value ? (*seen)++ : -1;
	if (f->n_ids >= FB2_IDS_MOST)
		return -1;
	if (f->n_ids == f->room_ids) {
		int room = f->room_ids ? f->room_ids * 2 : 256;
		fb2_id *more = realloc(f->ids, (size_t)room * sizeof(*more));

		if (!more) {
			f->failed = 1;
			return -1;
		}
		f->ids = more;
		f->room_ids = room;
	}
	f->ids[f->n_ids] = (fb2_id){ id->value, id->value_n, -1, -1, 0 };
	return f->n_ids++;
}

/* The name a link or a picture asks for ("#name"); -1 for none */
static int fb2_find(fb2 *f, const bk_attr *href)
{
	if (!href || !href->value || href->value_n < 2 || href->value[0] != '#' || f->looked > 40000000L)
		return -1;
	f->looked += f->n_ids;
	for (int i = 0; i < f->n_ids; i++)
		if (f->ids[i].n == href->value_n - 1 && memcmp(f->ids[i].id, href->value + 1, f->ids[i].n) == 0)
			return i;
	return -1;
}

/* A picture's kind, kept where it is one: "image/..." in small letters */
static int fb2_type(fb2 *f, const bk_attr *type)
{
	char *out = f->types[f->n_pictures];
	size_t w = 0;

	for (size_t i = 0; type && type->value && i < type->value_n && w < sizeof(f->types[0]) - 1; i++) {
		char c = type->value[i];

		if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 'a');
		if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '/' || c == '+' || c == '-' || c == '.')
			out[w++] = c;
	}
	out[w] = 0;
	return strncmp(out, "image/", 6) == 0 && out[6];
}

static const char *fb2_ext(const char *type)
{
	return strstr(type, "png") ? "png" : strstr(type, "jp") ? "jpg" : strstr(type, "gif") ? "gif" : strstr(type, "webp") ? "webp" : "bin";
}

/* Base64 as it comes, in pieces: what is no sign of it (line ends, the
 * padding) is read past */
static void b64_put(bytes *o, const char *s, size_t n, unsigned *acc, int *bits)
{
	for (size_t i = 0; i < n; i++) {
		unsigned char c = (unsigned char)s[i], out;
		int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52
		      : c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;

		if (v < 0)
			continue;
		*acc = (*acc << 6 | (unsigned)v) & 0xFFFFFFu;
		*bits += 6;
		if (*bits >= 8) {
			*bits -= 8;
			out = (unsigned char)(*acc >> *bits);
			put(o, &out, 1);
		}
	}
}

/* A picture's bytes are whole: its file, in the second walk */
static void fb2_picture(fb2 *f, int picture, bytes *b64)
{
	char name[24];

	if (f->final && picture >= 0) {
		snprintf(name, sizeof(name), "i%d.%s", picture, fb2_ext(f->types[picture]));
		if (b64->failed)
			f->failed = 1;
		else
			made_add(f->m, name, b64->b ? (const void *)b64->b : (const void *)"", b64->n);
	}
	b64->n = 0;
}

/* A block's open tag, and inside it the names whose place it is */
static void fb2_block(fb2 *f, const char *open)
{
	char line[40];

	put(&f->part, "<", 1);
	puts_(&f->part, open);
	put(&f->part, ">", 1);
	for (int i = 0; i < f->n_pend; i++) {
		snprintf(line, sizeof(line), "<a id=\"f%d\"></a>", f->pend[i]);
		puts_(&f->part, line);
	}
	f->n_pend = 0;
	f->part_has = 1;
}

static void fb2_part_end(fb2 *f)
{
	char name[24];

	/* (names of sections with nothing in them: their place is this part's end) */
	if (f->n_pend) {
		fb2_block(f, "p");
		puts_(&f->part, "</p>");
	}
	puts_(&f->part, PAGE_END);
	snprintf(name, sizeof(name), "t%d.xhtml", f->parts);
	if (f->part.failed)
		f->failed = 1;
	else if (f->final)
		made_add(f->m, name, f->part.b, f->part.n);
	f->parts++;
	f->part.n = 0;
	f->part_has = 0;
	part_start(&f->part, f->title);
}

/* A new part starts at `here` in the file, where the one being written has
 * anything. By the file alone, so that both walks cut at the same places. */
static void fb2_cut(fb2 *f, const char *here)
{
	if (f->part_has && f->parts < PARTS_MOST - 1)
		fb2_part_end(f);
	f->part_from = here;
}

/* An entry of the contents: the heading just written, `depth` deep */
static void fb2_nav_add(fb2 *f, int depth, int head)
{
	char line[64];
	int most = f->nav_depth + (f->nav_open ? 1 : 0), d = depth < most ? depth : most;

	if (f->n_nav >= FB2_NAV_MOST)
		return;
	if (d > f->nav_depth) {
		puts_(&f->nav, "<ol>");
		f->nav_depth = d;
	} else {
		for (; f->nav_depth > d; f->nav_depth--)
			puts_(&f->nav, "</li></ol>");
		if (f->nav_open)
			puts_(&f->nav, "</li>");
	}
	snprintf(line, sizeof(line), "<li><a href=\"t%d.xhtml#n%d\">", f->parts, head);
	puts_(&f->nav, line);
	put(&f->nav, f->heading.b, f->heading.n);
	puts_(&f->nav, "</a>");
	f->nav_open = 1;
	f->n_nav++;
}

static void fb2_walk(fb2 *f, const char *text, size_t n)
{
	static const char *const names[3] = { "first-name", "middle-name", "last-name" };
	bk_markup mk;
	bk_token t;
	bytes *cap = NULL, b64 = { 0 };
	const char *cap_end = "";
	char line[96];
	unsigned acc = 0;
	int bits = 0, in_desc = 0, in_info = 0, infos = 0, in_author = 0, authors = 0, in_cover = 0, in_body = 0, notes = 0, depth = 0;
	int in_title = 0, title_ps = 0, title_level = 0, title_nav = 0, heads = 0, in_block = 0, in_binary = 0, a_open = 0, lines = 0;
	int seen = 0, picture = -1, me;

	f->parts = f->part_has = f->n_pend = f->bodies = f->n_nav = f->nav_depth = f->nav_open = 0;
	f->looked = 0;
	f->part.n = f->nav.n = f->name.n = f->author.n = f->language.n = f->about.n = f->heading.n = 0;
	f->cover = -1;
	f->part_from = text;
	part_start(&f->part, f->title);
	bk_markup_start(&mk, text, n);
	/* (a FictionBook's <style name="..."> marks words, and is no style sheet) */
	mk.no_raw = 1;
	while (!stopped() && bk_markup_next(&mk, &t)) {
		const char *nm = t.name;
		const size_t nn = t.name_n;
#define IS(want) bk_name_is(nm, nn, want)

		if (t.kind == BK_TOK_TEXT) {
			if (in_binary) {
				if (f->final && picture >= 0)
					b64_put(&b64, t.text, t.text_n, &acc, &bits);
			} else if (cap) {
				put_tok(cap, &t);
			} else if (in_body) {
				put_tok(&f->part, &t);
				if (in_title)
					put_tok(&f->heading, &t);
				for (size_t i = 0; i < t.text_n && !f->part_has; i++)
					f->part_has = (unsigned char)t.text[i] > ' ';
			}
		} else if (t.kind == BK_TOK_OPEN) {
			const bk_attr *id = bk_attr_get(&t, "id");

			if (IS("binary")) {
				in_binary = !t.closed;
				in_title = in_block = 0;
				cap = NULL;
				picture = -1;
				acc = 0;
				bits = 0;
				b64.n = 0;
				if (id && id->value_n && (me = fb2_id_at(f, id, &seen)) >= 0) {
					if (!f->final && f->n_pictures < FB2_PICTURES_MOST && fb2_type(f, bk_attr_get(&t, "content-type")))
						f->ids[me].picture = f->n_pictures++;
					picture = f->ids[me].picture;
				}
				if (t.closed)
					fb2_picture(f, picture, &b64);
			} else if (in_binary) {
				;
			} else if (IS("description")) {
				in_desc = !t.closed;
			} else if (in_desc) {
				if (IS("title-info")) {
					in_info = !t.closed && !infos++;
				} else if (in_info && IS("author")) {
					in_author = !t.closed && !authors++;
				} else if (in_info && IS("coverpage")) {
					in_cover = !t.closed;
				} else if (in_cover && IS("image")) {
					me = fb2_find(f, bk_attr_get(&t, "href"));
					if (me >= 0 && f->ids[me].picture >= 0 && f->cover < 0)
						f->cover = f->ids[me].picture;
				} else if (cap) {
					/* (a paragraph after another in what the book says of itself) */
					if (IS("p") && cap->n)
						put(cap, " ", 1);
				} else if (in_info && !t.closed) {
					if (IS("book-title") && !f->name.n) {
						cap = &f->name;
						cap_end = "book-title";
					} else if (IS("lang") && !f->language.n) {
						cap = &f->language;
						cap_end = "lang";
					} else if (IS("annotation") && !f->about.n) {
						cap = &f->about;
						cap_end = "annotation";
					}
					for (int i = 0; i < 3 && in_author && !cap; i++)
						if (IS(names[i])) {
							if (f->author.n)
								put(&f->author, " ", 1);
							cap = &f->author;
							cap_end = names[i];
						}
				}
			} else if (IS("body")) {
				const bk_attr *bn = bk_attr_get(&t, "name");

				in_body = !t.closed;
				notes = bn && bn->value && bn->value_n == 5 && strncasecmp(bn->value, "notes", 5) == 0;
				depth = in_title = in_block = 0;
				f->bodies++;
				fb2_cut(f, nm);
			} else if (in_body) {
				/* A section starts a part where it is one of the body's own,
				 * and a deeper one where the part is long already. The
				 * notes, a section each, stay together as far as a part goes. */
				if (IS("section")) {
					depth += !t.closed && depth < 1000;
					in_title = in_block = 0;
					if ((depth <= 1 && !notes) || (size_t)(nm - f->part_from) > PART_BYTES)
						fb2_cut(f, nm);
				}
				if (id && id->value_n && (me = fb2_id_at(f, id, &seen)) >= 0) {
					if (!f->final) {
						f->ids[me].part = f->parts;
						f->ids[me].note = notes;
					}
					if (f->n_pend < (int)(sizeof(f->pend) / sizeof(f->pend[0])))
						f->pend[f->n_pend++] = me;
				}
				if (IS("section")) {
					;
				} else if (IS("image")) {
					/* (a picture is something in the part, whether its bytes are found yet or not) */
					f->part_has = 1;
					me = fb2_find(f, bk_attr_get(&t, "href"));
					if (me >= 0 && f->ids[me].picture >= 0) {
						snprintf(line, sizeof(line), "<img src=\"i%d.%s\" alt=\"\"/>", f->ids[me].picture, fb2_ext(f->types[f->ids[me].picture]));
						if (!in_block)
							fb2_block(f, "p");
						puts_(&f->part, line);
						if (!in_block)
							puts_(&f->part, "</p>");
					}
				} else if (IS("empty-line")) {
					puts_(&f->part, "<br/>");
				} else if (t.closed) {
					;
				} else if (IS("title")) {
					/* A heading by how deep its section is, and an entry of
					 * the contents; a note's own (its number) is no heading */
					in_title = in_block = 1;
					title_ps = 0;
					f->heading.n = 0;
					title_nav = !notes || depth == 0;
					title_level = notes && depth > 0 ? 0 : depth + 1 > 4 ? 4 : depth + 1;
					if (title_level) {
						snprintf(line, sizeof(line), "h%d id=\"n%d\"", title_level, heads);
						fb2_block(f, line);
					} else {
						fb2_block(f, "p");
						puts_(&f->part, "<b>");
					}
				} else if (IS("p")) {
					if (!in_title) {
						fb2_block(f, "p");
						in_block = 1;
					} else if (title_ps++) {
						puts_(&f->part, "<br/>");
						put(&f->heading, " ", 1);
					}
				} else if (IS("subtitle")) {
					fb2_block(f, "h4");
					in_block = 1;
				} else if (IS("text-author")) {
					fb2_block(f, "p");
					puts_(&f->part, "<i>");
					in_block = 1;
				} else if (IS("stanza") || IS("date")) {
					fb2_block(f, "p");
					in_block = 1;
					lines = 0;
				} else if (IS("v")) {
					if (lines++)
						puts_(&f->part, "<br/>");
				} else if (IS("table") || IS("tr") || IS("td") || IS("th")) {
					/* (a table is a page's table, by the same names) */
					snprintf(line, sizeof(line), "<%s>", IS("table") ? "table" : IS("tr") ? "tr" : IS("td") ? "td" : "th");
					puts_(&f->part, line);
					in_block = !IS("table") && !IS("tr");
					f->part_has = 1;
				} else if (IS("epigraph") || IS("cite") || IS("poem") || IS("annotation")) {
					puts_(&f->part, "<blockquote>");
				} else if (IS("emphasis")) {
					puts_(&f->part, "<i>");
				} else if (IS("strong")) {
					puts_(&f->part, "<b>");
				} else if (IS("strikethrough")) {
					puts_(&f->part, "<s>");
				} else if (IS("sub")) {
					puts_(&f->part, "<sub>");
				} else if (IS("sup")) {
					puts_(&f->part, "<sup>");
				} else if (IS("code")) {
					puts_(&f->part, "<code>");
				} else if (IS("a")) {
					/* A link to a place in the book; one into the notes is a note's mark */
					const bk_attr *type = bk_attr_get(&t, "type");

					me = fb2_find(f, bk_attr_get(&t, "href"));
					a_open = me >= 0 && f->ids[me].part >= 0;
					if (a_open) {
						int note = f->ids[me].note || (type && type->value && type->value_n == 4 && strncasecmp(type->value, "note", 4) == 0);

						snprintf(line, sizeof(line), "<a%s href=\"t%d.xhtml#f%d\">", note ? " epub:type=\"noteref\"" : "", f->ids[me].part, me);
						puts_(&f->part, line);
					}
				}
			}
		} else if (t.kind == BK_TOK_CLOSE) {
			if (IS("binary")) {
				if (in_binary)
					fb2_picture(f, picture, &b64);
				in_binary = 0;
				picture = -1;
			} else if (in_binary) {
				;
			} else if (IS("description")) {
				in_desc = in_info = in_author = in_cover = 0;
				cap = NULL;
			} else if (in_desc) {
				if (cap && IS(cap_end))
					cap = NULL;
				else if (IS("title-info"))
					in_info = 0, cap = NULL;
				else if (IS("author"))
					in_author = 0;
				else if (IS("coverpage"))
					in_cover = 0;
			} else if (IS("body")) {
				in_body = 0;
			} else if (!in_body) {
				;
			} else if (IS("section")) {
				depth -= depth > 0;
				in_title = in_block = 0;
			} else if (IS("title")) {
				if (in_title) {
					snprintf(line, sizeof(line), "</h%d>", title_level);
					puts_(&f->part, title_level ? line : "</b></p>");
					if (f->final && title_nav && has_words(&f->heading))
						fb2_nav_add(f, depth > 0 ? depth - 1 : 0, heads);
					heads++;
				}
				in_title = in_block = 0;
			} else if (IS("p")) {
				if (!in_title) {
					puts_(&f->part, "</p>");
					in_block = 0;
				}
			} else if (IS("subtitle")) {
				puts_(&f->part, "</h4>");
				in_block = 0;
			} else if (IS("text-author")) {
				puts_(&f->part, "</i></p>");
				in_block = 0;
			} else if (IS("stanza") || IS("date")) {
				puts_(&f->part, "</p>");
				in_block = 0;
			} else if (IS("table") || IS("tr") || IS("td") || IS("th")) {
				snprintf(line, sizeof(line), "</%s>", IS("table") ? "table" : IS("tr") ? "tr" : IS("td") ? "td" : "th");
				puts_(&f->part, line);
				in_block = 0;
			} else if (IS("epigraph") || IS("cite") || IS("poem") || IS("annotation")) {
				puts_(&f->part, "</blockquote>");
			} else if (IS("emphasis")) {
				puts_(&f->part, "</i>");
			} else if (IS("strong")) {
				puts_(&f->part, "</b>");
			} else if (IS("strikethrough")) {
				puts_(&f->part, "</s>");
			} else if (IS("sub")) {
				puts_(&f->part, "</sub>");
			} else if (IS("sup")) {
				puts_(&f->part, "</sup>");
			} else if (IS("code")) {
				puts_(&f->part, "</code>");
			} else if (IS("a")) {
				if (a_open)
					puts_(&f->part, "</a>");
				a_open = 0;
			}
		}
#undef IS
	}
	/* (a file that ends inside a picture's bytes: what there is of it) */
	if (in_binary)
		fb2_picture(f, picture, &b64);
	if (b64.failed)
		f->failed = 1;
	free(b64.b);
	if (f->part_has || f->n_pend || !f->parts)
		fb2_part_end(f);
}

/* The package: who the book is as it says so itself, its parts in their
 * order, its contents and its pictures */
static void fb2_package(fb2 *f)
{
	bytes o = { 0 };
	char line[160];

	puts_(&o, "<?xml version=\"1.0\" encoding=\"UTF-8\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\">"
	          "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>");
	if (has_words(&f->name))
		put(&o, f->name.b, f->name.n);
	else
		put_text(&o, f->title, strlen(f->title));
	puts_(&o, "</dc:title>");
	if (has_words(&f->author)) {
		puts_(&o, "<dc:creator>");
		put(&o, f->author.b, f->author.n);
		puts_(&o, "</dc:creator>");
	}
	if (has_words(&f->language)) {
		puts_(&o, "<dc:language>");
		put(&o, f->language.b, f->language.n);
		puts_(&o, "</dc:language>");
	}
	if (has_words(&f->about)) {
		puts_(&o, "<dc:description>");
		put(&o, f->about.b, f->about.n);
		puts_(&o, "</dc:description>");
	}
	if (f->cover >= 0) {
		snprintf(line, sizeof(line), "<meta name=\"cover\" content=\"i%d\"/>", f->cover);
		puts_(&o, line);
	}
	puts_(&o, "</metadata><manifest>");
	for (int i = 0; i < f->parts; i++) {
		snprintf(line, sizeof(line), "<item id=\"t%d\" href=\"t%d.xhtml\" media-type=\"application/xhtml+xml\"/>", i, i);
		puts_(&o, line);
	}
	if (f->n_nav)
		puts_(&o, "<item id=\"nav\" href=\"nav.xhtml\" media-type=\"application/xhtml+xml\" properties=\"nav\"/>");
	for (int i = 0; i < f->n_pictures; i++) {
		snprintf(line, sizeof(line), "<item id=\"i%d\" href=\"i%d.%s\" media-type=\"%s\"/>", i, i, fb2_ext(f->types[i]), f->types[i]);
		puts_(&o, line);
	}
	puts_(&o, "</manifest><spine>");
	for (int i = 0; i < f->parts; i++) {
		snprintf(line, sizeof(line), "<itemref idref=\"t%d\"/>", i);
		puts_(&o, line);
	}
	puts_(&o, "</spine></package>");
	if (o.failed)
		f->failed = 1;
	else
		made_add(f->m, "book.opf", o.b, o.n);
	o.n = 0;
	if (f->n_nav && !o.failed) {
		part_start(&o, f->title);
		puts_(&o, "<nav epub:type=\"toc\"><ol>");
		put(&o, f->nav.b, f->nav.n);
		if (f->nav_open)
			puts_(&o, "</li>");
		for (int d = f->nav_depth; d > 0; d--)
			puts_(&o, "</ol></li>");
		puts_(&o, "</ol></nav>");
		puts_(&o, PAGE_END);
		if (o.failed)
			f->failed = 1;
		else
			made_add(f->m, "nav.xhtml", o.b, o.n);
	}
	free(o.b);
}

/* NULL with *no_book set where the file has no body at all: it is no
 * FictionBook, whatever its name says */
static void *from_fb2(const char *title, const char *text, size_t n, size_t *out_n, int *no_book)
{
	made m = { 0 };
	fb2 f = { .title = title, .m = &m, .cover = -1 };
	void *out = NULL;

	*no_book = 0;
	if (!(f.types = malloc(FB2_PICTURES_MOST * sizeof(*f.types))))
		return NULL;
	fb2_walk(&f, text, n);
	if (!f.bodies) {
		*no_book = 1;
	} else if (!f.failed) {
		f.final = 1;
		made_start(&m);
		fb2_walk(&f, text, n);
		fb2_package(&f);
		if (f.failed || f.part.failed || f.nav.failed || f.name.failed || f.author.failed || f.language.failed || f.about.failed
		    || f.heading.failed)
			m.out.failed = 1;
		out = made_end(&m, out_n);
	}
	free(f.ids);
	free(f.types);
	free(f.part.b);
	free(f.nav.b);
	free(f.name.b);
	free(f.author.b);
	free(f.language.b);
	free(f.about.b);
	free(f.heading.b);
	return out;
}

/* The FictionBook inside a .fb2.zip: its first file of that name, from
 * malloc; no larger than a book's file may be, however its archive says it
 * grows */
static void *fb2_unzip(const void *file, size_t n, size_t *out_n, bk_err *why)
{
	void *copy = malloc(n ? n : 1), *out = NULL;
	bk_zip *z;
	int found = 0;

	if (!copy) {
		*why = BK_NO_MEMORY;
		return NULL;
	}
	memcpy(copy, file, n);
	/* (the copy is the archive's own from here on) */
	if (!(z = bk_zip_open_bytes(copy, n, why)))
		return NULL;
	for (int i = 0; i < bk_zip_count(z) && !found; i++) {
		const char *name = bk_zip_name(z, i);
		size_t len = name ? strlen(name) : 0;

		if (len > 4 && strcasecmp(name + len - 4, ".fb2") == 0) {
			found = 1;
			out = bk_zip_read(z, i, FILE_MOST, out_n, why);
		}
	}
	if (!found)
		*why = BK_NOT_A_BOOK;
	bk_zip_close(z);
	return out;
}

/* ---- Opening ---- */

/* A file's name without its folder and its end, as a book's name */
static char *name_of(const char *path)
{
	const char *slash = strrchr(path, '/'), *name = slash ? slash + 1 : path, *dot = strrchr(name, '.');
	size_t n = dot && dot > name ? (size_t)(dot - name) : strlen(name);
	char *out = malloc(n + 1);

	if (out) {
		memcpy(out, name, n);
		out[n] = 0;
	}
	return out;
}

bk_epub *bk_book_from_bytes(const char *name, const void *file, size_t n, bk_err *why)
{
	int kind = kind_of(name), no_book = 0;
	char *title, *text;
	size_t text_n = 0, made_n = 0;
	void *archive = NULL, *inner = NULL;
	bk_err e = BK_OK;

	if (kind == KIND_EPUB || kind == KIND_NONE) {
		if (why)
			*why = BK_NOT_A_BOOK;
		return NULL;
	}
	if (kind == KIND_FB2_ZIP) {
		if (!(inner = fb2_unzip(file, n, &n, &e))) {
			if (why)
				*why = e;
			return NULL;
		}
		file = inner;
	}
	title = name_of(name);
	/* (book.fb2.zip is "book") */
	if (kind == KIND_FB2_ZIP && title && strlen(title) > 4 && strcasecmp(title + strlen(title) - 4, ".fb2") == 0)
		title[strlen(title) - 4] = 0;
	text = bk_to_utf8(file, n, &text_n);
	free(inner);
	if (title && text)
		archive = kind == KIND_TXT ? from_text(title, text, text_n, &made_n) : kind == KIND_HTML ? from_page(title, text, text_n, &made_n)
		        : from_fb2(title, text, text_n, &made_n, &no_book);
	free(title);
	free(text);
	if (!archive) {
		if (why)
			*why = no_book ? BK_DAMAGED : BK_NO_MEMORY;
		return NULL;
	}
	{
		bk_zip *z = bk_zip_open_bytes(archive, made_n, &e);

		if (why)
			*why = e;
		return bk_epub_open_zip(z, why ? why : &e);
	}
}

bk_epub *bk_book_open(const char *path, bk_err *why)
{
	return bk_book_open_stop(path, why, NULL);
}

/* The file's `n` bytes, a piece at a time: a card gives megabytes slowly,
 * and a reading that gives way is not held by one long read */
static int read_whole(FILE *f, unsigned char *to, size_t n)
{
	size_t at = 0;

	while (at < n && !stopped()) {
		const size_t piece = n - at < (256u << 10) ? n - at : (256u << 10);

		if (fread(to + at, 1, piece, f) != piece)
			return 0;
		at += piece;
	}
	return at == n;
}

bk_epub *bk_book_open_stop(const char *path, bk_err *why, const volatile int *stop)
{
	bk_err e = BK_OK;
	bk_epub *book = NULL;
	unsigned char *file = NULL;
	long n = 0;
	FILE *f;

	if (kind_of(path) == KIND_EPUB || kind_of(path) == KIND_NONE)
		return bk_epub_open(path, why);
	stop_at = stop;
	if (!(f = fopen(path, "rb"))) {
		e = BK_NO_FILE;
	} else if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
		e = BK_READ;
	} else if ((unsigned long)n > (kind_of(path) == KIND_FB2 || kind_of(path) == KIND_FB2_ZIP ? FILE_MOST : TEXT_MOST)) {
		e = BK_TOO_LARGE;
	} else if (!(file = malloc((size_t)n + 1))) {
		e = BK_NO_MEMORY;
	} else if (!read_whole(f, file, (size_t)n)) {
		e = BK_READ;
	} else {
		book = bk_book_from_bytes(path, file, (size_t)n, &e);
	}
	if (f)
		fclose(f);
	free(file);
	/* One that gave way has no book, and no word of the book either:
	 * what stopped it is not the file's */
	if (stopped()) {
		bk_epub_close(book);
		book = NULL;
		e = BK_NO_MEMORY;
	}
	stop_at = NULL;
	if (why)
		*why = e;
	return book;
}
