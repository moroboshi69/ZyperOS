/* SPDX-License-Identifier: GPL-3.0-only */
/* Border's pictures from File Transfer's page (src/border_share.c): what is
 * put on the card and what is refused, with the sentence for each. No SDL:
 * whether the handheld can draw a picture is asked of this file. Run by
 * check-border. */
#include "../src/border_share.h"
#include "../src/hare.h"
#include "../src/i18n.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int checks, fails;

static void ck(int ok, const char *what)
{
	checks++;
	if (!ok) { fails++; printf("  FAIL %s\n", what); }
}

/* border_share_list's writer is the page's (src/hare.c): not looked at here */
void hj_lit(hj *o, const char *s) { (void)o; (void)s; }
void hj_str(hj *o, const char *s) { (void)o; (void)s; }
char *hj_done(hj *o, size_t *len, char *why, size_t wn) { (void)o; (void)len; (void)why; (void)wn; return NULL; }

static bool can_draw = true;
static int asked, heard;
static char heard_tag[32];

static bool draws(const char *png) { asked += png && png[0]; return can_draw; }
static void placed(const char *tag) { heard++; snprintf(heard_tag, sizeof heard_tag, "%s", tag); }

static void chunk(FILE *f, unsigned long len, const char *type, const char *data, size_t have)
{
	const unsigned char n[4] = { (unsigned char)(len >> 24), (unsigned char)(len >> 16), (unsigned char)(len >> 8), (unsigned char)len };

	fwrite(n, 1, 4, f);
	fwrite(type, 1, 4, f);
	if (have) fwrite(data, 1, have, f);
	fwrite("crc!", 1, 4, f);
}

/* A file that is a PNG to its chunks, `w` x `h`, with `mark` in its picture's
 * bytes: `said` is the length its picture's chunk says (more than it has: cut
 * on its way), `end` whether its end mark is there, `after` what follows it */
static void png(const char *path, int w, int h, const char *mark, unsigned long said, bool end, const char *after)
{
	const unsigned char head[13] = { 0, 0, (unsigned char)(w >> 8), (unsigned char)w, 0, 0, (unsigned char)(h >> 8), (unsigned char)h, 8, 6, 0, 0, 0 };
	FILE *f = fopen(path, "wb");

	if (!f) { ck(0, "a file made"); return; }
	fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
	chunk(f, 13, "IHDR", (const char *)head, 13);
	chunk(f, said ? said : strlen(mark), "IDAT", mark, strlen(mark));
	if (end) chunk(f, 0, "IEND", NULL, 0);
	if (after) fputs(after, f);
	fclose(f);
}

static bool has(const char *path, const char *mark)
{
	char buf[512];
	FILE *f = fopen(path, "rb");
	size_t n;

	if (!f) return false;
	n = fread(buf, 1, sizeof buf - 1, f);
	fclose(f);
	buf[n] = 0;
	for (size_t i = 0; i + strlen(mark) <= n; i++)
		if (!memcmp(buf + i, mark, strlen(mark))) return true;
	return false;
}

int main(void)
{
	char card[] = "/tmp/zybordershare-XXXXXX", from[80], on[120], why[256], cmd[200];
	const border_sys sys = { .name = "Game Boy", .folder = "Game Boy", .tag = "GB", .icon = "GB" };

	if (!mkdtemp(card)) return 1;
	i18n_set(LANG_EN);
	snprintf(from, sizeof from, "%s/sent.png", card);
	snprintf(on, sizeof on, "%s/Borders/Game Boy/Border.png", card);
	border_share_begin(card, 64, 48, &sys, 1, draws, placed);

	png(from, 64, 48, "the-first", 0, true, NULL);
	ck(border_share_place("Game Boy", from, why, sizeof why) && has(on, "the-first") && asked == 1 && heard == 1 && !strcmp(heard_tag, "GB"),
	   "a picture that fits and can be drawn is on the card, and its system hears");
	png(from, 64, 48, "the-second", 0, true, "what an editor wrote after the end");
	ck(border_share_place("Game Boy", from, why, sizeof why) && has(on, "the-second") && heard == 2, "bytes after its end mark are not held against it");

	png(from, 64, 48, "cut-short", 0, false, NULL);
	ck(!border_share_place("Game Boy", from, why, sizeof why) && !strcmp(why, T(S_HARE_BORDER_NOT_PNG)) && has(on, "the-second"),
	   "one with no end mark did not arrive whole");
	png(from, 64, 48, "IEND-in-the-picture", 4000, false, NULL);
	ck(!border_share_place("Game Boy", from, why, sizeof why) && !strcmp(why, T(S_HARE_BORDER_NOT_PNG)), "nor one whose last chunk says more than the file has");
	png(from, 32, 32, "small", 0, true, NULL);
	ck(!border_share_place("Game Boy", from, why, sizeof why) && strstr(why, "32") && strstr(why, "64"), "one of another shape is refused with the two sizes");
	ck(asked == 2 && heard == 2, "and none of those was decoded or told");

	can_draw = false;
	png(from, 64, 48, "no-picture-inside", 0, true, NULL);
	ck(!border_share_place("Game Boy", from, why, sizeof why) && !strcmp(why, T(S_HARE_BORDER_NOT_READ)) && strcmp(why, T(S_HARE_BORDER_NOT_PNG)),
	   "a PNG that the handheld cannot draw is refused, with a sentence of its own");
	ck(asked == 3 && heard == 2 && has(on, "the-second"), "the card and the system's Border stay as they were");

	border_share_begin(card, 64, 48, &sys, 1, NULL, placed);
	ck(border_share_place("Game Boy", from, why, sizeof why) && has(on, "no-picture-inside"), "with nobody to ask (tools/portal-serve.c), its head and end are enough");
	border_share_end();
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", card);
	if (system(cmd) != 0) printf("  (left %s)\n", card);
	printf("%s: borders from the page, %d checks\n", fails ? "FAIL" : "ok", checks);
	return fails != 0;
}
