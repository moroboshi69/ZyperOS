/* SPDX-License-Identifier: GPL-3.0-only */
/* See btjob.h. */
#include "btjob.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

#include "i18n.h"
#include "spawn.h"
#include "spawnread.h"

static char g_file[256]    = BTJOB_FILE;
static char g_program[256] = "/proc/self/exe";
static char g_adapter[256];   /* the check's stand-in; else bt_adapter */
static char g_lock[256]    = BTJOB_LOCK;

static btjob g_job;          /* the last one known of */
static long  g_pid;          /* its process, from its start or its file */
static bool  g_script_told;  /* the script's failure was shown */
static bool  g_read;         /* a job from before this launcher was looked for */

void btjob_paths(const char *file, const char *program, const char *adapter,
                 const char *lock)
{
	if (file)    snprintf(g_file, sizeof g_file, "%s", file);
	if (program) snprintf(g_program, sizeof g_program, "%s", program);
	if (adapter) snprintf(g_adapter, sizeof g_adapter, "%s", adapter);
	if (lock)    snprintf(g_lock, sizeof g_lock, "%s", lock);
	memset(&g_job, 0, sizeof g_job);
	g_pid = 0;
	g_read = false;
	g_script_told = false;
}

/* One line: id, kind, running, connecting, err, count, told, pid, address or "-".
 * Written beside and renamed over, so a reader never has half of it. */
static bool put(const btjob *j, long pid)
{
	char tmp[300];
	FILE *f;

	snprintf(tmp, sizeof tmp, "%s.tmp", g_file);
	if (!(f = fopen(tmp, "w"))) return false;
	fprintf(f, "%ld %d %d %d %d %d %d %ld %s\n", j->id, (int)j->kind, j->running ? 1 : 0,
	        j->connecting ? 1 : 0, (int)j->err, j->count, j->told ? 1 : 0, pid, j->mac[0] ? j->mac : "-");
	if (fclose(f) != 0) { unlink(tmp); return false; }
	return rename(tmp, g_file) == 0;
}

static bool get(btjob *j, long *pid)
{
	int kind, running, connecting, err, told, n;
	char mac[BT_MAC_MAX];
	FILE *f = fopen(g_file, "r");

	if (!f) return false;
	memset(j, 0, sizeof *j);
	n = fscanf(f, "%ld %d %d %d %d %d %d %ld %17s", &j->id, &kind, &running, &connecting, &err,
	           &j->count, &told, pid, mac);
	fclose(f);
	if (n != 9 || kind <= BTJOB_NONE || kind > BTJOB_OTHERS || err < BT_OK || err > BT_DIED)
		return false;
	j->kind = (btjob_kind)kind;
	j->running = running != 0;
	j->connecting = connecting != 0;
	j->told = told != 0;
	j->err = (bt_err)err;
	if (bt_mac_valid(mac)) snprintf(j->mac, sizeof j->mac, "%s", mac);
	return true;
}

/* Whether `pid` is still the job. On Linux by its own arguments too, since a
 * number can be another program's by now. They read empty for a moment as it
 * becomes the program, which spawn_detached does not wait out. */
static bool alive(long pid)
{
	if (pid <= 0 || (kill((pid_t)pid, 0) != 0 && errno == ESRCH)) return false;
#ifdef __linux__
	{
		char path[64], args[512];
		size_t n, i;
		FILE *f;

		snprintf(path, sizeof path, "/proc/%ld/cmdline", pid);
		if (!(f = fopen(path, "r"))) return false;
		n = fread(args, 1, sizeof args - 1, f);
		fclose(f);
		args[n] = '\0';
		if (!n) return spawn_alive(pid);
		for (i = 0; i < n; i += strlen(args + i) + 1)
			if (!strcmp(args + i, BTJOB_ARG)) return true;
		return false;
	}
#else
	return true;
#endif
}

btjob btjob_look(void)
{
	btjob j;
	long pid = 0;
	bool here;

	if (!g_read) {
		/* A job another launcher started, still at work or just done */
		g_read = true;
		if (get(&j, &pid)) { g_job = j; g_pid = pid; }
	}
	if (!g_job.running) return g_job;

	/* The process first and the file after it: a job writes its end and then
	 * goes, so one that is gone has said all it ever will */
	here = alive(g_pid);
	if (get(&j, &pid) && j.id == g_job.id) g_job = j;
	if (g_job.running && !here) {
		fprintf(stderr, "bt: job %d ended with nothing said\n", (int)g_job.kind);
		g_job.running = false;
		g_job.err = BT_DIED;
		put(&g_job, 0);
	}
	return g_job;
}

