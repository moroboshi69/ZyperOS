/* SPDX-License-Identifier: MIT */
/* check-other: a book that is one file and no EPUB (src/other.c), under the
 * sanitizers: plain text in its encodings and its two ways of parting
 * paragraphs, a long text cut into parts with nothing lost, a web page with
 * and without a title, signs a page would read as its own, then files of
 * random bytes and damaged copies, each opened and read to its end. And a
 * FictionBook: who it is, its parts and contents, a note's mark, its cover
 * from base64, Windows-1251, one in a .zip, and what is hostile: tags left
 * open, an encoding named wrong, no body, an archive with another file or
 * a size that is not so, pieces in any order, damaged copies. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/doc.h"
#include "../src/other.h"

static int failures;
#define EXPECT(what) do { if (!(what)) { fprintf(stderr, "check-other: FAIL %s (line %d)\n", #what, __LINE__); failures++; } } while (0)

static uint64_t rng = 5;
static unsigned rnd(unsigned below)
{
	rng = rng * 6364136223846793005ull + 1442695040888963407ull;
	return (unsigned)(rng >> 33) % below;
}

/* Every part of the book read as the reader reads it: its paragraphs
 * counted into *blocks, all its words into `all` (room bytes), a space
 * between two paragraphs */
static int read_all(bk_epub *b, int *blocks, char *all, size_t room)
{
	size_t w = 0;

	*blocks = 0;
	if (all)
		all[0] = 0;
	for (int i = 0; i < b->n_spine; i++) {
		size_t n;
		char *text = bk_epub_text(b, i, &n, NULL);
		bk_doc *d = text ? bk_doc_read(text, n, "", NULL, NULL) : NULL;

		free(text);
		if (!d)
			return 0;
		for (int k = 0; k < d->n_blocks; k++) {
			if (d->blocks[k].kind != BK_BLOCK_TEXT)
				continue;
			(*blocks)++;
			if (all && w + d->blocks[k].text_n + 2 < room) {
				memcpy(all + w, d->blocks[k].text, d->blocks[k].text_n);
				w += d->blocks[k].text_n;
				all[w++] = ' ';
				all[w] = 0;
			}
		}
		bk_doc_free(d);
	}
	return 1;
}

static bk_epub *open_text(const char *name, const char *text, size_t n)
{
	return bk_book_from_bytes(name, text, n, NULL);
}


/* A zip archive of one file, stored as it is: a FictionBook's in a .zip.
 * `says` is the size its two headers give the file. Into `out`, which has
 * room for the file and 200 bytes more; the archive's length. */
static size_t zip_of(const char *name, const void *data, size_t n, unsigned long says, unsigned char *out)
{
	const unsigned long crc = bk_crc32(0, data, n);
	const size_t name_n = strlen(name);
	size_t w = 0, list;
	unsigned long said;     /* the list's length */
#define LE16(v) do { out[w++] = (unsigned char)(v); out[w++] = (unsigned char)((v) >> 8); } while (0)
#define LE32(v) do { LE16((v) & 0xFFFF); LE16(((v) >> 16) & 0xFFFF); } while (0)

	LE32(0x04034b50ul); LE16(20); LE16(0); LE16(0); LE16(0); LE16(0x21); LE32(crc); LE32(says); LE32(says); LE16(name_n); LE16(0);
	memcpy(out + w, name, name_n);
	w += name_n;
	memcpy(out + w, data, n);
	w += n;
	list = w;
	LE32(0x02014b50ul); LE16(20); LE16(20); LE16(0); LE16(0); LE16(0); LE16(0x21); LE32(crc); LE32(says); LE32(says); LE16(name_n);
	LE16(0); LE16(0); LE16(0); LE16(0); LE32(0ul); LE32(0ul);
	memcpy(out + w, name, name_n);
	w += name_n;
	said = (unsigned long)(w - list);
	LE32(0x06054b50ul); LE16(0); LE16(0); LE16(1); LE16(1); LE32(said); LE32((unsigned long)list); LE16(0);
#undef LE32
#undef LE16
	return w;
}

