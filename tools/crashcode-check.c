/* SPDX-License-Identifier: GPL-3.0-only */
/* Whether a crash's code was still the card's (src/crashcode.h), whole, in
 * child processes that crash on purpose with the launcher's own handler:
 *   - a library with one wrong byte in memory and the right one in its file
 *     is said to differ, with the byte, its place and what the card has;
 *   - the same crash with nothing wrong in memory is said to be the card's;
 *   - a jump to nowhere is said to be in no file, and the record says the
 *     crash, though the backtrace dies in it;
 *   - a crash in memory that no file has (a game's own, with a mark in it, and
 *     the mark on the stack and the heap) keeps none of it: code pages only;
 *   - a caller's page that is not in memory is said so, never read from the
 *     card, which may be gone;
 *   - with no place to write, a full one or none, the crash ends as fast as
 *     without the page;
 *   - a record cut short, or none, says nothing, and each is gone after;
 *   - while the first crash's comparison waits for a slow card, a launcher that
 *     starts finds no record, and one that crashes keeps its own: two crashes,
 *     two reports, each with its own verdict;
 *   - a card that never answers: the report goes without, and no folder stays;
 *   - no crashlog: the record stays under its name;
 *   - a log that takes no word (a card that is gone): the record with its
 *     backtrace and the page are whole all the same;
 *   - the verdict's own words for a card that answers twice in two ways, one
 *     that cannot be read, and a player's file, which is never named.
 * `crashcode-check --crash-code RAW` is the comparison, as the launcher's
 * binary has it. Its first two
 * arguments are the library and a folder; a library on a squashfs goes the
 * way of the system's own */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../src/crashcode.h"
#include "../src/crashrec.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <glob.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#ifdef __linux__
#include <sys/mount.h>
#endif
#include <time.h>
#include <unistd.h>

/* What src/crashcode.c has in place of the system's crashlog, and how long
 * its card takes: from the environment, as the comparison is a process of its
 * own */
const char *crashcode_check_crashlog = "/nonexistent/crashlog";
int         crashcode_check_slow_ms;

static int fails;

static void ck(bool ok, const char *what, const char *got)
{
	if (ok) return;
	fails++;
	fprintf(stderr, "FAIL %s\n  %s\n", what, got ? got : "");
}

static void words(void)
{
	static crashcode_part p;
	static uint8_t a[CRASHCODE_PAGE], b[CRASHCODE_PAGE];
	char out[640];
	int i;

	for (i = 0; i < CRASHCODE_PAGE; i++) a[i] = b[i] = p.mem[i] = (uint8_t)(i * 7);
	p.offset = 0x5000;
	p.in_page = 0x123;
	p.got = CRASHCODE_PAGE;
	strcpy(p.path, "/usr/lib/libSDL2-2.0.so.0.3200.10");
	crashcode_verdict(out, sizeof out, &p, "it stopped at", a, CRASHCODE_PAGE, b, CRASHCODE_PAGE, "");
	ck(strstr(out, "libSDL2-2.0.so.0.3200.10 +0x5123: the same in memory as on the card (4096 bytes)") != NULL,
	   "the same page", out);
	/* The end of a file: the card has 100 bytes, the rest is the kernel's */
	p.mem[200] ^= 1;
	crashcode_verdict(out, sizeof out, &p, "it stopped at", a, 100, b, 100, "");
	ck(strstr(out, "the same in memory as on the card (100 bytes)") != NULL, "a file's last page", out);
	p.mem[200] ^= 1;
	/* Every single byte of the page, one bit wrong: each is found */
	for (i = 0; i < CRASHCODE_PAGE; i++) {
		char at[96];

		p.mem[i] ^= 0x10;
		snprintf(at, sizeof at, ": 1 of 4096 bytes in memory differ, 1 bits; the first at +0x%x,", 0x5000 + i);
		crashcode_verdict(out, sizeof out, &p, "it stopped at", a, CRASHCODE_PAGE, b, CRASHCODE_PAGE, "");
		if (!strstr(out, "NOT THE CARD'S") || !strstr(out, at)) {
			ck(false, "one wrong bit", out);
			p.mem[i] ^= 0x10;
			break;
		}
		p.mem[i] ^= 0x10;
	}
	b[9] ^= 1;
	crashcode_verdict(out, sizeof out, &p, "it stopped at", a, CRASHCODE_PAGE, b, CRASHCODE_PAGE, "");
	ck(strstr(out, "the card gave two different answers") != NULL, "a card with two answers", out);
	crashcode_verdict(out, sizeof out, &p, "called from", a, -1, b, -1, "no way");
	ck(strstr(out, "not compared with the card (no way)") != NULL, "a card not read", out);
	strcpy(p.path, "/mnt/SDCARD/Roms/Ports/My Secret Game/game.bin");
	crashcode_verdict(out, sizeof out, &p, "it stopped at", a, -1, b, -1, "x");
	ck(strstr(out, "another file") && !strstr(out, "Secret") && !strstr(out, "game.bin"), "a player's file", out);
}

