/* SPDX-License-Identifier: GPL-3.0-only */
/* An app's send at its keeper (src/sendkeep.h), on real pipes and files in
 * a scratch folder, with a clock moved by hand. The check is the app (it
 * hands over the records an app writes) and portkeys (it reads the
 * keeper's line and writes the answers). */
#include "sendkeep.h"
#include "zyrun.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails;
#define CK(ok, ...) do { if (ok) printf("  ok   "); else { printf("  FAIL "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)

static char T[PATH_MAX], root1[PATH_MAX + 16], run[PATH_MAX + 16];
static struct sendkeep K;
static int pk_read = -1, pk_write = -1;   /* portkeys's ends of the two pipes */

static void make(const char *root, const char *rel, bool folder)
{
	char path[PATH_MAX + 64];
	int fd;

	snprintf(path, sizeof path, "%s/%s", root, rel);
	if (folder) { mkdir(path, 0755); return; }
	if ((fd = open(path, O_CREAT | O_WRONLY | O_TRUNC, 0644)) >= 0) { if (write(fd, "x", 1) != 1) fails++; close(fd); }
}

/* The app's records */
static int path_of(uint32_t id, const char *path)
{
	struct cardask ask;
	int answer = 99;

	memset(&ask, 0, sizeof ask);
	ask.what = CARDASK_SEND_PATH;
	ask.id = id;
	strcpy(ask.a, "+");
	snprintf(ask.b, sizeof ask.b, "%s", path);
	return sendkeep_asked(&K, &ask, 0, &answer) ? answer : 98;
}

static int send_of(uint32_t id, int count, long now)
{
	struct cardask ask;
	int answer = 99;

	memset(&ask, 0, sizeof ask);
	ask.what = CARDASK_SEND;
	ask.id = id;
	snprintf(ask.a, sizeof ask.a, "%d", count);
	return sendkeep_asked(&K, &ask, now, &answer) ? answer : 98;
}

/* The two files of the card, as one list with the number `id`, and its send */
static int two(uint32_t id, long now)
{
	path_of(id, ZYRUN_CARD "/Trip/day one.jpg");
	path_of(id, ZYRUN_CARD "/notes.txt");
	return send_of(id, 2, now);
}

/* What portkeys reads of the keeper's line, "" for nothing */
static const char *pk_line(void)
{
	static char line[SENDLINK_LINE + 8];
	ssize_t n = pk_read >= 0 ? read(pk_read, line, sizeof line - 1) : -1;

	line[n > 0 ? n : 0] = '\0';
	return line;
}

static bool pk_says(const char *line)
{
	return pk_write >= 0 && write(pk_write, line, strlen(line)) == (ssize_t)strlen(line);
}

static int files_in_run(void)
{
	char path[PATH_MAX + 64];
	struct stat st;
	unsigned i;
	int n = 0;

	for (i = 1; i < 40; i++) {
		snprintf(path, sizeof path, "%s/list.%u", run, i);
		n += lstat(path, &st) == 0;
	}
	return n;
}