/* A FictionBook: who it is, its sections as parts, its contents, a note's
 * mark, its pictures; in Windows-1251; inside a .zip; and files that are
 * not what they say */
static void fictionbooks(void)
{
	static const char book[] =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<FictionBook xmlns=\"http://www.gribuser.ru/xml/fictionbook/2.0\" xmlns:l=\"http://www.w3.org/1999/xlink\">\n"
		"<description><title-info><genre>prose</genre>"
		"<author><first-name>Anton</first-name><last-name>Chekhov</last-name></author>"
		"<author><first-name>Second</first-name><last-name>Hand</last-name></author>"
		"<book-title>The Lady &amp; the Dog</book-title><annotation><p>A story.</p><p>Of Yalta.</p></annotation>"
		"<coverpage><image l:href=\"#cover.png\"/></coverpage><lang>en</lang></title-info>"
		"<document-info><author><nickname>maker</nickname></author></document-info></description>\n"
		"<body><title><p>The Lady</p><p>and the Dog</p></title>"
		"<section id=\"one\"><title><p>I</p></title><p>It was said<a l:href=\"#n1\" type=\"note\">[1]</a> that a new person had appeared.</p>"
		"<empty-line/><image l:href=\"#cover.png\"/><subtitle>* * *</subtitle>"
		"<poem><stanza><v>First line</v><v>Second line</v></stanza><text-author>A poet</text-author></poem>"
		"<section><title><p>Deeper</p></title><p>See <a l:href=\"#two\">the second</a>, <emphasis>now</emphasis>. &#169; 1899</p></section></section>"
		"<section id=\"two\"><title><p>II</p></title><p>A week had passed.</p><cite><p>Quoted.</p></cite>"
		"<p><![CDATA[1 < 2 & so on]]></p></section></body>\n"
		"<body name=\"notes\"><title><p>Notes</p></title><section id=\"n1\"><title><p>1</p></title><p>The first note.</p></section></body>\n"
		"<binary id=\"cover.png\" content-type=\"image/png\">iVBORw0K\nGgo=</binary>"
		"<binary id=\"x\" content-type=\"text/plain\">AAAA</binary></FictionBook>";
	static const char plain[] = "<FictionBook><body><section><p>Only this.</p></section></body></FictionBook>";
	static const char russian[] = "<?xml version=\"1.0\" encoding=\"windows-1251\"?><FictionBook><description><title-info>"
		"<book-title>\xCC\xE8\xF0</book-title></title-info></description><body><section><p>\xD1\xD1\xD1\xD0\xBB</p></section></body></FictionBook>";
	static const char named_wrong[] = "<?xml version=\"1.0\" encoding=\"windows-1251\"?><FictionBook><description><title-info>"
		"<book-title>Caf\xC3\xA9</book-title></title-info></description><body><section><p>x</p></section></body></FictionBook>";
	static const char named_utf8[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><FictionBook><description><title-info>"
		"<book-title>Caf\xE9</book-title></title-info></description><body><section><p>x</p></section></body></FictionBook>";
	static const char broken[] = "<FictionBook><body><section><title><p>Open<section id=a><p>Text <emphasis>never closed<p>More &bogus; "
		"<a l:href=\"#nowhere\">link</a><image l:href=\"#none\"/></section></p></title><binary id=\"b\" content-type=\"image/jpeg\">/9j/";
	static const char no_body[] = "<FictionBook><description><title-info><book-title>X</book-title></title-info></description></FictionBook>";
	static const char *const pieces[] = { "<body>", "</body>", "<body name=\"notes\">", "<section>", "<section id=\"a\">", "</section>", "<title>",
		"</title>", "<p>", "<p id=\"b\">", "</p>", "<binary id=\"a\" content-type=\"image/png\">", "<binary id=\"c\" content-type=\"image/gif\"/>",
		"</binary>", "<image l:href=\"#a\"/>", "<image l:href=\"#c\"/>", "<a l:href=\"#a\">", "<a l:href=\"#b\" type=\"note\">", "</a>", "QUJD", "words ",
		"<description>", "</description>", "<title-info>", "</title-info>", "<book-title>", "</book-title>", "<coverpage>", "<author>", "<first-name>",
		"&amp;", "<![CDATA[x<y]]>", "<table><tr><td>", "</td></tr></table>", "<poem><stanza><v>", "</v>", "<empty-line/>", "<", ">", "\xFF", "<?xml encoding=\"windows-1251\"?>" };
	static unsigned char zip[sizeof(book) + 200];
	char all[4096];
	int blocks;
	bk_epub *b;
	bk_err why = BK_OK;
	size_t n;

	EXPECT(bk_book_name("a.fb2") && bk_book_name("A.FB2.ZIP") && !bk_book_name("a.zip") && !bk_book_name(".fb2"));
	EXPECT(strcmp(bk_book_kind("a.fb2"), "FB2") == 0 && strcmp(bk_book_kind("a.fb2.zip"), "FB2") == 0);
	b = bk_book_from_bytes("Books/lady.fb2", book, sizeof(book) - 1, &why);
	EXPECT(b && strcmp(b->title, "The Lady & the Dog") == 0 && strcmp(b->author, "Anton Chekhov") == 0 && strcmp(b->language, "en") == 0);
	EXPECT(b && strcmp(b->about, "A story. Of Yalta.") == 0);
	/* Its parts: what is before the first section, each section of the body, and the notes */
	EXPECT(b && b->n_spine == 4);
	/* Its contents: the book's own heading, I, Deeper under it, II, Notes; a note's number is no entry */
	EXPECT(b && b->n_toc == 5 && strcmp(b->toc[1].title, "I") == 0 && strcmp(b->toc[1].path, "t1.xhtml") == 0 && b->toc[1].part[0]);
	EXPECT(b && b->n_toc == 5 && strcmp(b->toc[0].title, "The Lady and the Dog") == 0 && strcmp(b->toc[2].title, "Deeper") == 0
	       && b->toc[2].depth == b->toc[1].depth + 1 && b->toc[3].depth == b->toc[1].depth && strcmp(b->toc[4].path, "t3.xhtml") == 0);
	EXPECT(b && read_all(b, &blocks, all, sizeof(all)) && blocks >= 12);
	EXPECT(strstr(all, "It was said[1] that a new person had appeared.") && strstr(all, "A week had passed.") && strstr(all, "The first note."));
	EXPECT(strstr(all, "Quoted.") && strstr(all, "A poet") && strstr(all, "\xC2\xA9 1899") && strstr(all, "1 < 2 & so on") && !strstr(all, "maker"));
	if (b) {
		/* The cover is the picture the description names, with the bytes its base64 says */
		int at = b->cover >= 0 ? bk_zip_find(b->zip, b->items[b->cover].path) : -1;
		unsigned char *bytes = at < 0 ? NULL : bk_zip_read(b->zip, at, 1024, &n, NULL);
		char *text = bk_epub_text(b, 1, &n, NULL);
		bk_doc *d = text ? bk_doc_read(text, n, "", NULL, NULL) : NULL;
		int notes = 0, others = 0;

		EXPECT(b->cover >= 0 && strcmp(b->items[b->cover].path, "i0.png") == 0 && strncmp(b->items[b->cover].type, "image/", 6) == 0);
		EXPECT(bytes && bk_zip_size(b->zip, at) == 8 && memcmp(bytes, "\x89PNG\r\n\x1a\n", 8) == 0);
		/* (what is no picture is no file of the book) */
		EXPECT(bk_zip_find(b->zip, "i1.bin") < 0);
		free(bytes);
		/* The first section's links: a note's mark into the notes, and a plain one to the second section */
		for (int i = 0; d && i < d->n_links; i++) {
			notes += d->links[i].note && strcmp(d->links[i].path, "t3.xhtml") == 0 && d->links[i].part[0];
			others += !d->links[i].note && strcmp(d->links[i].path, "t2.xhtml") == 0 && d->links[i].part[0];
		}
		EXPECT(d && notes == 1 && others == 1);
		free(text);
		bk_doc_free(d);
		/* The note's place is in the notes' part */
		text = bk_epub_text(b, 3, &n, NULL);
		d = text ? bk_doc_read(text, n, "", NULL, NULL) : NULL;
		EXPECT(d && bk_doc_anchor(d, "f2"));
		free(text);
		bk_doc_free(d);
	}
	bk_epub_close(b);
	/* No name of its own: the file's */
	b = bk_book_from_bytes("Books/Plain Name.fb2", plain, sizeof(plain) - 1, NULL);
	EXPECT(b && strcmp(b->title, "Plain Name") == 0 && b->n_spine == 1 && b->n_toc == 0 && read_all(b, &blocks, all, sizeof(all)) && strcmp(all, "Only this. ") == 0);
	bk_epub_close(b);
	/* Windows-1251 where the first line names it: a capital before a closing quote is not taken for UTF-8 */
	b = bk_book_from_bytes("r.fb2", russian, sizeof(russian) - 1, NULL);
	EXPECT(b && strcmp(b->title, "\xD0\x9C\xD0\xB8\xD1\x80") == 0 && read_all(b, &blocks, all, sizeof(all))
	       && strcmp(all, "\xD0\xA1\xD0\xA1\xD0\xA1\xD0\xA0\xC2\xBB ") == 0);
	bk_epub_close(b);
	/* The wrong encoding named: UTF-8 is UTF-8 whatever the line says, and what is not is Windows-1252 */
	b = bk_book_from_bytes("w.fb2", named_wrong, sizeof(named_wrong) - 1, NULL);
	EXPECT(b && strcmp(b->title, "Caf\xC3\xA9") == 0);
	bk_epub_close(b);
	b = bk_book_from_bytes("u.fb2", named_utf8, sizeof(named_utf8) - 1, NULL);
	EXPECT(b && strcmp(b->title, "Caf\xC3\xA9") == 0);
	bk_epub_close(b);
	/* Tags left open, a link and a picture to nowhere, a file that ends inside a picture's bytes: pages all the same */
	b = bk_book_from_bytes("broken.fb2", broken, sizeof(broken) - 1, NULL);
	EXPECT(b && b->n_spine >= 1 && read_all(b, &blocks, all, sizeof(all)) && strstr(all, "More"));
	bk_epub_close(b);
	/* Words marked with FictionBook's own <style>: read as words, with the tags inside them */
	{
		static const char styled[] = "<FictionBook><body><section><p>One <style name=\"x\">two <emphasis>three</emphasis></style> four.</p></section></body></FictionBook>";

		b = bk_book_from_bytes("styled.fb2", styled, sizeof(styled) - 1, NULL);
		EXPECT(b && read_all(b, &blocks, all, sizeof(all)) && strcmp(all, "One two three four. ") == 0);
		bk_epub_close(b);
	}
	/* No body: no book */
	EXPECT(!bk_book_from_bytes("none.fb2", no_body, sizeof(no_body) - 1, &why) && why == BK_DAMAGED);
	EXPECT(!bk_book_from_bytes("empty.fb2", "", 0, &why) && why == BK_DAMAGED);
	/* In a .zip: the same book, by its own name or by the archive's */
	n = zip_of("inner/book.fb2", book, sizeof(book) - 1, sizeof(book) - 1, zip);
	b = bk_book_from_bytes("Books/Lady.fb2.zip", zip, n, &why);
	EXPECT(b && strcmp(b->title, "The Lady & the Dog") == 0 && b->n_spine == 4 && b->cover >= 0);
	bk_epub_close(b);
	n = zip_of("x.FB2", plain, sizeof(plain) - 1, sizeof(plain) - 1, zip);
	b = bk_book_from_bytes("Books/Plain Name.fb2.zip", zip, n, &why);
	EXPECT(b && strcmp(b->title, "Plain Name") == 0);
	bk_epub_close(b);
	/* An archive with no FictionBook in it, one that is no archive, and one whose file says it is larger than it is */
	n = zip_of("readme.txt", plain, sizeof(plain) - 1, sizeof(plain) - 1, zip);
	EXPECT(!bk_book_from_bytes("a.fb2.zip", zip, n, &why) && why == BK_NOT_A_BOOK);
	EXPECT(!bk_book_from_bytes("a.fb2.zip", plain, sizeof(plain) - 1, &why) && why != BK_OK);
	n = zip_of("big.fb2", plain, sizeof(plain) - 1, 0xFFFFFFF0ul, zip);
	EXPECT(!bk_book_from_bytes("a.fb2.zip", zip, n, &why) && why != BK_OK);
	/* Files made of a FictionBook's pieces in any order, and damaged copies of the book and of its archive */
	for (int k = 0; k < 4000 && !failures; k++) {
		char file[4096];
		size_t w = 0;

		for (int i = rnd(60); i > 0 && w + 80 < sizeof(file); i--) {
			const char *piece = pieces[rnd(sizeof(pieces) / sizeof(pieces[0]))];

			memcpy(file + w, piece, strlen(piece));
			w += strlen(piece);
		}
		b = bk_book_from_bytes("r.fb2", file, w, &why);
		/* (a book that reads to its end, or no book and a reason that is the file's) */
		EXPECT(b ? b->n_spine >= 1 && read_all(b, &blocks, NULL, 0) : why != BK_OK && why != BK_NO_MEMORY);
		bk_epub_close(b);
	}
	n = zip_of("book.fb2", book, sizeof(book) - 1, sizeof(book) - 1, zip);
	for (int k = 0; k < 3000 && !failures; k++) {
		size_t len = k % 2 ? n : sizeof(book) - 1;
		unsigned char *copy = malloc(len);

		memcpy(copy, k % 2 ? (const void *)zip : (const void *)book, len);
		for (int hits = 1 + (int)rnd(6); hits > 0; hits--)
			copy[rnd((unsigned)len)] = (unsigned char)rnd(256);
		if (k % 7 == 0)
			len = rnd((unsigned)len);
		b = bk_book_from_bytes(k % 2 ? "d.fb2.zip" : "d.fb2", copy, len, &why);
		EXPECT(!b || read_all(b, &blocks, NULL, 0));
		bk_epub_close(b);
		free(copy);
	}
}

int main(void)
{
	char all[4096];
	int blocks;
	bk_epub *b;
	bk_err why;

	EXPECT(bk_book_name("a.epub") && bk_book_name("A.TXT") && bk_book_name("x/y.Html") && bk_book_name("p.htm") && bk_book_name("p.xhtml"));
	EXPECT(!bk_book_name("a.pdf") && !bk_book_name(".txt") && !bk_book_name("txt") && !bk_book_name("a.txt.part"));
	EXPECT(strcmp(bk_book_kind("a.epub"), "EPUB") == 0 && strcmp(bk_book_kind("a.txt"), "TXT") == 0 && strcmp(bk_book_kind("a.HTM"), "HTML") == 0);
	EXPECT(!bk_book_from_bytes("a.epub", "x", 1, &why) && why == BK_NOT_A_BOOK);

	/* Blank lines part the paragraphs, and a paragraph's lines are joined */
	{
		static const char text[] = "Down the\r\nRabbit-Hole\r\n\r\n  Alice was beginning\n to get very tired.  \n\n\n\nThe <end> & \"all\".\n";

		b = open_text("Books/My Story.txt", text, sizeof(text) - 1);
		EXPECT(b && strcmp(b->title, "My Story") == 0 && b->n_spine == 1 && b->n_toc == 0);
		EXPECT(b && read_all(b, &blocks, all, sizeof(all)) && blocks == 3);
		EXPECT(strcmp(all, "Down the Rabbit-Hole Alice was beginning to get very tired. The <end> & \"all\". ") == 0);
		bk_epub_close(b);
	}
	/* No blank line at all: every line is a paragraph */
	{
		static const char text[] = "One.\nTwo.\nThree.";

		b = open_text("lines.txt", text, sizeof(text) - 1);
		EXPECT(b && read_all(b, &blocks, all, sizeof(all)) && blocks == 3 && strcmp(all, "One. Two. Three. ") == 0);
		bk_epub_close(b);
	}
	/* Windows-1252, and UTF-16 by its mark */
	{
		static const char old[] = "Caf\xE9 \x93quoted\x94\n\nFim.";
		static const char wide[] = "\xFF\xFE" "O\0l\0\xE1\0\n\0\n\0" "F\0i\0m\0";

		b = open_text("old.txt", old, sizeof(old) - 1);
		EXPECT(b && read_all(b, &blocks, all, sizeof(all)) && strcmp(all, "Caf\xC3\xA9 \xE2\x80\x9Cquoted\xE2\x80\x9D Fim. ") == 0);
		bk_epub_close(b);
		b = open_text("wide.txt", wide, sizeof(wide) - 1);
		EXPECT(b && read_all(b, &blocks, all, sizeof(all)) && blocks == 2 && strcmp(all, "Ol\xC3\xA1 Fim ") == 0);
		bk_epub_close(b);
	}
	/* Nothing in it, and only spaces: a book of one empty part, not a fault */
	b = open_text("empty.txt", "", 0);
	EXPECT(b && b->n_spine == 1 && read_all(b, &blocks, NULL, 0) && blocks == 0);
	bk_epub_close(b);
	b = open_text("spaces.txt", " \n\t\n\r\n", 6);
	EXPECT(b && read_all(b, &blocks, NULL, 0) && blocks == 0);
	bk_epub_close(b);
	/* A long text: parts of some tens of kilobytes, every paragraph in one of them */
	{
		size_t n = 0, room = 600 * 1024;
		char *text = malloc(room);
		int said = 0;

		while (n + 200 < room) {
			n += (size_t)snprintf(text + n, room - n, "Paragraph %d of a long text, with words enough to be a line or two of it.\n\n", said);
			said++;
		}
		b = open_text("long.txt", text, n);
		EXPECT(b && b->n_spine > 8 && b->n_spine < 20 && read_all(b, &blocks, NULL, 0) && blocks == said);
		bk_epub_close(b);
		/* One line of the whole length, with no end: one paragraph, one part */
		memset(text, 'a', n);
		b = open_text("line.txt", text, n);
		EXPECT(b && b->n_spine == 1 && read_all(b, &blocks, NULL, 0) && blocks == 1);
		bk_epub_close(b);
		free(text);
	}
	/* A web page: its own title, or the file's name */
	{
		static const char page[] = "<html><head><title> A  Page &amp; More </title></head><body><h1>One</h1><p>Two <b>three</b>.</p></body></html>";
		static const char bare[] = "<p>Only this.<p>And this.";

		b = bk_book_from_bytes("web/page.html", page, sizeof(page) - 1, NULL);
		EXPECT(b && strcmp(b->title, "A Page & More") == 0 && read_all(b, &blocks, all, sizeof(all)) && blocks == 2 && strcmp(all, "One Two three. ") == 0);
		bk_epub_close(b);
		b = bk_book_from_bytes("web/Bare Page.htm", bare, sizeof(bare) - 1, NULL);
		EXPECT(b && strcmp(b->title, "Bare Page") == 0 && read_all(b, &blocks, all, sizeof(all)) && blocks == 2);
		bk_epub_close(b);
	}
	/* Random bytes and damaged copies, as text and as a page, each in memory of its exact size */
	for (int k = 0; k < 6000 && !failures; k++) {
		static const char some[] = "\n\n\r \t<p>&amp;</p><title></title>\f\xFF\xFE\0<&>\"abc\xC3\xA9\xE2\x80";
		size_t n = rnd(k % 50 ? 300 : 70000);
		char *file = malloc(n ? n : 1);

		for (size_t i = 0; i < n; i++)
			file[i] = k % 3 ? some[rnd(sizeof(some) - 1)] : (char)rnd(256);
		b = bk_book_from_bytes(k % 2 ? "r.txt" : "r.html", file, n, &why);
		EXPECT(b && b->n_spine >= 1 && read_all(b, &blocks, NULL, 0));
		bk_epub_close(b);
		free(file);
	}
	fictionbooks();
	if (failures) {
		fprintf(stderr, "check-other: %d failed\n", failures);
		return 1;
	}
	printf("check-other: PASS (text in three encodings and both ways of paragraphs, a long text in parts, web pages, 6000 random files, a FictionBook with its notes and cover, in Windows-1251 and in a .zip, 7000 made and damaged ones)\n");
	return 0;
}
