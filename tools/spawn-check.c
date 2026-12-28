/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-spawn: spawn_detached (src/spawn.h), the start of a program that
 * outlives the launcher - MP4, a resident Diatom started again after a crash -
 * with real processes on this computer.
 *
 * What it holds: the pid it returns is the program's own (alive, in a session
 * of its own, not this process's child, so nothing here has to reap it); a
 * program that cannot be exec'd is -1 with the exec's errno, not a pid that
 * names nothing (the resident's pid file would name it); the environment and
 * the working folder it is given; and nothing of this process's past stderr
 * is open in it, but the one descriptor spawn_detached_with is told to keep:
 * a pipe's read end, on which the program reads the end once this process
 * lets go of the other. And spawn_own, the same as this process's child
 * (Sync's Syncthing): its pid is still its own after its end, until
 * spawn_ended.
 *
 * What is open in a program is asked by a program of its own (this one again,
 * --child), before it opens anything: a shell holds its stdout at a number of
 * its own choosing, 10 or above, during a redirect, and that number can be the
 * one that is asked for.
 *
 * --prove: the pipe's rows on a start that leaves the write end open in the
 * program, which is the fault they are there for. Each must see it. */
#include "../src/spawn.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int fails;

#define CHECK(cond, what) do { \
	if (cond) printf("  ok   %s\n", what); \
	else { printf("  FAIL %s\n", what); fails++; } \
} while (0)

static void nap_ms(int ms)
{
	struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L };

	nanosleep(&t, NULL);
}

static long mono_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* The first line of path, once the detached program has written it: 30 s at most, on the
 * monotonic clock. It returns as soon as the line is there, so that is only how long a program
 * that never writes keeps the check: 200 x 10 ms were too few for a shell to start once make
 * check ran four at a time on a loaded Mac (2026-11-24). */
static int read_when_there(const char *path, char *out, size_t cap)
{
	const long until = mono_ms() + 30000;

	while (mono_ms() < until) {
		FILE *f = fopen(path, "r");

		if (f) {
			bool got = fgets(out, (int)cap, f) != NULL;

			fclose(f);
			if (got && strchr(out, '\n')) {
				out[strcspn(out, "\n")] = '\0';
				return 0;
			}
		}
		nap_ms(10);
	}
	return -1;
}

/* The parent process of pid, by ps, which a Mac and Linux both have */
static long parent_of(long pid)
{
	char cmd[64], line[64];
	FILE *p;
	long ppid = -1;

	snprintf(cmd, sizeof cmd, "ps -o ppid= -p %ld", pid);
	if (!(p = popen(cmd, "r"))) return -1;
	if (fgets(line, sizeof line, p)) ppid = strtol(line, NULL, 10);
	pclose(p);
	return ppid;
}

/* The program that is started for the pipe's rows: spawn-check --child FD MS PATH.
 * Which descriptors above stderr it has, asked first; then it waits for the
 * end on FD, MS at most, since with the write end left open here no end ever
 * comes. Its lines: "ended" or "no end", and the numbers. */
static int child(int fd, int ms, const char *path)
{
	char open_in[512] = "", part[PATH_MAX], c;
	size_t used = 0;
	struct pollfd p = { fd, POLLIN, 0 };
	bool ended;
	FILE *f;

	for (int i = 3; i < 1024 && used + 8 < sizeof open_in; i++)
		if (fcntl(i, F_GETFD) >= 0) used += (size_t)snprintf(open_in + used, sizeof open_in - used, " %d", i);
	ended = poll(&p, 1, ms) > 0 && read(fd, &c, 1) == 0;
	snprintf(part, sizeof part, "%s.tmp", path);
	if (!(f = fopen(part, "w"))) return 1;
	fprintf(f, "%s\nopen%s\n", ended ? "ended" : "no end", open_in);
	if (fclose(f) != 0) return 1;
	return rename(part, path) != 0;
}

/* The fault: a start that closes nothing and hands the write end on */
static int leak_fd = -1;
static long spawn_leaking(char *const argv[], char *const envp[], const char *workdir, int keep)
{
	pid_t pid = fork();

	(void)envp;
	(void)workdir;
	if (pid != 0) return (long)pid;
	fcntl(keep, F_SETFD, 0);
	fcntl(leak_fd, F_SETFD, 0);
	execv(argv[0], argv);
	_exit(127);
}