#ifdef __linux__
enum { SOUND, PLANTED, NOWHERE, OWN, FAR };

/* What a player's memory holds here, spelt so that no file has it whole */
static void mark(char *out)
{
	int i;

	for (i = 0; i < 16; i++) out[i] = (char)("PMBZFS!TBWF!EBUB"[i] - 1);
}

/* Whether the file has the mark */
static bool has_mark(const char *path)
{
	static char b[sizeof(crashcode_raw) + 64];
	char m[16];
	int fd = open(path, O_RDONLY);
	ssize_t n = fd < 0 ? 0 : read(fd, b, sizeof b), i;

	if (fd >= 0) close(fd);
	mark(m);
	for (i = 0; i + 16 <= n; i++)
		if (!memcmp(b + i, m, 16)) return true;
	return false;
}

/* The library's function, crashed in: with `how`, one byte of it changed in
 * this process's memory first, far from the instruction that stops */
static void crash(const char *lib, int how)
{
	void *h = dlopen(lib, RTLD_NOW);
	void (*f)(int *) = h ? (void (*)(int *))(uintptr_t)dlsym(h, "crashcode_lib_fault") : NULL;
	uint8_t *page = (uint8_t *)((uintptr_t)f & ~(uintptr_t)(CRASHCODE_PAGE - 1));

	if (!f) {
		fprintf(stderr, "no library: %s\n", dlerror());
		_exit(3);
	}
	if (how == PLANTED) {
		if (mprotect(page, CRASHCODE_PAGE, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) _exit(4);
		page[0xabc] ^= 0x04;
		if (mprotect(page, CRASHCODE_PAGE, PROT_READ | PROT_EXEC) != 0) _exit(4);
	}
	if (how == OWN) {
		char stack[64], *heap = malloc(CRASHCODE_PAGE);
		uint8_t *own = mmap(NULL, CRASHCODE_PAGE, PROT_READ | PROT_WRITE | PROT_EXEC,
		                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

		if (!heap || own == MAP_FAILED) _exit(4);
		mark(stack);
		mark(heap);
		mark((char *)own + 64);
		/* The function's first instructions, run from there */
		memcpy(own, (void *)(uintptr_t)f, 32);
		__builtin___clear_cache((char *)own, (char *)own + 32);
		((void (*)(int *))(uintptr_t)own)((int *)(uintptr_t)0x10);
		__asm__ volatile("" : : "r"(stack), "r"(heap) : "memory");
	}
#ifdef __aarch64__
	if (how == FAR) {
		uintptr_t far = (uintptr_t)dlsym(h, "crashcode_lib_far");
		int fd = open(lib, O_RDONLY);

		/* Written a moment ago: a page the disk does not have yet is not let
		 * go. A read-only disk has nothing to write */
		if (fd >= 0) (void)fsync(fd);
		if (!far || fd < 0 || madvise((void *)far, CRASHCODE_PAGE, MADV_DONTNEED) != 0 ||
		    posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED) != 0)
			_exit(4);
		__asm__ volatile("mov x30, %0\n\tstr wzr, [%1]" : : "r"(far + 4), "r"((uintptr_t)0x10) : "x30", "memory");
	}
#endif
	if (how == NOWHERE) ((void (*)(void))(uintptr_t)8)();
	f((int *)(uintptr_t)0x10);
	_exit(5);
}

static void whole(const char *self, const char *lib, const char *dir, int how, char *out, size_t size, int *ms)
{
	char record[300], raw[320];
	struct timespec t0, t1;
	int p[2], st = 0;
	size_t at = 0;
	ssize_t got;
	pid_t kid;

	snprintf(record, sizeof record, "%s/record.txt", dir);
	snprintf(raw, sizeof raw, "%s%s", record, CRASHCODE_END);
	unlink(raw);
	out[0] = '\0';
	clock_gettime(CLOCK_MONOTONIC, &t0);
	if ((kid = fork()) == 0) {
		if (!freopen("/dev/null", "w", stderr)) _exit(6);
		crashrec_install(record, "9.9.9-check");
		crash(lib, how);
	}
	waitpid(kid, &st, 0);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	if (ms) *ms = (int)((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000);
	ck(WIFSIGNALED(st) && WTERMSIG(st) == SIGSEGV, "the child died of its own signal", lib);
	ck(access(raw, R_OK) == 0, "the page is kept", raw);
	{
		char line[8] = "";
		int fd = open(record, O_RDONLY);

		ck(fd >= 0 && read(fd, line, 6) == 6 && !strcmp(line, "crash:"), "the record says the crash", record);
		if (fd >= 0) close(fd);
		unlink(record);
	}
	ck(!has_mark(raw), "nothing of a player's memory in it", raw);
	if (pipe(p) != 0) return;
	if ((kid = fork()) == 0) {
		dup2(p[1], STDERR_FILENO);
		close(p[0]);
		close(p[1]);
		execl(self, self, CRASHCODE_ARG, raw, (char *)NULL);
		_exit(7);
	}
	close(p[1]);
	while (at + 1 < size && (got = read(p[0], out + at, size - 1 - at)) > 0) at += (size_t)got;
	out[at] = '\0';
	close(p[0]);
	waitpid(kid, &st, 0);
	ck(WIFEXITED(st) && WEXITSTATUS(st) == 0, "the comparison ended", out);
	ck(access(raw, F_OK) != 0, "the page is gone after it", raw);
}

/* The fastest of ten crashes with this record, in microseconds */
static long crash_us(const char *lib, const char *record)
{
	long best = -1;
	int i, st;

	for (i = 0; i < 10; i++) {
		struct timespec t0, t1;
		long us;
		pid_t kid;

		clock_gettime(CLOCK_MONOTONIC, &t0);
		if ((kid = fork()) == 0) {
			if (!freopen("/dev/null", "w", stderr)) _exit(6);
			crashrec_install(record, "9.9.9-check");
			crash(lib, SOUND);
		}
		waitpid(kid, &st, 0);
		clock_gettime(CLOCK_MONOTONIC, &t1);
		us = (t1.tv_sec - t0.tv_sec) * 1000000 + (t1.tv_nsec - t0.tv_nsec) / 1000;
		ck(WIFSIGNALED(st) && WTERMSIG(st) == SIGSEGV, "the child died of its own signal", record);
		if (best < 0 || us < best) best = us;
	}
	return best;
}

/* No place for the page: none, and a full one (its file a link would not be
 * followed, so the folder is a full tmpfs, as root only) */
static void no_place(const char *lib, const char *dir)
{
	char gone[320], full[320], file[340], b[4096] = "", got[200];
	long base = crash_us(lib, ""), t_gone, t_full = -1;
	int fd;

	snprintf(gone, sizeof gone, "%s/no-such-folder/record.txt", dir);
	t_gone = crash_us(lib, gone);
	snprintf(full, sizeof full, "%s/full", dir);
	if (mkdir(full, 0700) == 0 && mount("none", full, "tmpfs", 0, "size=16k") == 0) {
		snprintf(file, sizeof file, "%s/fill", full);
		if ((fd = open(file, O_WRONLY | O_CREAT, 0600)) >= 0) {
			while (write(fd, b, sizeof b) > 0) { }
			close(fd);
		}
		snprintf(file, sizeof file, "%s/record.txt", full);
		t_full = crash_us(lib, file);
		umount2(full, MNT_DETACH);
	}
	rmdir(full);
	snprintf(got, sizeof got, "%ld us without the page, %ld us with no folder, %ld us with a full one", base, t_gone,
	         t_full);
	printf("check-crashcode: a crash takes %s\n", got);
	if (t_full < 0) printf("  skipped: a full folder for the page, not root\n");
	ck(t_gone < base + 50000 && t_full < base + 50000, "no place for the page, and as fast", got);
}

static char *slurp(const char *path, char *b, size_t size)
{
	int fd = open(path, O_RDONLY);
	ssize_t n = fd < 0 ? 0 : read(fd, b, size - 1);

	if (fd >= 0) close(fd);
	b[n > 0 ? n : 0] = '\0';
	return b;
}

static size_t count(const char *pattern, char *first, size_t size)
{
	glob_t g;
	size_t n = glob(pattern, 0, NULL, &g) == 0 ? g.gl_pathc : 0;

	if (first && n) snprintf(first, size, "%s", g.gl_pathv[0]);
	if (n) globfree(&g);
	return n;
}

/* Up to 8 s for so many files */
static bool come(const char *pattern, size_t want)
{
	int i;

	for (i = 0; i < 400 && count(pattern, NULL, 0) != want; i++) usleep(20 * 1000);
	return count(pattern, NULL, 0) == want;
}

static void crashed(const char *lib, const char *record, int how)
{
	int st;
	pid_t kid = fork();

	if (kid == 0) {
		if (!freopen("/dev/null", "w", stderr)) _exit(6);
		crashrec_install(record, "9.9.9-check");
		crash(lib, how);
	}
	waitpid(kid, &st, 0);
}

/* Two crashes, the second and a start while the first is still compared */
static void meanwhile(const char *lib, const char *top)
{
	char dir[300], record[320], raw[340], script[320], pat[400], b[8192], one[400] = "", slow[16];
	FILE *f;
	size_t tmp;

	snprintf(dir, sizeof dir, "%s/meanwhile", top);
	mkdir(dir, 0700);
	snprintf(record, sizeof record, "%s/record.txt", dir);
	snprintf(raw, sizeof raw, "%s%s", record, CRASHCODE_END);
	snprintf(script, sizeof script, "%s/crashlog", dir);

	/* No crashlog: the record keeps its name */
	crashed(lib, record, SOUND);
	ck(crashcode_start(raw, record) == 1, "no crashlog: the comparison starts", raw);
	snprintf(pat, sizeof pat, "%s.*", raw);
	ck(come(pat, 0), "no crashlog: its page is gone after it", pat);
	ck(crashrec_waiting(record), "no crashlog: the record stays where it was", record);
	unlink(record);

	if (!(f = fopen(script, "w"))) return;
	/* As plastron's: the record in a report, and let go */
	fprintf(f, "#!/bin/sh\n[ \"$1\" = --launcher ] && [ -s \"$2\" ] || exit 0\n"
	           "n=1; while [ -e '%s/report.'$n ]; do n=$((n + 1)); done\n"
	           "cp \"$2\" '%s/new'; mv '%s/new' '%s/report.'$n; rm -f \"$2\"\n", dir, dir, dir, dir);
	fclose(f);
	chmod(script, 0755);
	setenv("CRASHCODE_CHECK_CRASHLOG", script, 1);
	setenv("CRASHCODE_CHECK_SLOW", "1000", 1);
	crashcode_check_crashlog = script;

	crashed(lib, record, PLANTED);
	ck(crashcode_start(raw, record) == 1, "the first comparison starts", raw);
	ck(!crashrec_waiting(record) && access(raw, F_OK) != 0, "a launcher that starts meanwhile finds no record", record);
	ck(crashcode_start(raw, record) == 0, "...and no page", raw);
	crashed(lib, record, NOWHERE);
	snprintf(pat, sizeof pat, "%s/report.*", dir);
	ck(come(pat, 1), "one report of the first crash", pat);
	snprintf(one, sizeof one, "%s/report.1", dir);
	slurp(one, b, sizeof b);
	ck(strstr(b, "at 0x10 in thread") && strstr(b, "crash: code: it stopped at crashcode-lib.so"),
	   "the first report has the first crash and its verdict", b);
	slurp(record, b, sizeof b);
	ck(strstr(b, "at 0x8 in thread") && !strstr(b, "crash: code:"), "the second crash's record is its own", b);
	ck(crashcode_start(raw, record) == 1 && come(pat, 2), "a report of the second crash", raw);
	snprintf(one, sizeof one, "%s/report.2", dir);
	slurp(one, b, sizeof b);
	ck(strstr(b, "at 0x8 in thread") && strstr(b, "it stopped at 0x8, in no program's file") && !strstr(b, "crashcode-lib"),
	   "...with its own verdict alone", b);

	/* A card that never answers */
	tmp = count("/tmp/crashcode.*", NULL, 0);
	snprintf(slow, sizeof slow, "%d", 6000);
	setenv("CRASHCODE_CHECK_SLOW", slow, 1);
	crashed(lib, record, SOUND);
	ck(crashcode_start(raw, record) == 1 && come(pat, 3), "a card that never answers: the report goes without", raw);
	snprintf(one, sizeof one, "%s/report.3", dir);
	ck(strstr(slurp(one, b, sizeof b), "the card did not answer in 2 s") != NULL, "...and says so", b);
	ck(count("/tmp/crashcode.*", NULL, 0) <= tmp, "...and its folder is gone", "/tmp/crashcode.*");
	snprintf(pat, sizeof pat, "%s/record*", dir);
	/* crashlog lets the record go after it has made the report */
	ck(come(pat, 0) || count(pat, one, sizeof one) == 0, "nothing is left of the three", one);
	unsetenv("CRASHCODE_CHECK_CRASHLOG");
	unsetenv("CRASHCODE_CHECK_SLOW");
	crashcode_check_crashlog = "/nonexistent/crashlog";
}

/* The log a pipe that is full: the crash waits in it, with all it knows
 * already in its files */
static void log_held(const char *lib, const char *dir)
{
	static char b[65536];
	char record[300], raw[320];
	struct stat st;
	bool whole = false;
	int p[2], i, end;
	pid_t kid;

	snprintf(record, sizeof record, "%s/held.txt", dir);
	snprintf(raw, sizeof raw, "%s%s", record, CRASHCODE_END);
	if (pipe(p) != 0) return;
	fcntl(p[1], F_SETFL, O_NONBLOCK);
	while (write(p[1], b, sizeof b) > 0) { }
	while (write(p[1], b, 1) > 0) { }
	fcntl(p[1], F_SETFL, 0);
	if ((kid = fork()) == 0) {
		dup2(p[1], STDERR_FILENO);
		crashrec_install(record, "9.9.9-check");
		crash(lib, SOUND);
	}
	for (i = 0; i < 250 && !whole; i++) {
		usleep(20 * 1000);
		slurp(record, b, sizeof b);
		whole = strstr(b, "crash: SIGSEGV") && strstr(b, "crash: backtrace") && strstr(b, "crashcode-lib.so") &&
		        stat(raw, &st) == 0 && st.st_size == (off_t)sizeof(crashcode_raw);
	}
	ck(whole, "a log that takes no word: the record and the page are whole", b);
	ck(waitpid(kid, &end, WNOHANG) == 0, "...while the crash still waits for the log", record);
	kill(kid, SIGKILL);
	waitpid(kid, &end, 0);
	close(p[0]);
	close(p[1]);
	unlink(record);
	unlink(raw);
}

static void real(const char *self, const char *lib, const char *dir)
{
	char out[2000], cut[320];
	int ms = 0;
	FILE *f;

	whole(self, lib, dir, SOUND, out, sizeof out, &ms);
	if (strstr(out, "no read past the memory")) {
		/* A folder of Docker's or a tmpfs: only a real disk has it */
		printf("  skipped: a real crash and its page, no direct read in %s\n", dir);
		return;
	}
	ck(strstr(out, "it stopped at crashcode-lib.so +0x") && strstr(out, "the same in memory as on the card") &&
	       !strstr(out, "NOT THE CARD'S"),
	   "a crash with its code whole", out);
	whole(self, lib, dir, PLANTED, out, sizeof out, NULL);
	ck(strstr(out, "it stopped at crashcode-lib.so +0x") && strstr(out, "NOT THE CARD'S: 1 of ") && strstr(out, "abc, memory"),
	   "one wrong byte planted in memory", out);
	printf("check-crashcode: %s", out);
	whole(self, lib, dir, NOWHERE, out, sizeof out, NULL);
	ck(strstr(out, "it stopped at 0x8, in no program's file") != NULL, "a jump to nowhere", out);
	whole(self, lib, dir, OWN, out, sizeof out, NULL);
	ck(strstr(out, "it stopped at 0x") && strstr(out, "in no program's file"), "a crash in a game's own memory", out);
#ifdef __aarch64__
	whole(self, lib, dir, FAR, out, sizeof out, NULL);
	ck(strstr(out, "called from crashcode-lib.so +0x") && strstr(out, "(not in memory)"), "a caller's page not in memory",
	   out);
#else
	printf("  skipped: a caller's page not in memory, only on aarch64\n");
#endif
	no_place(lib, dir);
	meanwhile(lib, dir);
	log_held(lib, dir);
	snprintf(cut, sizeof cut, "%s/cut", dir);
	if ((f = fopen(cut, "w"))) {
		fputs("cc01 and no more", f);
		fclose(f);
	}
	{
		char *argv[] = { (char *)self, CRASHCODE_ARG, cut, NULL };

		ck(crashcode_main(3, argv) == 0 && access(cut, F_OK) != 0, "a page cut short: nothing said, and gone", cut);
	}
	printf("check-crashcode: a crash and its page kept took %d ms in all\n", ms);
}
#endif

int main(int argc, char *argv[])
{
	const char *e;

	if ((e = getenv("CRASHCODE_CHECK_CRASHLOG"))) crashcode_check_crashlog = e;
	if ((e = getenv("CRASHCODE_CHECK_SLOW"))) crashcode_check_slow_ms = atoi(e);
	if (argc > 1 && !strcmp(argv[1], CRASHCODE_ARG)) return crashcode_main(argc, argv);
	words();
#ifdef __linux__
	if (argc > 2) real(argv[0], argv[1], argv[2]);
#else
	printf("  skipped: a real crash and its page, not Linux\n");
#endif
	if (fails) {
		fprintf(stderr, "check-crashcode: %d failed\n", fails);
		return 1;
	}
	printf("check-crashcode: ok\n");
	return 0;
}
