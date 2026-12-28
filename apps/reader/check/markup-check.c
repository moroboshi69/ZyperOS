/* SPDX-License-Identifier: MIT */
/* check-markup: the reader's XML and XHTML tokens (src/markup.c) on what
 * books write, right and wrong, and on bytes changed at random. Each case
 * is a text and the tokens it must give, written one a line:
 *
 *     <name attr=value ...     an open tag      (a "/" after it: it closes itself)
 *     >name                    a close tag
 *     "text                    text, decoded and folded
 *
 * Then every token of 20000 damaged texts must lie inside its text and move
 * forward, under the sanitizers. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/markup.h"

static int failures;

/* The tokens of `text` written out as the cases write them */
static void dump(const char *text, size_t n, char *out, size_t room)
{
	bk_markup m;
	bk_token t;
	size_t w = 0;
	char *buf = malloc(n + 1);

	out[0] = 0;
	bk_markup_start(&m, text, n);
	while (bk_markup_next(&m, &t) && w + 8 < room) {
		if (t.kind == BK_TOK_TEXT) {
			bk_markup_decode(t.text, t.text_n, t.raw, 1, buf);
			w += (size_t)snprintf(out + w, room - w, "\"%s\n", buf);
		} else if (t.kind == BK_TOK_CLOSE) {
			w += (size_t)snprintf(out + w, room - w, ">%.*s\n", (int)t.name_n, t.name);
		} else {
			w += (size_t)snprintf(out + w, room - w, "<%.*s", (int)t.name_n, t.name);
			for (int i = 0; i < t.n_attr && w + 8 < room; i++) {
				bk_markup_decode(t.attr[i].value ? t.attr[i].value : "", t.attr[i].value_n, 0, 0, buf);
				w += (size_t)snprintf(out + w, room - w, " %.*s=%s", (int)t.attr[i].name_n, t.attr[i].name, buf);
			}
			w += (size_t)snprintf(out + w, room - w, "%s\n", t.closed ? " /" : "");
		}
		if (w >= room)
			w = room - 1;
	}
	free(buf);
}

static void expect(const char *text, const char *want)
{
	char got[4096];

	dump(text, strlen(text), got, sizeof(got));
	if (strcmp(got, want) != 0) {
		fprintf(stderr, "check-markup: FAIL on [%s]\n--- wanted\n%s--- got\n%s", text, want, got);
		failures++;
	}
}

static void expect_utf8(const void *bytes, size_t n, const char *want)
{
	size_t got_n;
	char *got = bk_to_utf8(bytes, n, &got_n);

	if (!got || strcmp(got, want) != 0 || got_n != strlen(want)) {
		fprintf(stderr, "check-markup: FAIL to UTF-8: wanted [%s], got [%s]\n", want, got ? got : "(none)");
		failures++;
	}
	free(got);
}

static uint64_t rng = 99;
static unsigned rnd(void)
{
	rng = rng * 6364136223846793005ull + 1442695040888963407ull;
	return (unsigned)(rng >> 33);
}

