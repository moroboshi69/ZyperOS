/* portkeys's side of an app's send to another handheld, less the pipes and
 * the pages (tools/pksend.h): the keeper's line as portkeys reads it, in
 * the pieces a pipe gives, held to a file of this run; and the word for
 * the keeper from the launcher's exit status.
 */
#include "pksend.h"

#include "portmenu.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CK(ok, ...) do { if (ok) printf("  ok   "); else { printf("  FAIL "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)

#define DIR "/run/zyperos/app_send"

static struct pk_send S;
static unsigned n;
static char name[64], file[200];

/* All of `bytes` fed in pieces of `piece`: how many requests came out, the
 * last one left in n, name and file */
static int feed(const char *bytes, size_t piece)
{
	const size_t len = strlen(bytes);
	size_t at = 0, part, used;
	int requests = 0;
	bool got;

	while (at < len) {
		part = len - at < piece ? len - at : piece;
		used = pk_send_feed(&S, DIR, bytes + at, part, &got, &n, name, sizeof name, file, sizeof file);
		if (!used) return -1;
		at += used;
		requests += got;
	}
	return requests;
}

int main(void)
{
	char line[SENDLINK_LINE + 64], big[SENDLINK_LINE * 2 + 8], two[2 * (SENDLINK_LINE + 64)];
	size_t len, piece;
	int all = 0;

	printf("the keeper's line, as a pipe gives it\n");
	pk_send_init(&S);
	len = sendlink_ask(line, sizeof line, 7, "files", DIR "/list.7");
	CK(len && feed(line, sizeof line) == 1 && n == 7 && !strcmp(name, "files") && !strcmp(file, DIR "/list.7"),
	   "a whole line in one read: the request's number, the app and the file");
	for (piece = 1; piece < len; piece++) {
		n = 0;
		all += feed(line, piece) == 1 && n == 7 && !strcmp(file, DIR "/list.7");
	}
	CK(all == (int)len - 1, "the same line in pieces of every size, a byte at a time too: one request each time");
	n = 0;
	CK(feed("send 9\tfiles\t" DIR "/list.9", 64) == 0 && n == 0, "a line without its end is no request yet");
	CK(feed("\n", 1) == 1 && n == 9, "and is one when its end comes");
	sendlink_ask(line, sizeof line, 11, "files", DIR "/list.11");
	snprintf(two, sizeof two, "%s", line);
	sendlink_ask(line, sizeof line, 12, "books", DIR "/list.12");
	strncat(two, line, sizeof two - strlen(two) - 1);
	CK(feed(two, sizeof two) == 2 && n == 12 && !strcmp(name, "books"), "two lines in one read are two requests, in their order");

	printf("what is no request\n");
	n = 0;
	CK(feed("taken 7\n", 64) == 0 && feed("end 7 sent\n", 64) == 0 && feed("\n", 64) == 0 && feed("send\n", 64) == 0 &&
	   feed("send 7\n", 64) == 0 && feed("send 7\tfiles\n", 64) == 0 && feed("hello\n", 64) == 0,
	   "portkeys's own lines, an empty line and half a request");
	memset(big, 'a', sizeof big - 1);
	big[sizeof big - 1] = '\0';
	memcpy(big, "send 5\tfiles\t" DIR "/", strlen("send 5\tfiles\t" DIR "/"));
	big[sizeof big - 2] = '\n';
	CK(feed(big, 97) == 0, "a line longer than any of the keeper's is dropped to its end");
	{
		/* A line whose first part, as long as a line may be, reads as a
		 * request of its own: what is cut off would change the file */
		static char longname[SENDLINK_LINE * 2], cut[SENDLINK_LINE * 2];
		const size_t head = strlen("send 5\t"), tail = strlen("\t" DIR "/list.5"), fill = SENDLINK_LINE - 1 - head - tail;
		size_t used, at = 0;
		bool got = false, any = false;

		memcpy(cut, "send 5\t", head);
		memset(cut + head, 'n', fill);
		memcpy(cut + head + fill, "\t" DIR "/list.5", tail);
		memcpy(cut + head + fill + tail, "99\n", 4);
		while (at < strlen(cut)) {
			used = pk_send_feed(&S, DIR, cut + at, strlen(cut) - at, &got, &n, longname, sizeof longname, file, sizeof file);
			at += used ? used : 1;
			any = any || got;
		}
		CK(!any, "also where its first part alone would read as a request for another file");
	}
	sendlink_ask(line, sizeof line, 13, "files", DIR "/list.13");
	CK(feed(line, 5) == 1 && n == 13, "and the line after it is read as a line");

	printf("a file of this run alone\n");
	CK(pk_send_file_in(DIR, DIR "/list.1") && pk_send_file_in(DIR, DIR "/list.4294967295"), "the keeper's file for a request, by its name");
	CK(!pk_send_file_in(DIR, "/run/zyperos/app_send2/list.1") && !pk_send_file_in(DIR, "/run/zyperos/list.1") &&
	   !pk_send_file_in(DIR, "/mnt/SDCARD/list.1") && !pk_send_file_in(DIR, DIR "xlist.1") && !pk_send_file_in(DIR, "run/zyperos/app_send/list.1"),
	   "a file of that name in another folder is not one");
	CK(!pk_send_file_in(DIR, DIR "/ask") && !pk_send_file_in(DIR, DIR "/said") && !pk_send_file_in(DIR, DIR "/list.") &&
	   !pk_send_file_in(DIR, DIR "/list.1x") && !pk_send_file_in(DIR, DIR "/list.-1") && !pk_send_file_in(DIR, DIR "/list.01") &&
	   !pk_send_file_in(DIR, DIR "/list.12345678901") && !pk_send_file_in(DIR, DIR "/xlist.1") && !pk_send_file_in(DIR, DIR),
	   "nor the pipes, a name with no number, a number with a letter, a sign or a zero in front, one too long");
	CK(!pk_send_file_in(DIR, DIR "/list.1/x") && !pk_send_file_in(DIR, DIR "/../app_send/list.1") &&
	   !pk_send_file_in(DIR, DIR "//list.1") && !pk_send_file_in(DIR, DIR "/sub/list.1"),
	   "nor a path that goes through that folder to another place");
	CK(!pk_send_file_in(NULL, DIR "/list.1") && !pk_send_file_in("", "/list.1") && !pk_send_file_in("run", "run/list.1") &&
	   !pk_send_file_in(DIR, NULL), "with no folder for the run, or one that is not a whole path, no file is one");
	n = 0;
	sendlink_ask(line, sizeof line, 21, "files", "/mnt/SDCARD/Roms/a.zip");
	CK(feed(line, 64) == 0 && n == 21, "a line that is well made and names a file elsewhere is no request: no page is started on it");
	sendlink_ask(line, sizeof line, 22, "files", DIR "/list.22");
	CK(feed(line, 64) == 1 && n == 22, "and the next line of the keeper's is one");

	printf("the word for the keeper\n");
	CK(pk_send_end(true, PORT_MENU_SEND_SENT) == SENDLINK_SENT && pk_send_end(true, PORT_MENU_SEND_PART) == SENDLINK_PART &&
	   pk_send_end(true, PORT_MENU_SEND_NONE) == SENDLINK_NONE && pk_send_end(true, PORT_MENU_SEND_REFUSED) == SENDLINK_REFUSED,
	   "the pages' four ends are the keeper's four words");
	CK(pk_send_end(false, PORT_MENU_SEND_SENT) == SENDLINK_REFUSED && pk_send_end(false, -1) == SENDLINK_REFUSED,
	   "no page was started (nothing holds the display, the launcher is not there): refused, whatever the number");
	CK(pk_send_end(true, PORT_MENU_QUIT) == SENDLINK_NONE && pk_send_end(true, PORT_MENU_POWER) == SENDLINK_NONE,
	   "the player left the app or turned the handheld off from a page: none");
	CK(pk_send_end(true, -1) == SENDLINK_NONE && pk_send_end(true, 127) == SENDLINK_NONE && pk_send_end(true, 0) == SENDLINK_NONE &&
	   pk_send_end(true, 1) == SENDLINK_NONE && pk_send_end(true, PORT_MENU_CONTINUE) == SENDLINK_NONE &&
	   pk_send_end(true, PORT_MENU_RESET) == SENDLINK_NONE && pk_send_end(true, PORT_MENU_RESTART) == SENDLINK_NONE,
	   "the launcher broke, did not start, or ended with a status that is no end of a send: none, never sent");
	CK(PORT_MENU_SEND_SENT != PORT_MENU_CONTINUE && PORT_MENU_SEND_SENT != PORT_MENU_QUIT && PORT_MENU_SEND_SENT > PORT_MENU_RESTART &&
	   PORT_MENU_SEND_REFUSED < 126, "the four statuses are none of the menu's, and none that a shell gives a program that did not start");

	printf("pksend: %d failed\n", fails);
	return fails != 0;
}