/* One descriptor kept: the read end of a pipe, close-on-exec here. The
 * program reads the end on it once the write end is open in no program at
 * all, so not in itself, whatever its number there. */
static void one_kept(const char *self, const char *path, long (*start)(char *const[], char *const[], const char *, int), int wait_ms)
{
	int tie[2] = { -1, -1 };
	char line[64] = "", numbers[512] = "", want[32], fd[16], ms[16];
	char *argv[] = { (char *)self, (char *)"--child", fd, ms, (char *)path, NULL };
	long pid;
	FILE *f;

	unlink(path);
	CHECK(pipe(tie) == 0 && fcntl(tie[0], F_SETFD, FD_CLOEXEC) == 0 && fcntl(tie[1], F_SETFD, FD_CLOEXEC) == 0,
	      "a pipe to keep one end of");
	snprintf(fd, sizeof fd, "%d", tie[0]);
	snprintf(ms, sizeof ms, "%d", wait_ms);
	leak_fd = tie[1];
	pid = start(argv, NULL, NULL, tie[0]);
	CHECK(pid > 0, "a program given one descriptor: started");
	close(tie[0]);
	nap_ms(300);
	CHECK(access(path, F_OK) != 0 && pid > 0 && kill((pid_t)pid, 0) == 0, "  ...it reads it, and waits while the other end is open");
	close(tie[1]);
	if (read_when_there(path, line, sizeof line) == 0 && (f = fopen(path, "r"))) {
		if (fgets(numbers, sizeof numbers, f) && fgets(numbers, sizeof numbers, f)) numbers[strcspn(numbers, "\n")] = '\0';
		fclose(f);
	}
	CHECK(!strcmp(line, "ended"), "  ...and reads the end once this process lets go");
	snprintf(want, sizeof want, "open %d", tie[0]);
	CHECK(!strcmp(numbers, want), "  ...with that one open in it and no other, the write end neither");
	if (strcmp(numbers, want)) printf("       the write end is %d here, and in it: %s\n", tie[1], numbers);
	unlink(path);
}