bool btjob_start(btjob_kind kind, const char *mac, const char *root, const char *userdata)
{
	static int made;
	char id[32], what[16];
	char *argv[9];
	btjob j = { 0 };
	long pid;

	if (kind <= BTJOB_NONE || kind > BTJOB_OTHERS || btjob_look().running) return false;
	if (kind != BTJOB_ON && kind != BTJOB_OFF && !bt_mac_valid(mac)) return false;
	/* No other job's: this launcher's number and one more each time */
	j.id = (long)getpid() * 1000 + ++made % 1000;
	j.kind = kind;
	j.running = true;
	if (mac) snprintf(j.mac, sizeof j.mac, "%s", mac);
	snprintf(id, sizeof id, "%ld", j.id);
	snprintf(what, sizeof what, "%d", (int)kind);
	argv[0] = g_program;
	argv[1] = (char *)BTJOB_ARG;
	argv[2] = g_file;
	argv[3] = id;
	argv[4] = what;
	argv[5] = (char *)(j.mac[0] ? j.mac : "-");
	argv[6] = (char *)(root ? root : "");
	argv[7] = (char *)(userdata ? userdata : "");
	argv[8] = NULL;
	pid = spawn_detached(argv, NULL, NULL);
	if (pid < 0) {
		fprintf(stderr, "bt: job %d could not start: %s\n", (int)kind, strerror(errno));
		j.running = false;
		j.err = BT_DIED;
	}
	g_job = j;
	g_pid = pid;
	return pid >= 0;
}

const char *btjob_why(const btjob *j)
{
	bt_err e = j->running ? BT_OK : j->err;

	if (e == BT_DIED)
		e = j->kind == BTJOB_ON      ? BT_NOT_UP
		  : j->kind == BTJOB_OFF     ? BT_STILL_ON
		  : j->kind == BTJOB_PAIR    ? (j->connecting ? BT_NO_CONNECT : BT_PAIR_FAILED)
		  : j->kind == BTJOB_CONNECT ? BT_NO_CONNECT
		  : j->kind == BTJOB_FORGET  ? BT_NOT_UNPAIRED : BT_OK;
	return bt_err_text(e);
}

/* The uptime, as /proc/uptime has it and the script writes it */
static long uptime_s(void)
{
	struct timespec t;

#ifdef __linux__
	clock_gettime(CLOCK_BOOTTIME, &t);
#else
	clock_gettime(CLOCK_MONOTONIC, &t);
#endif
	return (long)t.tv_sec;
}

/* What the system's script does now, whoever started it: BT_TURN_UP or DOWN;
 * BT_TURN_FAILED for one that is past its longest or whose start failed,
 * until that was shown; else OFF. The lock goes with its processes,
 * so a script that was killed leaves none. Ours is given back at once: a
 * script that comes in between waits that long. */
static bt_turn_state script_now(bt_err *err)
{
	static long began;           /* the start the last look saw */
	char text[32] = "", word[8] = "";
	long at = 0;
	bool held, down;
	ssize_t n;
	int fd = open(g_lock, O_RDONLY | O_CLOEXEC);

	if (fd < 0) return BT_TURN_OFF;
	held = flock(fd, LOCK_SH | LOCK_NB) != 0 && errno == EWOULDBLOCK;
	n = read(fd, text, sizeof text - 1);
	close(fd);
	text[n > 0 ? n : 0] = '\0';
	if (sscanf(text, "%7s %ld", word, &at) < 1) return held ? BT_TURN_UP : BT_TURN_OFF;
	down = !strcmp(word, "stop");
	*err = down ? BT_STILL_ON : BT_NOT_UP;
	if (held) {
		if (at != began) { began = at; g_script_told = false; }
		if (at <= 0 || uptime_s() - at < BTJOB_SCRIPT_S) return down ? BT_TURN_DOWN : BT_TURN_UP;
		return g_script_told ? BT_TURN_OFF : BT_TURN_FAILED;
	}
	return !strcmp(word, "failed") && !g_script_told ? BT_TURN_FAILED : BT_TURN_OFF;
}

void btjob_told(void)
{
	int fd = open(g_lock, O_RDWR | O_CLOEXEC);
	char word[8] = "";

	/* One still at work past its longest is remembered here; one that ended
	 * leaves the file, so the next launcher does not tell it again */
	g_script_told = true;
	if (fd >= 0) {
		if (flock(fd, LOCK_EX | LOCK_NB) == 0 && read(fd, word, 6) == 6 && !strcmp(word, "failed") &&
		    ftruncate(fd, 0) != 0) fprintf(stderr, "bt: %s: %s\n", g_lock, strerror(errno));
		close(fd);
	}
	if (!g_job.id || g_job.running || g_job.err == BT_OK || g_job.told) return;
	g_job.told = true;
	put(&g_job, 0);
}