int main(void)
{
	static const char page[] =
		"<?xml version=\"1.0\" encoding=\"utf-8\"?><!DOCTYPE html [<!ENTITY x \"y\">]>"
		"<html xmlns='http://www.w3.org/1999/xhtml'><head><title>A &amp; B</title>"
		"<style type=\"text/css\">p > i { color: red } /* </p> */</style></head>"
		"<body class=chapter><!-- a note --><p id=\"p1\">Caf&eacute; &#8212; &#x201C;no&#x201D;<br/>"
		"<img src=\"a%20b.jpg\" alt='it&apos;s'/>x < y &unknown; &#150;</p><![CDATA[<raw> & ]]></body></html>";
	char *copy = malloc(sizeof(page));
	char *out;

	/* A whole page as books write one */
	expect(page,
		"<html xmlns=http://www.w3.org/1999/xhtml\n<head\n<title\n\"A & B\n>title\n"
		"<style type=text/css\n\"p > i { color: red } /* </p> */\n>style\n>head\n"
		"<body class=chapter\n<p id=p1\n\"Caf\xC3\xA9 \xE2\x80\x94 \xE2\x80\x9Cno\xE2\x80\x9D\n<br /\n"
		"<img src=a%20b.jpg alt=it's /\n\"x \n\"<\n\" y &unknown; \xE2\x80\x93\n>p\n\"<raw> & \n>body\n>html\n");
	/* What is not well formed is still read to its end */
	expect("<p>one<p>two</div></p>", "<p\n\"one\n<p\n\"two\n>div\n>p\n");
	expect("<a href=x.html#f selected>go</a", "<a href=x.html#f selected=\n\"go\n>a\n");
	expect("text <", "\"text \n\"<\n");
	expect("<!-- never closed", "");
	expect("<p title=\"never closed", "<p title=never closed\n");
	expect("<dc:title opf:file-as='B, A'>A B</dc:title>", "<dc:title opf:file-as=B, A\n\"A B\n>dc:title\n");
	expect("<SCRIPT>if (a<b && c>d) x()</SCRIPT>ok", "<SCRIPT\n\"if (a<b && c>d) x()\n>SCRIPT\n\"ok\n");
	expect("a&nbsp;b &Omega;&alpha;&sigmaf;&yuml;&euro; &#0; &#xD800; &amp", "\"a\xC2\xA0""b \xCE\xA9\xCE\xB1\xCF\x82\xC3\xBF\xE2\x82\xAC \xEF\xBF\xBD \xEF\xBF\xBD &amp\n");
	expect("", "");
	expect("a&#10; &#9;b &#32;", "\"a b \n");
	/* Names: a prefix and the case of letters do not matter */
	if (!bk_name_is("dc:Title", 8, "title") || bk_name_is("subtitle", 8, "title")
	    || !bk_name_is("IMG", 3, "img") || bk_name_is("im", 2, "img")) {
		fprintf(stderr, "check-markup: FAIL bk_name_is\n");
		failures++;
	}
	out = bk_markup_copy("  \n A\t&amp;  B \r\n", 17);
	if (!out || strcmp(out, "A & B") != 0) {
		fprintf(stderr, "check-markup: FAIL bk_markup_copy [%s]\n", out ? out : "");
		failures++;
	}
	free(out);
	/* Bytes to UTF-8: as it is, with its mark, UTF-16 both ways, Windows-1252 */
	expect_utf8("caf\xC3\xA9", 5, "caf\xC3\xA9");
	expect_utf8("\xEF\xBB\xBF""a", 4, "a");
	expect_utf8("\xFF\xFE""a\0\xE9\0\x3D\xD8\x00\xDE", 10, "a\xC3\xA9\xF0\x9F\x98\x80");
	expect_utf8("\xFE\xFF\0a\0\xE9", 6, "a\xC3\xA9");
	expect_utf8("caf\xE9 \x93hi\x94 \x80", 11, "caf\xC3\xA9 \xE2\x80\x9Chi\xE2\x80\x9D \xE2\x82\xAC");
	expect_utf8("a\0b", 3, "a b");
	expect_utf8("\xE9\0b", 3, "\xC3\xA9 b");
	expect_utf8("", 0, "");

	/* Damaged texts: tokens stay inside the text and always move on */
	for (int k = 0; k < 20000 && !failures; k++) {
		size_t n = sizeof(page) - 1, len = k % 5 ? n : rnd() % n;
		bk_markup m;
		bk_token t;
		const char *last;
		char *buf, *u;
		size_t u_n;
		int hits = 1 + (int)(rnd() % 6);

		memcpy(copy, page, n);
		while (hits--) {
			static const char bits[] = "<>&;\"'=/![]-?# \0\xFF\xC3";

			copy[rnd() % n] = k % 3 ? bits[rnd() % (sizeof(bits) - 1)] : (char)rnd();
		}
		/* The text is given with no 0 after it, so a read past it is seen */
		buf = malloc(len ? len : 1);
		memcpy(buf, copy, len);
		u = malloc(len + 1);
		bk_markup_start(&m, buf, len);
		last = buf;
		while (bk_markup_next(&m, &t)) {
			if (m.at <= last || m.at > buf + len) {
				fprintf(stderr, "check-markup: FAIL a token did not move on (copy %d)\n", k);
				failures++;
				break;
			}
			last = m.at;
			if (t.kind == BK_TOK_TEXT) {
				if (t.text < buf || t.text + t.text_n > buf + len || bk_markup_decode(t.text, t.text_n, t.raw, k & 1, u) > t.text_n)
					failures++;
			} else {
				if (t.name < buf || t.name + t.name_n > buf + len)
					failures++;
				for (int i = 0; i < t.n_attr; i++) {
					const bk_attr *a = &t.attr[i];

					if (a->name < buf || a->name + a->name_n > buf + len
					    || (a->value && (a->value < buf || a->value + a->value_n > buf + len)))
						failures++;
					else if (a->value && bk_markup_decode(a->value, a->value_n, 0, 0, u) > a->value_n)
						failures++;
				}
			}
		}
		free(u);
		u = bk_to_utf8(buf, len, &u_n);
		if (!u || strlen(u) != u_n)
			failures++;
		free(u);
		free(buf);
		if (failures)
			fprintf(stderr, "check-markup: FAIL on damaged copy %d\n", k);
	}
	free(copy);
	if (failures) {
		fprintf(stderr, "check-markup: %d failed\n", failures);
		return 1;
	}
	printf("check-markup: PASS (20 texts, 20000 damaged copies)\n");
	return 0;
}