int main(int argc, char **argv_)
{
	char dir[] = "/tmp/spawn-check.XXXXXX", line[PATH_MAX], want[PATH_MAX];
	/* dir and "/out" exactly, so gcc knows the script below always fits
	 * (-Wformat-truncation, an error under -Werror on Linux) */
	char path[sizeof dir + sizeof "/out" - 1];
	char script[PATH_MAX * 2];
	long pid;
	int st, kept;

	if (argc == 5 && !strcmp(argv_[1], "--child")) return child(atoi(argv_[2]), atoi(argv_[3]), argv_[4]);
	printf("check-spawn:\n");
	if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
	snprintf(path, sizeof path, "%s/out", dir);
	if (argc == 2 && !strcmp(argv_[1], "--prove")) {
		/* The two rows that hold it, and no other, must come out red */
		one_kept(argv_[0], path, spawn_leaking, 2000);
		st = fails;
		rmdir(dir);
		printf(st == 2 ? "check-spawn --prove: ok, two rows red for a write end left open in the program\n"
		               : "check-spawn --prove: %d rows red, not two, for a write end left open in the program\n", st);
		return st != 2;
	}

	/* A program that keeps running */
	{
		char *argv[] = { (char *)"/bin/sleep", (char *)"30", NULL };

		pid = spawn_detached(argv, NULL, NULL);
		CHECK(pid > 0 && kill((pid_t)pid, 0) == 0, "a program that runs: its pid, and it is alive");
		CHECK(waitpid((pid_t)pid, &st, WNOHANG) < 0 && errno == ECHILD,
		      "  ...not this process's child: nothing here has to reap it");
		CHECK(parent_of(pid) > 0 && parent_of(pid) != (long)getpid(),
		      "  ...its parent another than this process (init, once the middle child is gone)");
		CHECK(getsid((pid_t)pid) == (pid_t)pid, "  ...in a session of its own");
		if (pid > 0) kill((pid_t)pid, SIGKILL);
	}

	/* A program that is not there */
	{
		char *argv[] = { (char *)"/nonexistent/diatom", NULL };

		errno = 0;
		pid = spawn_detached(argv, NULL, NULL);
		CHECK(pid == -1 && errno == ENOENT,
		      "a program that cannot be exec'd: -1 and the exec's ENOENT, not a pid naming nothing");
	}

	/* The same as this process's own child */
	{
		char *argv[] = { (char *)"/bin/sleep", (char *)"30", NULL };
		char *none[] = { (char *)"/nonexistent/syncthing", NULL };
		long until;

		pid = spawn_own(argv, NULL, NULL);
		CHECK(pid > 0 && parent_of(pid) == (long)getpid() && getsid((pid_t)pid) == (pid_t)pid,
		      "one's own: this process's child, in a session of its own");
		CHECK(!spawn_ended(pid, NULL), "  ...running: not ended");
		if (pid > 0) {
			kill((pid_t)pid, SIGSTOP);
			CHECK(!spawn_ended(pid, NULL), "  ...stopped: not ended");
			kill((pid_t)pid, SIGKILL);
			nap_ms(200);
			CHECK(kill((pid_t)pid, 0) == 0, "  ...killed: its pid is given to nobody yet");
			for (until = mono_ms() + 30000; !spawn_ended(pid, NULL) && mono_ms() < until; ) nap_ms(10);
			CHECK(kill((pid_t)pid, 0) != 0 && errno == ESRCH, "  ...and free once spawn_ended said so");
		}
		errno = 0;
		pid = spawn_own(none, NULL, NULL);
		CHECK(pid == -1 && errno == ENOENT, "  ...one that cannot be exec'd: -1 and ENOENT");
		CHECK(waitpid(-1, &st, WNOHANG) < 0 && errno == ECHILD, "  ...and no child of it left");
	}

	/* The environment and the folder it is given, and none of this
	 * process's descriptors: fd `kept` is open here, close-on-exec not set */
	kept = open("/dev/null", O_RDONLY);
	while (kept >= 0 && kept < 9) kept = dup(kept);
	/* asked before the redirect, during which the shell has a number of its own open */
	snprintf(script, sizeof script,
	         "w=closed; [ -e /dev/fd/%d ] && w=open; { echo \"$SPAWN_CHECK\"; pwd -P; echo $w; } > %s.tmp && mv %s.tmp %s",
	         kept, path, path, path);
	{
		char *argv[] = { (char *)"/bin/sh", (char *)"-c", script, NULL };
		char *envp[] = { (char *)"SPAWN_CHECK=given", (char *)"PATH=/bin:/usr/bin", NULL };
		char *want_dir = realpath(dir, NULL);
		FILE *f;
		char l1[64] = "", l2[PATH_MAX] = "", l3[64] = "";

		pid = spawn_detached(argv, envp, dir);
		CHECK(pid > 0, "a shell given an environment and a folder: started");
		if (read_when_there(path, line, sizeof line) == 0 && (f = fopen(path, "r"))) {
			if (fgets(l1, sizeof l1, f)) l1[strcspn(l1, "\n")] = '\0';
			if (fgets(l2, sizeof l2, f)) l2[strcspn(l2, "\n")] = '\0';
			if (fgets(l3, sizeof l3, f)) l3[strcspn(l3, "\n")] = '\0';
			fclose(f);
		}
		snprintf(want, sizeof want, "%s", want_dir ? want_dir : dir);
		free(want_dir);
		CHECK(!strcmp(l1, "given"), "  ...in the environment it was given");
		CHECK(!strcmp(l2, want), "  ...in the folder it was given");
		CHECK(!strcmp(l3, "closed"), "  ...with none of this process's descriptors open in it");
	}
	if (kept >= 0) close(kept);

	one_kept(argv_[0], path, spawn_detached_with, 20000);

	unlink(path);
	rmdir(dir);
	printf(fails ? "check-spawn: %d FAILED\n" : "check-spawn: all passed\n", fails);
	return fails != 0;
}