int main(int argc, char **argv)
{
	char path[PATH_MAX + 64], want[PATH_MAX * 2 + 64], got[PATH_MAX * 2 + 64], line[PATH_MAX + 128], file[PATH_MAX + 64];
	struct cardask other;
	struct stat st;
	uint32_t id = 0;
	int result = -9, r, answer, fd;
	ssize_t n;
	long t = 100000;

	if (argc != 2) return 2;
	/* As the keeper has it (tools/zyapp.c) */
	signal(SIGPIPE, SIG_IGN);
	/* Whole paths, as the keeper has them: its folder for a run and the
	 * cards' tops are named from / */
	mkdir(argv[1], 0755);
	if (!realpath(argv[1], T)) { printf("  FAIL the scratch folder %s: %s\n", argv[1], strerror(errno)); return 1; }
	snprintf(root1, sizeof root1, "%s/card", T);
	snprintf(run, sizeof run, "%s/run", T);
	mkdir(root1, 0755); mkdir(run, 0700);
	make(root1, "Trip", true); make(root1, "Trip/day one.jpg", false); make(root1, "notes.txt", false);
	make(root1, "ZyperOS", true); make(root1, "ZyperOS/zyperos.db", false);
	snprintf(path, sizeof path, "%s/" SENDKEEP_ASK, run);
	if (mkfifo(path, 0600) != 0 || (pk_read = open(path, O_RDONLY | O_NONBLOCK)) < 0) { printf("  FAIL the check's own pipe: %s\n", strerror(errno)); return 1; }
	snprintf(path, sizeof path, "%s/" SENDKEEP_SAID, run);
	if (mkfifo(path, 0600) != 0) { printf("  FAIL the check's own pipe: %s\n", strerror(errno)); return 1; }

	printf("a send that goes well\n");
	sendkeep_init(&K, run, "files");
	K.root[0] = root1;
	CK(sendkeep_fd(&K) >= 0 && (pk_write = open(path, O_WRONLY | O_NONBLOCK)) >= 0, "the keeper reads portkeys's pipe, and portkeys has its end of it");
	memset(&other, 0, sizeof other);
	other.what = CARDASK_MAKE;
	other.id = 3;
	strcpy(other.a, "Comics");
	answer = 77;
	CK(!sendkeep_asked(&K, &other, t, &answer), "a record that is no send's is not taken here: a card's change is its caller's");
	CK(path_of(7, ZYRUN_CARD "/Trip/day one.jpg") == -1 && path_of(7, ZYRUN_CARD "/notes.txt") == -1 && !pk_line()[0],
	   "a path of a list is kept, and nothing is answered and nothing asked of portkeys for it");
	r = send_of(7, 2, t);
	snprintf(file, sizeof file, "%s/list.1", run);
	snprintf(line, sizeof line, "send 1\tfiles\t%s\n", file);
	CK(r == -1 && !strcmp(pk_line(), line), "the request: no answer yet, and portkeys has one line with a number, the app's id and the file of paths");
	n = (fd = open(file, O_RDONLY)) >= 0 ? read(fd, got, sizeof got) : -1;
	if (fd >= 0) close(fd);
	r = snprintf(want, sizeof want, "%s/Trip/day one.jpg%c%s/notes.txt%c", root1, 0, root1, 0);
	CK(n == r && !memcmp(got, want, (size_t)r) && lstat(file, &st) == 0 && S_ISREG(st.st_mode) && (st.st_mode & 0777) == 0600,
	   "the file holds the REAL paths, a zero byte after each, and is the keeper's alone to read (0600)");
	CK(sendkeep_wait(&K, t) == SENDLINK_TAKE_MS && sendkeep_tick(&K, t + 500, false, false, &id, &result) == SENDKEEP_NOTHING,
	   "the keeper waits for portkeys to take the line, %d ms at the most", SENDLINK_TAKE_MS);
	CK(pk_says("taken 1\n") && sendkeep_tick(&K, t + 600, true, false, &id, &result) == SENDKEEP_NOTHING && sendkeep_wait(&K, t + 600) == -1,
	   "portkeys took it: the pages are up, and the keeper waits with no clock");
	CK(sendkeep_tick(&K, t + 600000, false, false, &id, &result) == SENDKEEP_NOTHING, "ten minutes on a page are no fault");
	CK(pk_says("end 1 part\n") && sendkeep_tick(&K, t + 600100, true, false, &id, &result) == SENDKEEP_ANSWER && id == 7 &&
	   result == CARDASK_SEND_PART && lstat(file, &st) != 0 && files_in_run() == 0,
	   "portkeys's end: the app's answer for its own number (some were sent), and the file of paths is gone");
	t += 600100;

	printf("how often\n");
	CK(two(8, t + 1) == -1 && !pk_line()[0] && files_in_run() == 0 && sendkeep_wait(&K, t + 1) == SENDGATE_GAP_MS - 1,
	   "a send asked right after one's end is not refused: it waits its turn, with no real path written down and nothing asked of portkeys yet");
	CK(two(9, t + 2) == CARDASK_SEND_REFUSED && files_in_run() == 0, "one more while that one waits is refused: one at a time");
	CK(sendkeep_tick(&K, t + SENDGATE_GAP_MS - 1, false, false, &id, &result) == SENDKEEP_NOTHING && !pk_line()[0] &&
	   sendkeep_wait(&K, t + SENDGATE_GAP_MS - 1) == 1, "for %d ms after the last one's end no page comes", SENDGATE_GAP_MS);
	CK(sendkeep_tick(&K, t + SENDGATE_GAP_MS, false, false, &id, &result) == SENDKEEP_NOTHING && strstr(pk_line(), "send 2\tfiles\t") &&
	   sendkeep_wait(&K, t + SENDGATE_GAP_MS) == SENDLINK_TAKE_MS && files_in_run() == 1,
	   "then its turn comes: its list is judged again and written down, and portkeys is asked, with no new word of the app's");
	t += SENDGATE_GAP_MS;
	CK(two(11, t + 10) == CARDASK_SEND_REFUSED && files_in_run() == 1,
	   "a second send while one is at work is refused, and the one at work keeps its file");

	printf("a pipe that nobody answers\n");
	CK(sendkeep_tick(&K, t + SENDLINK_TAKE_MS - 1, false, false, &id, &result) == SENDKEEP_NOTHING, "portkeys says nothing: the keeper waits its time");
	id = 0;
	CK(sendkeep_tick(&K, t + SENDLINK_TAKE_MS, false, false, &id, &result) == SENDKEEP_ANSWER && id == 8 &&
	   result == CARDASK_SEND_REFUSED && files_in_run() == 0,
	   "after %d ms the request ends refused: the app was never stopped, so nothing is continued, and the file is gone", SENDLINK_TAKE_MS);
	t += SENDLINK_TAKE_MS + SENDGATE_GAP_MS;

	printf("portkeys goes away in the middle of a page\n");
	CK(two(12, t) == -1 && pk_line()[0] && pk_says("taken 3\n") && sendkeep_tick(&K, t + 50, true, false, &id, &result) == SENDKEEP_NOTHING,
	   "a send that portkeys took (its third line)");
	close(pk_write);
	pk_write = -1;
	id = 0;
	CK(sendkeep_tick(&K, t + 4000, false, true, &id, &result) == SENDKEEP_CONTINUE && id == 12 && result == CARDASK_SEND_NONE &&
	   files_in_run() == 0,
	   "its end of the pipe closes: the app is to be CONTINUED by the keeper, the answer is none, and the file is gone");
	t += 4000 + SENDGATE_GAP_MS;

	printf("portkeys started again\n");
	snprintf(path, sizeof path, "%s/" SENDKEEP_SAID, run);
	CK(sendkeep_fd(&K) >= 0 && (pk_write = open(path, O_WRONLY | O_NONBLOCK)) >= 0, "the keeper reads the pipe anew, and the new portkeys has its end");
	CK(two(13, t) == -1 && strstr(pk_line(), "send 4\tfiles\t"), "a new send goes to it, with the next number");
	CK(pk_says("end 3 sent\n") && sendkeep_tick(&K, t + 10, true, false, &id, &result) == SENDKEEP_NOTHING && files_in_run() == 1,
	   "a line of the earlier request, late: dropped, it ends nothing");
	id = 0;
	CK(pk_says("taken 4\nend 4 sent\n") && sendkeep_tick(&K, t + 20, true, false, &id, &result) == SENDKEEP_ANSWER && id == 13 &&
	   result == CARDASK_DONE, "its own two lines, read in one look: all were sent");
	t += 20 + SENDGATE_GAP_MS;
	CK(two(14, t) == -1 && pk_line()[0] && pk_says("taken 5\nend 5 none\n") &&
	   sendkeep_tick(&K, t + 5, true, false, &id, &result) == SENDKEEP_ANSWER && result == CARDASK_SEND_NONE, "and none");
	t += 5 + SENDGATE_GAP_MS;

	printf("what is refused with no page\n");
	path_of(20, ZYRUN_CARD "/Trip/day one.jpg");
	path_of(20, ZYRUN_CARD "/ZyperOS/zyperos.db");
	CK(send_of(20, 2, t) == CARDASK_SEND_REFUSED && !pk_line()[0] && files_in_run() == 0,
	   "a list with one path that may not be sent (the system's own): refused whole, no file, nothing asked");
	path_of(21, ZYRUN_CARD "/notes.txt");
	CK(send_of(21, 2, t) == CARDASK_SEND_REFUSED && !pk_line()[0], "a request that says another count than came");
	path_of(22, ZYRUN_CARD "/notes.txt");
	CK(send_of(23, 1, t) == CARDASK_SEND_REFUSED && !pk_line()[0], "a request with another number than its list's");
	CK(send_of(24, 1, t) == CARDASK_SEND_REFUSED, "a request with no list at all");
	CK(two(25, t) == -1 && pk_line()[0] && pk_says("taken 6\nend 6 sent\n") && sendkeep_tick(&K, t + 5, true, false, &id, &result) == SENDKEEP_ANSWER,
	   "none of these took the gate: a good send right after them is taken");
	t += 5 + SENDGATE_GAP_MS;
	make(T, "elsewhere", false);
	snprintf(file, sizeof file, "%s/elsewhere", T);
	snprintf(path, sizeof path, "%s/list.7", run);
	if (symlink(file, path) != 0) printf("  (no link could be made here)\n");
	CK(two(26, t) == CARDASK_SEND_REFUSED && !pk_line()[0] && lstat(path, &st) == 0 && S_ISLNK(st.st_mode) &&
	   stat(file, &st) == 0 && st.st_size == 1,
	   "a link where the file of paths would be made: refused, and the file the link leads to is as it was");
	unlink(path);
	t += SENDGATE_GAP_MS;
	close(pk_read);
	pk_read = -1;
	CK(two(27, t) == CARDASK_SEND_REFUSED && files_in_run() == 0,
	   "nobody reads the keeper's pipe (no portkeys): refused at once, the app was never stopped, and no file is left");
	id = 0;
	CK(two(28, t + 1) == -1 && files_in_run() == 0 && sendkeep_tick(&K, t + 1 + SENDGATE_GAP_MS, false, false, &id, &result) == SENDKEEP_ANSWER &&
	   id == 28 && result == CARDASK_SEND_REFUSED && files_in_run() == 0,
	   "one that waited its turn, and nobody takes it when the turn comes: refused then, with its own number, and no file is left");
	t += 1 + SENDGATE_GAP_MS;
	{
		/* What the app named is another thing when its turn comes: a link
		 * where the file was. Judged again then, and refused. */
		char was[PATH_MAX + 64], kept_[PATH_MAX + 64];

		snprintf(was, sizeof was, "%s/notes.txt", root1);
		snprintf(kept_, sizeof kept_, "%s/notes.kept", root1);
		id = 0;
		CK(two(29, t + 1) == -1 && rename(was, kept_) == 0 && symlink("/etc/hosts", was) == 0 &&
		   sendkeep_tick(&K, t + 1 + SENDGATE_GAP_MS, false, false, &id, &result) == SENDKEEP_ANSWER && id == 29 &&
		   result == CARDASK_SEND_REFUSED && files_in_run() == 0,
		   "a file of the list made a link while its send waited its turn: judged again at the turn and refused, no real path written, nothing asked");
		unlink(was);
		rename(kept_, was);
		CK(two(30, t + 2 + SENDGATE_GAP_MS) == CARDASK_SEND_REFUSED, "and nothing waits behind that one: the next is its own request");
	}
	{
		/* A file of the second card, and the card leaves while its send
		 * waits its turn: judged with the cards of its turn, and refused */
		char root2[PATH_MAX + 64], song[PATH_MAX + 128];
		FILE *made;

		snprintf(root2, sizeof root2, "%s-card2", root1);
		mkdir(root2, 0755);
		snprintf(song, sizeof song, "%s/song.mp3", root2);
		if ((made = fopen(song, "w"))) { fputs("la", made); fclose(made); }
		K.root[1] = root2;
		snprintf(path, sizeof path, "%s/" SENDKEEP_ASK, run);
		pk_read = open(path, O_RDONLY | O_NONBLOCK);
		t += 10 * SENDGATE_GAP_MS;
		id = 0;
		path_of(31, ZYRUN_CARD2 "/song.mp3");
		CK(pk_read >= 0 && send_of(31, 1, t) == -1 && strstr(pk_line(), "\tfiles\t") &&
		   sendkeep_tick(&K, t + SENDLINK_TAKE_MS, false, false, &id, &result) == SENDKEEP_ANSWER && id == 31,
		   "a file of the second card: its send is asked of portkeys (which says nothing here, so it ends)");
		t += SENDLINK_TAKE_MS;
		path_of(32, ZYRUN_CARD2 "/song.mp3");
		id = 0;
		r = send_of(32, 1, t + 1);
		K.root[1] = NULL;
		CK(r == -1 && sendkeep_tick(&K, t + 1 + SENDGATE_GAP_MS, false, false, &id, &result) == SENDKEEP_ANSWER && id == 32 &&
		   result == CARDASK_SEND_REFUSED && !pk_line()[0] && files_in_run() == 0,
		   "the second card leaves while one more send of that file waits its turn: at its turn the list is judged with the cards as they are, "
		   "refused, and nothing is asked of portkeys");
		unlink(song);
		rmdir(root2);
	}
	sendkeep_end(&K);
	CK(files_in_run() == 0, "the keeper ends: no file is left");

	printf("a handheld that sends nothing for an app\n");
	sendkeep_init(&K, NULL, "files");
	K.root[0] = root1;
	CK(two(30, t) == CARDASK_SEND_REFUSED && sendkeep_fd(&K) < 0 && sendkeep_wait(&K, t) == -1 &&
	   sendkeep_tick(&K, t, false, false, &id, &result) == SENDKEEP_NOTHING,
	   "with no folder for the run: every send is refused, and nothing is opened or waited for");
	sendkeep_end(&K);

	printf("sendkeep: %d failed\n", fails);
	return fails != 0;
}
