/* The words between an app's keeper and portkeys for a send, and what the
 * keeper does when something goes wrong (src/sendlink.h): both ends driven
 * by hand, on a clock moved by hand.
 */
#include "sendlink.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CK(ok, ...) do { if (ok) printf("  ok   "); else { printf("  FAIL "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)

/* A line as the other end reads it: without its line break */
static const char *read_line(char *line)
{
	size_t n = strlen(line);

	if (n && line[n - 1] == '\n') line[n - 1] = '\0';
	return line;
}

int main(void)
{
	char line[SENDLINK_LINE + 64], name[64], file[512], longfile[SENDLINK_LINE + 8];
	enum sendlink_end end = SENDLINK_SENT;
	struct sendlink l;
	unsigned n = 0;
	size_t len;

	printf("the three lines\n");
	len = sendlink_ask(line, sizeof line, 7, "Files", "/run/zyperos/cards.412/send.7");
	CK(len && line[len - 1] == '\n' && !strcmp(line, "send 7\tFiles\t/run/zyperos/cards.412/send.7\n"), "the keeper's line: a number, the app's name, the file");
	CK(sendlink_ask_read(read_line(line), &n, name, sizeof name, file, sizeof file) && n == 7 && !strcmp(name, "Files") &&
	   !strcmp(file, "/run/zyperos/cards.412/send.7"), "and portkeys reads the three back");
	len = sendlink_ask(line, sizeof line, 8, "My Files 2", "/run/a b/send.8");
	CK(len && sendlink_ask_read(read_line(line), &n, name, sizeof name, file, sizeof file) && !strcmp(name, "My Files 2") && !strcmp(file, "/run/a b/send.8"),
	   "a name and a path with spaces come back whole");
	CK(!sendlink_ask(line, sizeof line, 1, "Fi\tles", "/f") && !sendlink_ask(line, sizeof line, 1, "Files\n", "/f") &&
	   !sendlink_ask(line, sizeof line, 1, "", "/f") && !sendlink_ask(line, sizeof line, 1, "Files", "f") &&
	   !sendlink_ask(line, sizeof line, 1, "Files", "/a\nend 1 sent") && !sendlink_ask(line, sizeof line, 1, NULL, "/f"),
	   "no line for a name or a file with a tab or a line break in it, an empty name, a file not named from /");
	memset(longfile, 'a', sizeof longfile - 1);
	longfile[0] = '/';
	longfile[sizeof longfile - 1] = '\0';
	CK(!sendlink_ask(line, sizeof line, 1, "Files", longfile), "nor one longer than a line");
	CK(!sendlink_ask_read("send 7 Files /f", &n, name, sizeof name, file, sizeof file) &&
	   !sendlink_ask_read("send x\tFiles\t/f", &n, name, sizeof name, file, sizeof file) &&
	   !sendlink_ask_read("send 7\tFiles\tf", &n, name, sizeof name, file, sizeof file) &&
	   !sendlink_ask_read("send 7\t\t/f", &n, name, sizeof name, file, sizeof file) &&
	   !sendlink_ask_read("taken 7", &n, name, sizeof name, file, sizeof file) &&
	   !sendlink_ask_read("send 12345678901\tFiles\t/f", &n, name, sizeof name, file, sizeof file),
	   "what is no such line is read as none: no tabs, no number, a file not from /, no name, another line, a number too long");
	len = sendlink_taken(line, sizeof line, 7);
	CK(len && !strcmp(line, "taken 7\n"), "portkeys's first line");
	len = sendlink_ended(line, sizeof line, 7, SENDLINK_PART);
	CK(len && !strcmp(line, "end 7 part\n") && !sendlink_ended(line, sizeof line, 7, (enum sendlink_end)9), "and its last, with one of four ends");

	printf("a send that goes well\n");
	sendlink_init(&l);
	CK(sendlink_begin(&l, 7, 1000) && !sendlink_begin(&l, 8, 1001), "one request at a time");
	CK(sendlink_step(&l, NULL, false, 1500, &end) == SENDLINK_WAIT, "nothing yet: the keeper waits");
	CK(sendlink_step(&l, "taken 7", false, 1600, &end) == SENDLINK_WAIT && l.at == SENDLINK_TAKEN, "portkeys took it: the pages are up");
	CK(sendlink_step(&l, NULL, false, 600000, &end) == SENDLINK_WAIT, "ten minutes on a page are no fault: files move as long as they take");
	CK(sendlink_step(&l, "end 7 sent", false, 600100, &end) == SENDLINK_OVER && end == SENDLINK_SENT && l.at == SENDLINK_IDLE,
	   "its end: the request is over, and the app is told sent");
	CK(sendlink_begin(&l, 8, 700000), "and the next one can be asked");

	printf("a pipe that nobody reads\n");
	CK(sendlink_step(&l, NULL, false, 700000 + SENDLINK_TAKE_MS - 1, &end) == SENDLINK_WAIT, "inside %d ms the keeper waits for portkeys to take it", SENDLINK_TAKE_MS);
	end = SENDLINK_SENT;
	CK(sendlink_step(&l, NULL, false, 700000 + SENDLINK_TAKE_MS, &end) == SENDLINK_OVER && end == SENDLINK_REFUSED && l.at == SENDLINK_IDLE,
	   "after it the request ends refused: the app was never stopped, so nothing is continued");

	printf("portkeys goes away\n");
	sendlink_begin(&l, 9, 800000);
	end = SENDLINK_SENT;
	CK(sendlink_step(&l, NULL, true, 800100, &end) == SENDLINK_OVER && end == SENDLINK_REFUSED, "before it took the line: refused, the app runs as it did");
	sendlink_begin(&l, 10, 810000);
	sendlink_step(&l, "taken 10", false, 810100, &end);
	end = SENDLINK_SENT;
	CK(sendlink_step(&l, NULL, true, 815000, &end) == SENDLINK_OVER_CONTINUE && end == SENDLINK_NONE && l.at == SENDLINK_IDLE,
	   "after it took the line, in the middle of a page: the keeper continues the app itself and ends the request with none");
	sendlink_begin(&l, 11, 820000);
	end = SENDLINK_SENT;
	CK(sendlink_step(&l, "taken 11", true, 820100, &end) == SENDLINK_OVER_CONTINUE && end == SENDLINK_NONE,
	   "its \"taken\" and its going in one look: the app may be stopped, so it is continued");

	printf("portkeys started again between the ask and the answer\n");
	sendlink_begin(&l, 12, 830000);
	sendlink_step(&l, "taken 12", false, 830100, &end);
	sendlink_step(&l, NULL, true, 831000, &end);
	CK(l.at == SENDLINK_IDLE && sendlink_begin(&l, 13, 840000), "the old one's request is over, and a new one is asked of the new portkeys");
	end = SENDLINK_SENT;
	CK(sendlink_step(&l, "end 12 sent", false, 840100, &end) == SENDLINK_WAIT && sendlink_step(&l, "taken 12", false, 840200, &end) == SENDLINK_WAIT &&
	   l.at == SENDLINK_ASKED && end == SENDLINK_SENT,
	   "a line of the earlier request, late: dropped, it ends and takes nothing");
	CK(sendlink_step(&l, "taken 13", false, 840300, &end) == SENDLINK_WAIT && sendlink_step(&l, "end 13 none", false, 850000, &end) == SENDLINK_OVER &&
	   end == SENDLINK_NONE, "the new request goes its own way to its own end");

	printf("lines that are no lines\n");
	sendlink_begin(&l, 14, 900000);
	sendlink_step(&l, "taken 14", false, 900100, &end);
	CK(sendlink_step(&l, "end 14 all", false, 900200, &end) == SENDLINK_WAIT && sendlink_step(&l, "end 14", false, 900300, &end) == SENDLINK_WAIT &&
	   sendlink_step(&l, "end 14 sent now", false, 900400, &end) == SENDLINK_WAIT && sendlink_step(&l, "", false, 900500, &end) == SENDLINK_WAIT &&
	   sendlink_step(&l, "taken 14 x", false, 900600, &end) == SENDLINK_WAIT && l.at == SENDLINK_TAKEN,
	   "an end that is none of the four, half a line, a line with more on it: the keeper waits on");
	CK(sendlink_step(&l, "end 14 refused", false, 900700, &end) == SENDLINK_OVER && end == SENDLINK_REFUSED, "until a whole one comes");
	end = SENDLINK_SENT;
	CK(sendlink_step(&l, "end 14 sent", true, 900800, &end) == SENDLINK_WAIT && end == SENDLINK_SENT, "with no request asked, a line and a closed pipe do nothing");
	sendlink_begin(&l, 15, 910000);
	CK(sendlink_step(&l, "end 15 part", false, 910100, &end) == SENDLINK_OVER && end == SENDLINK_PART,
	   "an end with no \"taken\" before it is an end: portkeys showed no page and says why");

	printf("sendlink: %d failed\n", fails);
	return fails != 0;
}