bt_turn_state bt_turn_now(const char **why)
{
	const btjob j = btjob_look();
	bt_turn_state script;
	bt_err err = BT_OK;

	if (why) *why = NULL;
	if (j.running && j.kind == BTJOB_ON)  return BT_TURN_UP;
	if (j.running && j.kind == BTJOB_OFF) return BT_TURN_DOWN;
	script = script_now(&err);
	if (script == BT_TURN_UP || script == BT_TURN_DOWN) return script;
	if ((j.kind == BTJOB_ON || j.kind == BTJOB_OFF) && !j.running && j.err != BT_OK && !j.told) {
		if (why) *why = btjob_why(&j);
		return BT_TURN_FAILED;
	}
	if (script == BT_TURN_FAILED) {
		if (why) *why = bt_err_text(err);
		return BT_TURN_FAILED;
	}
	/* The adapter comes with the stack and goes with it (bt_up, bt_down) */
	return access(g_adapter[0] ? g_adapter : bt_adapter(), F_OK) == 0 ? BT_TURN_ON : BT_TURN_OFF;
}

/* ---- in the job's own processes ------------------------------------------- */

/* From the one that works to the one that waits for it */
typedef struct { int connecting, err, count; } word;

static int g_say = -1;

static void say(int connecting, bt_err err, int count)
{
	const word w = { connecting, (int)err, count };

	if (write(g_say, &w, sizeof w) < 0) _exit(1);
}

static void say_connecting(void) { say(1, BT_OK, 0); }

static long long ms_now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

int btjob_main(int argc, char *argv[], btjob_work work, int (*limit)(btjob_kind kind))
{
	btjob me = { 0 };
	long long until;
	bool ended = false;
#ifdef __linux__
	const pid_t self = getpid();
#endif
	pid_t worker;
	int fd[2];

	if (argc < 8) return 2;
	snprintf(g_file, sizeof g_file, "%s", argv[2]);
	me.id = atol(argv[3]);
	me.kind = (btjob_kind)atoi(argv[4]);
	me.running = true;
	if (bt_mac_valid(argv[5])) snprintf(me.mac, sizeof me.mac, "%s", argv[5]);
	put(&me, (long)getpid());

	until = ms_now() + limit(me.kind) * 1000LL;
	if (pipe(fd) != 0) return 1;
	/* Not in what the work starts: the pipe's end is the work's */
	fcntl(fd[0], F_SETFD, FD_CLOEXEC);
	fcntl(fd[1], F_SETFD, FD_CLOEXEC);
	worker = fork();
	if (worker < 0) return 1;
	if (worker == 0) {
		int count = 0;
		bt_err e;

		/* A group of its own, with all it starts, to be ended as one */
		setpgid(0, 0);
#ifdef __linux__
		prctl(PR_SET_PDEATHSIG, SIGKILL);
		if (getppid() != self) _exit(1);
#endif
		close(fd[0]);
		g_say = fd[1];
		e = work(me.kind, me.mac, argv[6], argv[7], say_connecting, &count);
		say(0, e, count);
		_exit(0);
	}
	setpgid(worker, worker);
	close(fd[1]);
	me.err = BT_DIED;
	while (!ended) {
		struct pollfd p = { fd[0], POLLIN, 0 };
		const long long left = until - ms_now();
		word w;

		if (left <= 0) {
			fprintf(stderr, "bt: job %d did not end in %d s, ended\n", (int)me.kind, limit(me.kind));
			break;
		}
		if (poll(&p, 1, (int)left) <= 0) continue;
		if (read(fd[0], &w, sizeof w) != (ssize_t)sizeof w) break;     /* it died */
		if (w.connecting) {
			me.connecting = true;
			put(&me, (long)getpid());
			continue;
		}
		me.err = (bt_err)w.err;
		me.count = w.count;
		ended = true;
	}
	/* Work that gave no answer goes with all it started, the system's script
	 * too, or the next start would wait for that. Never waited for here: one
	 * stuck in the kernel goes when that lets it. Work that said it failed has
	 * ended, and the daemons that did start stay */
	if (!ended) kill(-worker, SIGKILL);
	me.running = false;
	return put(&me, (long)getpid()) ? 0 : 1;
}
