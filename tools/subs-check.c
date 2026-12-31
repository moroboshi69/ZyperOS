/* SPDX-License-Identifier: GPL-3.0-only */
/* A video's subtitles as words (src/subs.h): .srt files as people have them
 * (UTF-8 with and without its mark, UTF-16, Windows-1252, no empty line
 * between two cues, no hours, tags and named characters), each format's packet
 * inside a video, a long file and one cut short, what is said at a second, and
 * which file is whose. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../src/subs.h"

static int fails;

#define CHECK(cond, ...) do { \
	if (!(cond)) { fails++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
	               fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } \
} while (0)

static char said[2000];

static const char *at(const sub_list *l, double t) { subs_at(l, t, said, sizeof said); return said; }

static const char *one(const char *srt, size_t n, double t)
{
	sub_list l = { 0 };

	subs_srt(srt, n, &l);
	at(&l, t);
	subs_free(&l);
	return said;
}
#define ONE(s, t) one(s, sizeof(s) - 1, t)

static const char *packet(const char *codec, const char *data, size_t n)
{
	subs_packet(codec, data, n, said, sizeof said);
	return said;
}
#define PACKET(c, s) packet(c, s, sizeof(s) - 1)

int main(void)
{
	static const char FILE1[] =
		"1\r\n00:00:01,000 --> 00:00:03,500\r\nThe tide is <i>low</i>.\r\n\r\n"
		"2\r\n00:00:03,500 --> 00:00:05,000\r\n- Who is there?\r\n- Me &amp; you.\r\n\r\n"
		"3\r\n01:00:00,250 --> 01:00:02,000\r\n{\\an8}Up <3 here\r\n";
	sub_list l = { 0 };
	char lang[32], title[40];

	CHECK(subs_srt(FILE1, sizeof FILE1 - 1, &l) == 3 && l.n == 3, "three cues: %d", l.n);
	CHECK(!*at(&l, 0.9) && !strcmp(at(&l, 1.0), "The tide is low.") && !strcmp(at(&l, 3.4), "The tide is low."), "the first: %s", said);
	CHECK(!strcmp(at(&l, 3.5), "- Who is there?\n- Me & you."), "the second: %s", said);
	CHECK(!*at(&l, 5.0) && !*at(&l, 100), "something said between two cues: %s", said);
	CHECK(!strcmp(at(&l, 3601), "Up <3 here"), "an hour in: %s", said);
	/* Read again after a seek: once each; two at a time, the older first */
	CHECK(!subs_put(&l, 1.0, 3.5, "The tide is low.") && l.n == 3, "a cue twice");
	CHECK(subs_put(&l, 2.0, 3.0, "[bell]") && !strcmp(at(&l, 2.5), "The tide is low.\n[bell]"), "two at once: %s", said);
	/* No end known: until the next one */
	CHECK(subs_put(&l, 10, 0, "a") && subs_put(&l, 12, 13, "b") && !strcmp(at(&l, 11.9), "a") && !strcmp(at(&l, 12), "b"), "no end: %s", said);
	CHECK(!subs_put(&l, 20, 21, ""), "an empty cue");
	subs_free(&l);
	CHECK(l.n == 0 && !*at(&l, 1), "freed");

	/* As people have them */
	CHECK(!strcmp(ONE("\xEF\xBB\xBF" "1\n00:01,5 --> 00:02.000\nOl\xC3\xA1\n", 1.6), "Ol\xC3\xA1"), "a mark, no hours: %s", said);
	CHECK(!strcmp(ONE("1\n00:00:01,000 --> 00:00:02,000\nOl\xE1 \x96 \x93sim\x94\n", 1.5),
	              "Ol\xC3\xA1 \xE2\x80\x93 \xE2\x80\x9Csim\xE2\x80\x9D"), "Windows-1252: %s", said);
	CHECK(!strcmp(ONE("\xFF\xFE" "0\0:\0" "1\0 \0-\0-\0>\0 \0" "0\0:\0" "2\0\n\0" "\x42\x30\n\0", 1.5), "\xE3\x81\x82"), "UTF-16: %s", said);
	{
		static const char TIGHT[] = "1\n00:00:01,000 --> 00:00:02,000\nIn\n1984\n2\n00:00:03,000 --> 00:00:04,000\nTwo\n";

		CHECK(!strcmp(ONE(TIGHT, 1.5), "In\n1984") && !strcmp(ONE(TIGHT, 3.5), "Two"), "no empty line between: %s", said);
	}
	CHECK(!*ONE("not a subtitle file\n\n", 1) && !*ONE("", 1) && !*ONE("1\n00:00:01,000 --> \nx\n", 1), "words from nothing: %s", said);
	CHECK(!*ONE("1\n00:00:01,000 --> 00:00:02,000\n\n2\n", 1.5), "a cue with no words");

	/* A file that was not copied whole ends anywhere, inside a character too */
	CHECK(!strcmp(ONE("1\n00:00:01,000 --> 00:00:02,000\nOl\xC3\xA1\n\n2\n00:00:03,000 --> 00:00:04,000\n\xE3\x81", 1.5), "Ol\xC3\xA1"), "cut inside its last character: %s", said);
	CHECK(!strcmp(ONE("1\n00:00:01,000 --> 00:00:02,000\nOl\xC3\xA1", 1.5), "Ol\xC3\xA1"), "a whole last character: %s", said);
	CHECK(!strcmp(ONE("1\n00:00:01,000 --> 00:00:02,000\nOl\xE1 sim", 1.5), "Ol\xC3\xA1 sim") &&
	      !strcmp(ONE("1\n00:00:01,000 --> 00:00:02,000\nOl\xE1", 1.5), "Ol\xC3\xA1"), "Windows-1252 still: %s", said);
	CHECK(!*ONE("1\n00:00:-1,000 --> 00:00:02,000\nx\n", 1) && !*ONE("1\n9999999:00:01 --> 9999999:00:02\nx\n", 1), "times that are none: %s", said);
	CHECK(!strcmp(ONE("1\n00:00:01,000 --> 00:00:02,000\na <b\nc> d <i>e</i> {\\an8\n", 1.5), "a <b\nc> d e {\\an8"), "a tag is on one line: %s", said);
	/* What a sign is drawn with is not said */
	CHECK(!*ONE("1\n00:00:01,000 --> 00:00:02,000\n{\\an7\\p1}m 0 0 l 100 0 100 50{\\p0}\n", 1.5), "a drawing: %s", said);
	CHECK(!strcmp(ONE("1\n00:00:01,000 --> 00:00:02,000\n{\\p2}m 0 0{\\p0}Exit {\\pos(10,20)}here{\\pbo4} now\n", 1.5), "Exit here now"), "words beside a drawing: %s", said);
	{
		/* As long as a card can hold: each cue read once, whatever follows
		 * it. Reading the rest of the file at each took minutes. */
		enum { MANY = 40000 };
		static const char CUE[] = "%d\n%02d:%02d:%02d,000 --> %02d:%02d:%02d,900\nThe tide is out, and we walk from here to the harbor.\n\n";
		char *big = malloc((size_t)MANY * 128), *w = big;
		clock_t from;
		int i;

		if (!big) return 1;
		for (i = 0; i < MANY; i++) w += sprintf(w, CUE, i + 1, i / 3600, i / 60 % 60, i % 60, i / 3600, i / 60 % 60, i % 60);
		from = clock();
		CHECK(subs_srt(big, (size_t)(w - big), &l) == MANY && *at(&l, MANY - 0.5), "a long file: %d", l.n);
		CHECK((double)(clock() - from) / CLOCKS_PER_SEC < 5, "a long file read in %.1f s", (double)(clock() - from) / CLOCKS_PER_SEC);
		subs_free(&l);
		/* One cue as long, all tags that never close, in a drawing */
		w = big + sprintf(big, "1\n00:00:01,000 --> 00:00:02,000\n{\\p1}");
		while (w < big + (size_t)MANY * 100) { memcpy(w, "{\\<a", 4); w += 4; }
		from = clock();
		CHECK(subs_srt(big, (size_t)(w - big), &l) == 0 && (double)(clock() - from) / CLOCKS_PER_SEC < 5, "tags that never close: %.1f s", (double)(clock() - from) / CLOCKS_PER_SEC);
		subs_free(&l);
		free(big);
	}

	/* A track's packets */
	CHECK(!strcmp(PACKET("subrip", "Hello <b>you</b>"), "Hello you"), "subrip: %s", said);
	CHECK(!strcmp(PACKET("mov_text", "\0\5Hellostyl"), "Hello") && !*PACKET("mov_text", "\0\0") && !*PACKET("mov_text", "\0"),
	      "mov_text: %s", said);
	CHECK(!strcmp(PACKET("ass", "12,0,Default,,0,0,0,,{\\i1}Well,{\\i0} yes\\Nno"), "Well, yes\nno"), "ass: %s", said);
	CHECK(!*PACKET("ass", "12,0,Default") && !*PACKET("hdmv_pgs_subtitle", "words"), "words from no words: %s", said);
	CHECK(subs_is_text("webvtt") && !subs_is_text("dvd_subtitle") && !subs_is_text(""), "which are text");
	{
		/* Longer than there is room: cut between two characters */
		char big[SUB_TEXT * 2], out[SUB_TEXT];
		size_t n;

		for (n = 0; n + 3 < sizeof big; n += 3) memcpy(big + n, "\xE3\x81\x82", 3);
		CHECK(subs_packet("text", big, n, out, sizeof out) && strlen(out) % 3 == 0 && strlen(out) > SUB_TEXT - 12, "cut: %zu", strlen(out));
	}

	/* Whose file */
	CHECK(subs_beside("Low Tide.mkv", "Low Tide.srt", lang, sizeof lang, title, sizeof title) && !lang[0], "its own name");
	CHECK(subs_beside("Low Tide.mkv", "Low Tide.pt-BR.SRT", lang, sizeof lang, title, sizeof title) && !strcmp(lang, "pt-BR"), "a language: %s", lang);
	CHECK(!subs_beside("Low Tide.mkv", "Low Tide 2.srt", lang, sizeof lang, title, sizeof title) && !subs_beside("Low Tide.mkv", "Low Tide.txt", lang, sizeof lang, title, sizeof title) &&
	      !subs_beside("Low Tide.mkv", "Low.srt", lang, sizeof lang, title, sizeof title), "another's file");
	CHECK(!strcmp(subs_lang_name("eng"), "English") && !strcmp(subs_lang_name("EN"), "English") &&
	      !strcmp(subs_lang_name("pt-BR"), "Portugu\xC3\xAAs") && !strcmp(subs_lang_name("ger"), "Deutsch"), "names");
	CHECK(!subs_lang_name("und") && !subs_lang_name("") && !subs_lang_name("forced"), "a name for none");
	CHECK(subs_same_lang("eng", "en-US") && !subs_same_lang("en", "es") && subs_same_lang("xx", "XX") && !subs_same_lang("", "en"), "same");
	CHECK(subs_beside("Low Tide.mkv", "Low Tide.English.srt", lang, sizeof lang, title, sizeof title) && !strcmp(lang, "en") && !title[0], "in words: %s/%s", lang, title);
	CHECK(subs_beside("A. B.mkv", "A. B.forced.en.srt", lang, sizeof lang, title, sizeof title) && !strcmp(lang, "en") && !strcmp(title, "forced"), "both: %s/%s", lang, title);
	CHECK(subs_beside("A.mkv", "A.my cut.srt", lang, sizeof lang, title, sizeof title) && !lang[0] && !strcmp(title, "my cut"), "neither: %s/%s", lang, title);
	CHECK(subs_lang_drawn("rus", "") && subs_lang_drawn("ja", "") && subs_lang_drawn("", "") && !subs_lang_drawn("ara", ""), "which are drawn");
	CHECK(subs_lang_drawn("chi", "Simplified") && subs_lang_drawn("zh-CN", "") && !subs_lang_drawn("zh-TW", "") &&
	      !subs_lang_drawn("chi", "Traditional") && !subs_lang_drawn("zho", "\xE7\xB9\x81\xE9\xAB\x94"), "which Chinese");
	{
		static const sub_name T[] = { { "eng", "Forced" }, { "eng", "" }, { "eng", "SDH" }, { "por", "" }, { "", "" } };

		CHECK(subs_choose(T, 5, "en/", true) == 1 && subs_choose(T, 5, "eng/SDH", true) == 2 && subs_choose(T, 5, "eng/Forced", true) == 0,
		      "among one language's: %d", subs_choose(T, 5, "en/", true));
		CHECK(subs_choose(T, 5, "pt-BR/", true) == 3 && subs_choose(T, 5, "/", true) == 4, "by language");
		CHECK(subs_choose(T, 5, "jpn/", true) == 4 && subs_choose(T, 5, "jpn/", false) == -1 && subs_choose(T, 4, "jpn/", true) == -1, "none in it");
		CHECK(subs_choose(T, 5, "", true) == -1 && subs_choose(T, 5, NULL, true) == -1 && subs_choose(T, 0, "en/", true) == -1, "nothing wanted");
		CHECK(subs_choose(T, 1, "en/", true) == 0 && subs_choose(T, 1, "/", true) == 0, "the only one");
	}
	if (fails) { fprintf(stderr, "subs-check: %d failed\n", fails); return 1; }
	printf("subs-check: .srt files in every coding people have, their tags dropped, what is said at a second, each format's "
	       "packets, a video's own files and their languages\n");
	return 0;
}
