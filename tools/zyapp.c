/* SPDX-License-Identifier: GPL-3.0-only */
/* zyapp: an installed app, started (src/zyapp.h says what an app's folder
 * holds). Part of the image (plastron's package zyperos puts it in
 * /usr/lib/zyperos beside zyrun), where no card can change it.
 *
 *   zyapp start APPS_DIR ID CARD_DIR [--env FILE] [--eq SHARE CONF HOOK]
 *               [--card2 STATE] [--rumble DIR] [--picker] [--keys FILE] [--fb]
 *               [--ca FILE] [--lights DIR]
 *               --kernel LEVEL | --computer
 *   zyapp extract PACK DEST_DIR
 *   zyapp log FILE [MARK]
 *   zyapp sweep [--groups] [WHEN]
 *
 * start is what launch.sh's run_app runs for an app: it mounts
 * APPS_DIR/ID/app.zyper, reads the manifest in it and the allowed file
 * beside it, makes the app's own folder and its cache (and its card folder,
 * when it has one and may use it), and becomes zyrun with the command line
 * src/zyapp.c plans: the same process, so launch.sh's pid is the app's, as a
 * port's is. ZY_ALLOWED in the environment says which of the things it asks
 * for it has (rumble, lights, internet, card, folder), for the SDK.
 *
 * --env: the file the launcher wrote as it handed the app over, what the
 * player set (src/zyapp.h, "What the launcher says of the system"): each
 * line inside its rule becomes a variable of the app's environment, and no
 * other line does anything. With none, the SDK's own defaults hold. --eq:
 * the equalizer's three files, handed on to zyrun. --sound SHARE CONF HOOK,
 * in its place: the app plays into the system's shared output beside a song
 * (src/zyrun.h, "The sound beside a song"). zyapp leaves the sound's keeper
 * behind for it (tools/appsound.h), which reads the equalizer from SHARE,
 * and hands zyrun the door to it with the app's two ALSA files. --rumble: the folder
 * with the app's pipe to portkeys (src/zyrun.h, "The motor"), handed on to
 * zyrun for every app; for an app that asks for rumble and was allowed it,
 * zyrun gets --motor too and the folder gets the file that says so to
 * portkeys (motor_word). --picker: whoever
 * started it shows the system's folder picker when the app asks for it
 * (ZY_PICKER in the environment; the SDK's zy_pick_folder ends the app
 * with a status launch.sh knows). The folders the player picked before
 * (APPS_DIR/ID/folders) are bound into the box either way, each one that
 * is still a folder of the card's own, and ZY_PICKED names them for the
 * SDK, a "/" between them.
 *
 * --keys: a script for the buttons (src/zyrun.h, "A script"), handed on to
 * zyrun, which is how the system gives an app one on a handheld. For the
 * catalog's start test of a pack and nothing else: run_app has no such
 * word. Not a file under /tmp, which is covered in zyapp's own namespace
 * before the box is built.
 *
 * --fb: the frame buffer's node in the box, read, handed on to zyrun
 * (src/zyrun.h, "The device nodes"). run_app gives it on a handheld whose
 * device.sh says its SDL asks the frame buffer for the screen's size
 * (APP_FB), for every app there.
 *
 * --kernel: a handheld's start, which run_app's always is. LEVEL is what
 * the handheld's apps need its kernel to state (src/zyrun.h, "What a kernel
 * states about apps"; device.sh's APPS_KERNEL, as it is written there): a
 * kernel that states less, or nothing, starts no app, whatever launch.sh
 * had kept, and neither does a system with no limit for the app's
 * processes. With no such word nothing starts.
 *
 * --computer in its place: the catalog's start test of a pack, on a
 * computer whose kernel states nothing. Neither is asked. No file of a
 * handheld's has the word (make check-zyapp).
 *
 * For an app that has the card permission zyapp leaves a keeper behind
 * (cards_keeper below): a small process outside the box, in the system's
 * own mount namespace, that holds the cards' stage for the box
 * (src/zyrun.h, "A card in the box") until the app has ended. The system
 * card is on the stage in its layers from before the box is built. With
 * --card2, cardslot's state file on a handheld with a second card slot,
 * and while the env file names the second card whose games the player
 * uses, the keeper puts that card on the stage and takes it off as the
 * state file says. And it is who the app asks for a change at a card's
 * top or in Bios (src/cardask.h): it reads the app's requests from a pipe
 * on the stage, holds each name to its rule, does the change from outside
 * the box (src/carddo.h) and gives a new folder its layer on the stage.
 * It is a child of the process that becomes the app (zyapp forks it, then
 * becomes zyrun and zyrun the app: one process all the way), and that is
 * how it knows the app's end, on every kernel a handheld has: it asks the
 * kernel for a signal when its parent ends (PR_SET_PDEATHSIG), and the
 * kernel sends it however the app ended. Nobody has to tell it, and it
 * holds no file of the app's for it, so an app that closes every file it
 * has ends nothing, and one whose process ends while a child of it lives
 * on is seen to end at once. It is in no group of the app's (a session of
 * its own), so it is not stopped with the app under the in-game menu.
 *
 * The kernel's parent is the thread that made the child, and here that is
 * zyapp's only thread, which becomes the app's first. An app whose first
 * thread ends by itself while others go on (pthread_exit in main) has the
 * signal sent then: its keeper takes the stage down, and the app goes on
 * with no card for the rest of that run. Nothing of the system's is
 * reached by it; an app does that to itself alone.
 *
 * And what an app can do to this child of its: nothing more than to any
 * other process. The box has the system's process ids, and its filter lets
 * a signal through to the app's own id alone, so the keeper is never
 * signalled; ptrace is refused; and the keeper has every right the app
 * gave up, so nothing of it in /proc opens for the app. A wait of the
 * app's for its children says nothing while the keeper lives, and after
 * it only that it has ended.
 *
 * Last before it becomes zyrun, start puts its own process into a group of
 * the kernel's pids controller with a most of processes and threads
 * (tasks_limit below; src/zyrun.h, "How many processes"). The keeper is
 * started before that and stays where the system's processes are. On a
 * handheld (--kernel) an app that could not be put there does not start.
 *
 * The pack is mounted in a mount namespace of zyapp's own, on a loop device
 * it sets up itself (read only, and let go of by the kernel when the mount
 * goes: autoclear), at /tmp/app on a small tmpfs that is over /tmp in that
 * namespace alone. zyrun binds it as the box's /app. Nothing is mounted in
 * the system's namespace and no folder is made in its /tmp, so when the
 * app's last process ends, however it ends, there is nothing to unmount and
 * no loop device left holding the card.
 *
 * extract is the same mount for the store and for a pack pushed over the
 * cable: zyper.manifest, icon.png, about.txt and news.txt, those the pack
 * has, copied out into DEST_DIR, each held to a size and written whole (a
 * .part beside it, synced, renamed in). The manifest must read
 * (src/zypack.c), or nothing is copied; one of the others that is too big
 * or is no plain file is left out, said, and the status says so. What the
 * pack does not have is removed from DEST_DIR, so the folder is this pack's
 * and no older one's.
 *
 * log is run_app's too: the app's output from standard input into FILE
 * (Apps/ID/log.txt), which is held to ZYAPP_LOG_MAX as zyperos.log is held
 * (src/logcap.h: its start, a line saying how many lines went, its newest
 * lines), and the first ZYAPP_LOG_PASS bytes of it on to standard output,
 * the launcher's log. An app can write without end; neither file can grow
 * without end for it. On TERM it reads what is already in the pipe and
 * ends, so launch.sh never waits on a writer that outlived the app. What
 * goes on to the launcher's log goes as whole lines, each written in one
 * piece and, with MARK (the app's id), begun with it and a bar, with every
 * control byte replaced: an app writes what it likes, and nothing of its
 * own reads there as a line of the system's (log_line, below). FILE has
 * the app's bytes as they are.
 *
 * sweep is run_app's as well, before an app starts and after each end of
 * it: every System V shared memory segment, semaphore set and message
 * queue in the system removed. The handhelds' kernels have no IPC
 * namespace, so these objects are the whole system's, an app's box
 * included, and they outlive the process that made them: memory nobody
 * owns, a semaphore left held, which the next program to open the sound
 * would wait on for ever (alsa-lib's dmix makes its mix of a segment and
 * a semaphore under a key every program uses). The system's own programs
 * make none but for that mix, and none of them plays where run_app calls
 * this, so all there is goes. A segment a process still has attached is
 * taken from its key all the same, and said: that process keeps its copy
 * until it lets go, and whoever opens the sound next makes a new one.
 * And every group of processes an app had (src/zyrun.h, "How many
 * processes"): its own after its end, once it is empty, and before a start
 * one that a run cut short left. With --groups those alone: beside an app
 * that plays into the shared output (--sound) a song plays through the
 * card's mix, which is such memory, and that app can make none. WHEN is a
 * word or two for the log.
 *
 * Nothing in a pack is trusted: a file is read from it only as a plain file
 * of the pack's own top (never through a link, never a device or a pipe),
 * up to its limit. Any step that fails ends zyapp with the step's error on
 * stderr and the status ZYAPP_FAILED (125), zyrun's own for "the app never
 * started". Root only, as mounts are. */
#define _GNU_SOURCE
#include "zyapp.h"
#include "carddo.h"
#include "sendkeep.h"
#include "movedkeep.h"
#include "logcap.h"
#include "zycard.h"
#include "appsound.h"
#include "cardlogs.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/ipc.h>
#include <sys/mount.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <sys/inotify.h>
#include <sys/prctl.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <linux/loop.h>

/* LOOP_CONFIGURE, Linux 5.8: the file, read only and autoclear in one call,
 * with no moment at which the device is the file's and not yet read only.
 * By its value where the C library's kernel headers are older. */
#ifndef LOOP_CONFIGURE
#define LOOP_CONFIGURE 0x4C0A
struct loop_config {
	__u32 fd;
	__u32 block_size;
	struct loop_info64 info;
	__u64 __reserved[8];
};
#endif

/* Where the pack is mounted: a tmpfs over /tmp in zyapp's namespace alone */
#define PLACE "/tmp"
#define MOUNT PLACE "/app"

__attribute__((noreturn)) static void die(const char *step, const char *what)
{
	fprintf(stderr, "zyapp: %s%s%s: %s\n", step, what ? " " : "", what ? what : "", strerror(errno));
	exit(ZYAPP_FAILED);
}

__attribute__((noreturn, format(printf, 1, 2))) static void refuse(const char *fmt, ...)
{
	va_list ap;

	fputs("zyapp: ", stderr);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
	exit(ZYAPP_FAILED);
}

/* ---- The pack, mounted ---- */

/* The pack's file, opened before /tmp is covered: a pack pushed there is
 * still found */
static int pack_open(const char *pack)
{
	struct stat st;
	int file = open(pack, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);

	if (file < 0) die("opening", pack);
	if (fstat(file, &st) != 0) die("reading", pack);
	if (!S_ISREG(st.st_mode)) refuse("%s is not a file", pack);
	return file;
}

/* A mount namespace of zyapp's own, and the place the pack goes. Nothing
 * mounted in here goes out. A slave of the system's and not private, for
 * the one mount the system shares for an app, the second card's stage,
 * which zyrun hands on to the box as it is (tools/zyrun.c); the system's
 * other mounts are private, and so are their copies in here. */
static void own_place(void)
{
	if (unshare(CLONE_NEWNS) != 0) die("a mount namespace", NULL);
	if (mount(NULL, "/", NULL, MS_REC | MS_SLAVE, NULL) != 0) die("making / a slave", NULL);
	if (mount("zyapp", PLACE, "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "size=64k,mode=0755") != 0)
		die("a tmpfs on", PLACE);
	if (mkdir(MOUNT, 0755) != 0) die("making", MOUNT);
}

/* The file on loop device `fd`, read only, the device freed by the kernel
 * when its last user goes. 0, or -1 with errno: EBUSY when another process
 * took the device first. */
static int loop_set(int fd, int file)
{
	struct loop_config cfg;
	struct loop_info64 info;

	memset(&cfg, 0, sizeof cfg);
	cfg.fd = (__u32)file;
	cfg.info.lo_flags = LO_FLAGS_READ_ONLY | LO_FLAGS_AUTOCLEAR;
	if (ioctl(fd, LOOP_CONFIGURE, &cfg) == 0) return 0;
	/* A kernel before 5.8 does not know the call (util-linux's losetup
	 * takes these three for that): the two older ones. Read only comes from
	 * the two files, both opened for reading alone. */
	if (errno != EINVAL && errno != ENOTTY && errno != ENOSYS) return -1;
	if (ioctl(fd, LOOP_SET_FD, file) != 0) return -1;
	memset(&info, 0, sizeof info);
	info.lo_flags = LO_FLAGS_AUTOCLEAR;
	if (ioctl(fd, LOOP_SET_STATUS64, &info) != 0) {
		int e = errno;

		ioctl(fd, LOOP_CLR_FD, 0);
		errno = e == EBUSY ? EIO : e;
		return -1;
	}
	return 0;
}

/* A loop device for the file: the kernel names a free one, which is free
 * only until someone sets it up, so one that is busy by then is asked for
 * again (losetup's own loop). The device's open file, its name in `dev`. */
static int pack_loop(int file, char dev[32])
{
	int ctl = open("/dev/loop-control", O_RDWR | O_CLOEXEC), tries;

	if (ctl < 0) die("opening", "/dev/loop-control");
	for (tries = 0; tries < 16; tries++) {
		int n = ioctl(ctl, LOOP_CTL_GET_FREE), fd;

		if (n < 0) die("a free loop device", NULL);
		snprintf(dev, 32, "/dev/loop%d", n);
		if ((fd = open(dev, O_RDONLY | O_CLOEXEC)) < 0) die("opening", dev);
		if (loop_set(fd, file) == 0) {
			close(ctl);
			return fd;
		}
		if (errno != EBUSY) die("setting up", dev);
		close(fd);
	}
	errno = EBUSY;
	die("a free loop device", NULL);
}

/* The pack at MOUNT: squashfs, read only, no set-id, no device node. The
 * pack's top folder, open. */
static int pack_mount(int file, const char *pack)
{
	char dev[32];
	int loop, top;

	own_place();
	loop = pack_loop(file, dev);
	if (mount(dev, MOUNT, "squashfs", MS_RDONLY | MS_NOSUID | MS_NODEV, NULL) != 0) {
		if (errno == EINVAL) refuse("%s is not a pack (no squashfs in it)", pack);
		die("mounting", pack);
	}
	/* The mount holds the device now; autoclear frees it with the mount */
	close(loop);
	close(file);
	if ((top = open(MOUNT, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) < 0) die("opening", MOUNT);
	return top;
}

/* A file of the pack's top, whole, into buf of max bytes: its size; -1
 * where the pack has none; -2, said, for one that is a link or no plain
 * file, or is over max */
static long pack_read(int top, const char *name, char *buf, size_t max)
{
	struct stat st;
	size_t n = 0;
	int fd = openat(top, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);

	if (fd < 0) {
		if (errno == ENOENT) return -1;
		fprintf(stderr, "zyapp: the pack's %s: %s\n", name, errno == ELOOP ? "a link, not a file" : strerror(errno));
		return -2;
	}
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
		fprintf(stderr, "zyapp: the pack's %s is not a plain file\n", name);
		close(fd);
		return -2;
	}
	if (st.st_size < 0 || (unsigned long long)st.st_size > max) {
		fprintf(stderr, "zyapp: the pack's %s is %lld bytes, over its %zu\n", name, (long long)st.st_size, max);
		close(fd);
		return -2;
	}
	while (n < (size_t)st.st_size) {
		ssize_t r = read(fd, buf + n, (size_t)st.st_size - n);

		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) {
			fprintf(stderr, "zyapp: reading the pack's %s: %s\n", name, r < 0 ? strerror(errno) : "cut short");
			close(fd);
			return -2;
		}
		n += (size_t)r;
	}
	close(fd);
	return (long)n;
}

/* The pack's manifest, read and inside every rule, or zyapp ends */
static void pack_manifest(int top, const char *pack, zypack_manifest *m)
{
	static char text[ZYPACK_FILE_MAX];
	char why[ZYPACK_WHY_MAX];
	long n = pack_read(top, ZYAPP_MANIFEST, text, sizeof text);

	if (n == -1) refuse("%s has no " ZYAPP_MANIFEST, pack);
	if (n < 0) exit(ZYAPP_FAILED);
	if (!zypack_parse(text, (size_t)n, m, why, sizeof why)) refuse("%s: %s", pack, why);
}

/* ---- start ---- */

/* What the player allowed: the allowed file, or nothing */
static unsigned allowed_read(const char *path)
{
	char text[ZYAPP_ALLOWED_MAX + 1];
	size_t n = 0;
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);

	if (fd < 0) {
		if (errno != ENOENT) fprintf(stderr, "zyapp: %s: %s; nothing allowed\n", path, strerror(errno));
		return 0;
	}
	while (n < sizeof text) {
		ssize_t r = read(fd, text + n, sizeof text - n);

		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) break;
		n += (size_t)r;
	}
	close(fd);
	if (n > ZYAPP_ALLOWED_MAX) {
		fprintf(stderr, "zyapp: %s is over %d bytes; nothing allowed\n", path, ZYAPP_ALLOWED_MAX);
		return 0;
	}
	return zyapp_allowed(text, n);
}

/* A small file read whole: its bytes, at most max; -1 where it is not
 * there or is no plain file, max + 1 where it is larger */
static long small_read(const char *path, char *buf, size_t max)
{
	struct stat st;
	size_t n = 0;
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);

	if (fd < 0) return -1;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
		close(fd);
		return -1;
	}
	while (n <= max) {
		ssize_t r = read(fd, buf + n, max + 1 - n);

		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) break;
		n += (size_t)r;
	}
	close(fd);
	return (long)n;
}

/* What the launcher says of the system, into the environment (src/zyapp.h) */
static void env_take(const char *file, struct zyapp_env *env)
{
	static char text[ZYAPP_ENV_MAX + 1];
	long n = file ? small_read(file, text, ZYAPP_ENV_MAX) : -1;
	int key;

	zyapp_env_read(n > 0 ? text : NULL, n > 0 ? (size_t)n : 0, env);
	if (!file) return;
	if (n < 0) {
		fprintf(stderr, "zyapp: no %s to read; the app has the library's own defaults\n", file);
		return;
	}
	if (n > ZYAPP_ENV_MAX) fprintf(stderr, "zyapp: %s is over %d bytes; none of it is taken\n", file, ZYAPP_ENV_MAX);
	if (env->passed) fprintf(stderr, "zyapp: %s: %d of its lines passed over\n", file, env->passed);
	for (key = 0; key < ZYAPP_ENV_KEYS; key++)
		if (env->value[key][0] && setenv(zyapp_env_name(key), env->value[key], 1) != 0)
			die("the environment", NULL);
}

/* ---- The cards' keeper ----
 *
 * Outside the box, for as long as the app runs (the head of this file says
 * who it is). Its stage is a tmpfs at ZYAPP_STAGE and the app's process id,
 * shared, so that the copies of it in zyapp's namespace and in the box
 * follow it, with a folder for each card (ZYRUN_STAGE_CARD, _CARD2) and
 * the two pipes the app asks by (ZYRUN_ASK_PIPE, ZYRUN_SAID_PIPE).
 *
 * A card is put on the stage whole or not at all, and a folder's layer
 * the same way (tools/zycard.h): made aside, at a folder nothing follows,
 * and bound onto the stage in one step, so the box never sees a card's top
 * before the system's folders on it are hidden. The second card is taken
 * off in one step too, and lazily: the app may hold a file of it open, and
 * a card that left the slot waits for nobody. What the app still holds
 * open then reads on until it closes it, or fails as the card's device
 * does. The keeper itself holds nothing of a card open between two
 * requests, and lets go of a copy from the second card before it takes the
 * card off, so the card's filesystem is free the moment cardslot's is.
 *
 * It waits in one place for three things: the app's end, a change of
 * cardslot's file, a request in the pipe. A copy into Bios is done a piece
 * at a turn of the same loop, so none of the three waits for it. */
#define ZYAPP_RUN   "/run/zyperos"
#define ZYAPP_STAGE ZYAPP_RUN "/cards."

/* The signal the kernel sends the keeper when its parent, the app, has
 * ended (PR_SET_PDEATHSIG). Blocked in the keeper and read from a file with
 * what else it waits for, so it is never missed between two looks. */
#define KEEPER_GONE SIGUSR1

/* The requests one read of the pipe takes: all that a pipe holds (64 KiB),
 * so an app that says many moves in a row is read as fast as it writes.
 * And the reads of one pass of the loop, after which the keeper looks at
 * what else it waits for; at the app's end, the reads that empty the pipe. */
#define ASK_AT_ONCE 64
#define ASK_READS   4
#define ASK_READS_LAST 1024

static volatile sig_atomic_t keeper_term;

static void on_keeper_term(int sig)
{
	(void)sig;
	keeper_term = 1;
}

struct keeper {
	char stage[64], on[2][80], aside[80], ask[80], said[80];
	const char *card;             /* the system card's top */
	const char *state, *serial;   /* cardslot's file and the second card's serial; NULL with no second card */
	char card2[128];              /* the second card's top, while it is on the stage */
	bool bound;                   /* it is */
	int ask_fd, said_fd;          /* the two pipes, -1 with none */
	struct carddo doer;
	struct sendkeep send;         /* a send to another handheld, asked by the app (src/sendkeep.h) */
	struct movedkeep moved;       /* the moves the app says, to the list on the system card (src/movedkeep.h) */
	pid_t app;                    /* the app's process, which leads its group */
	unsigned long dropped, unsaid;
	uint32_t far_id;              /* the copy whose way was last said... */
	unsigned long long far_ms;    /* ...and when */
};

static void keeper_say(const char *what, const char *more)
{
	fprintf(stderr, "zyapp: the cards: %s%s%s\n", what, more ? " " : "", more ? more : "");
}

/* A request's answer into the pipe the app reads. It never waits: an app
 * that reads none finds the pipe full, and its answers go. */
static void keeper_answer(struct keeper *k, uint32_t id, int result)
{
	unsigned char said[CARDASK_SAID];

	cardask_said(said, id, result);
	if (k->said_fd >= 0 && write(k->said_fd, said, sizeof said) == (ssize_t)sizeof said) return;
	if (k->unsaid++ == 0) keeper_say("an answer was not taken (the app reads none):", strerror(errno));
}

/* The time that only goes on, in milliseconds */
static unsigned long long keeper_ms(void)
{
	struct timespec t;

	if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) return 0;
	return (unsigned long long)t.tv_sec * 1000 + (unsigned long long)t.tv_nsec / 1000000;
}

/* How far the copy at work is, into the pipe the app reads: every
 * CARDASK_FAR_MS at the most, and none for a copy that is over before the
 * first is due. One the pipe does not take is not said again: the next is
 * further on. */
static void keeper_far(struct keeper *k)
{
	unsigned char record[CARDASK_FAR];
	unsigned long long done, total, now = keeper_ms();
	uint32_t id;

	if (k->said_fd < 0 || !carddo_far(&k->doer, &id, &done, &total)) return;
	if (id != k->far_id) {
		/* A copy that has just begun: its first word is a wait from now */
		k->far_id = id;
		k->far_ms = now;
		return;
	}
	if (now - k->far_ms < CARDASK_FAR_MS) return;
	k->far_ms = now;
	cardask_far(record, id, (uint32_t)done, (uint32_t)total);
	/* Not taken (the app reads none, the pipe is full): the next says more */
	if (write(k->said_fd, record, sizeof record) != (ssize_t)sizeof record) k->far_ms = now;
}

/* The app's view of a folder at a card's top, around a change there
 * (src/carddo.h's `on` and `off`) */
static void keeper_layer_on(void *layers, int card, const char *name)
{
	struct keeper *k = layers;
	char why[ZYCARD_WHY] = "";

	if (zycard_add(k->doer.card[card].top, k->on[card], name, k->aside, why) != 0)
		keeper_say("a new folder is read only for the app until its next start:", why);
}

static void keeper_layer_off(void *layers, int card, const char *name)
{
	struct keeper *k = layers;
	char why[ZYCARD_WHY] = "";

	if (zycard_drop(k->on[card], name, why) != 0) keeper_say(why, strerror(errno));
}

static void keeper_off(struct keeper *k)
{
	uint32_t id;

	if (!k->bound) return;
	/* A copy from it ends first, its files closed: the card is held by
	 * nothing here once it is off the stage */
	if (carddo_gone(&k->doer, 1, &id)) keeper_answer(k, id, CARDASK_GONE);
	k->doer.card[1].top = k->doer.card[1].view = NULL;
	if (umount2(k->on[1], MNT_DETACH) != 0) keeper_say("taking the second card off the app's stage:", strerror(errno));
	else keeper_say("the second card is taken off the app's stage", NULL);
	k->bound = false;
}

/* The logs Report a Bug saved, off a card's top before an app sees it
 * (src/cardlogs.h): false where they are there still, and the card then
 * does not go on the stage */
static bool keeper_logs(const char *card)
{
	char why[CARDLOGS_WHY];
	int r = cardlogs_aside(card, why);

	if (r == CARDLOGS_MOVED) keeper_say("the saved logs at the card's top are now in ZyperOS/logs", NULL);
	if (r == CARDLOGS_STAYS) keeper_say("no card for the app, as saved logs stay at its top:", why);
	return r != CARDLOGS_STAYS;
}

static void keeper_on(struct keeper *k, const char *card)
{
	char why[ZYCARD_WHY] = "";
	int e;

	if (snprintf(k->card2, sizeof k->card2, "%s", card) >= (int)sizeof k->card2) {
		keeper_say("the second card's place has too long a name:", card);
		return;
	}
	if (!keeper_logs(card)) return;
	if (zycard_put(card, k->aside, k->on[1], why) != 0) {
		e = errno;
		keeper_say(why[0] ? why : "the second card onto the stage", strerror(e));
		return;
	}
	k->bound = true;
	k->doer.card[1].top = k->card2;
	k->doer.card[1].view = k->on[1];
	keeper_say("the second card is on the app's stage, from", card);
}

/* cardslot's file as it is now, and the stage made to agree */
static void keeper_look(struct keeper *k)
{
	static char text[4096 + 1];
	struct zyapp_card2 c;
	long n = small_read(k->state, text, 4096);
	bool on;

	zyapp_card2_read(n > 0 && n <= 4096 ? text : NULL, n > 0 && n <= 4096 ? (size_t)n : 0, &c);
	on = zyapp_card2_on(&c, k->serial);
	if (on && !k->bound) keeper_on(k, c.mount);
	else if (!on && k->bound) keeper_off(k);
}

static void keeper_end(struct keeper *k, int status)
{
	carddo_end(&k->doer);
	sendkeep_end(&k->send);
	if (!movedkeep_end(&k->moved)) keeper_say("the list of the app's moves could not be put on the card", NULL);
	keeper_off(k);
	umount2(k->on[0], MNT_DETACH);
	umount2(k->aside, MNT_DETACH);
	rmdir(k->aside);
	umount2(k->stage, MNT_DETACH);
	rmdir(k->stage);
	_exit(status);
}

/* What the app wrote into its pipe: whole requests, each done and
 * answered, and everything else dropped */
/* What the app wrote into its pipe, read until the pipe is empty or the
 * pass has had its reads. `last`: the app has ended. Then the pipe is
 * read EMPTY, and only the moves it said are taken from it: an app that
 * moves a thing, says so and ends must not lose that word, since a list
 * that lacks its last move says a false thing of what it has; while a
 * change of a card asked for with its last breath has nobody to answer
 * to, and is not begun. True where the pipe was read empty: where the
 * reading ended for another reason, what is behind it was not read. */
static bool keeper_asked(struct keeper *k, bool last)
{
	static unsigned char buf[ASK_AT_ONCE * CARDASK_RECORD];
	struct cardask ask;
	bool empty = false;
	ssize_t n;
	size_t at;
	int r, reads;

	for (reads = last ? ASK_READS_LAST : ASK_READS; reads > 0; reads--) {
		do n = read(k->ask_fd, buf, sizeof buf);
		while (n < 0 && errno == EINTR);
		if (n <= 0) {
			empty = true;
			break;
		}
		if (n % CARDASK_RECORD != 0) {
			if (k->dropped++ == 0) keeper_say("what the app wrote into its pipe is no request; dropped", NULL);
			break;
		}
		for (at = 0; at < (size_t)n; at += CARDASK_RECORD) {
			if (!cardask_read(buf + at, &ask)) {
				if (k->dropped++ == 0) keeper_say("what the app wrote into its pipe is no request; dropped", NULL);
				continue;
			}
			if (last) {
				k->moved.root[0] = k->doer.card[0].top;
				k->moved.root[1] = k->doer.card[1].top;
				movedkeep_asked(&k->moved, &ask);
				continue;
			}
			/* A send's records first: the list, and the request, which is
			 * answered now where it is refused and later where portkeys has
			 * it (cards_keeper's loop) */
			k->send.root[0] = k->doer.card[0].top;
			k->send.root[1] = k->doer.card[1].top;
			if (sendkeep_asked(&k->send, &ask, (long)keeper_ms(), &r)) {
				if (r < 0) continue;
				keeper_answer(k, ask.id, r);
				fprintf(stderr, "zyapp: the cards: request %lu (a send): %s\n", (unsigned long)ask.id, cardask_result_text(r));
				continue;
			}
			/* A move the app says: to the list, with nothing to answer */
			k->moved.root[0] = k->doer.card[0].top;
			k->moved.root[1] = k->doer.card[1].top;
			{
				const int refused = k->moved.refused, dropped = k->moved.dropped, lost = k->moved.lost;

				if (movedkeep_asked(&k->moved, &ask)) {
					if (!refused && k->moved.refused)
						keeper_say("a move the app said names a place it cannot have moved a thing from or to; not kept (said once)", NULL);
					if (!dropped && k->moved.dropped)
						keeper_say("a move the app said is not kept: no list on the card, or the most of a run; the app runs on (said once)", NULL);
					if (!lost && k->moved.lost)
						keeper_say("a move the app said did not come whole; this run's list says that it is not whole (said once)", NULL);
					continue;
				}
			}
			r = carddo_ask(&k->doer, &ask);
			if (r == CARDDO_WORKING) continue;
			keeper_answer(k, ask.id, r);
			fprintf(stderr, "zyapp: the cards: request %lu (kind %d, card %d): %s\n", (unsigned long)ask.id,
			        ask.what, ask.card + 1, cardask_result_text(r));
		}
	}
	/* Nothing is put on the card here: the list of the app's moves goes
	 * there once, at the run's end (src/movedkeep.h), so the pipe is read
	 * again at once */
	return empty;
}

/* The two pipes on the stage, open; with either missing the app has its
 * cards and no way to ask */
static void keeper_pipes(struct keeper *k)
{
	k->ask_fd = k->said_fd = -1;
	if (mkfifo(k->ask, 0600) != 0 || mkfifo(k->said, 0600) != 0) {
		keeper_say("no pipe on the stage:", strerror(errno));
	} else {
		/* For both ways, so neither end waits for the app and the pipes
		 * stay as they are when it closes its own */
		k->ask_fd = open(k->ask, O_RDWR | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
		k->said_fd = open(k->said, O_RDWR | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
		if (k->ask_fd >= 0 && k->said_fd >= 0) return;
		keeper_say("the stage's pipes do not open:", strerror(errno));
	}
	if (k->ask_fd >= 0) close(k->ask_fd);
	if (k->said_fd >= 0) close(k->said_fd);
	k->ask_fd = k->said_fd = -1;
	unlink(k->ask);
	unlink(k->said);
}

/* The app's end, asked of the kernel as the keeper's first step: the file
 * that becomes readable when its parent has ended. In this order: the
 * signal blocked, its file opened, the kernel asked for it, and only then
 * the parent looked at, which ends the keeper where it has gone already
 * (it was the app, `app`, when this process was made: another parent now
 * means it ended before the kernel was asked, and no signal would come). */
static int keeper_follow(pid_t app)
{
	sigset_t gone;
	int fd;

	sigemptyset(&gone);
	sigaddset(&gone, KEEPER_GONE);
	if (sigprocmask(SIG_BLOCK, &gone, NULL) != 0 ||
	    (fd = signalfd(-1, &gone, SFD_CLOEXEC | SFD_NONBLOCK)) < 0 ||
	    prctl(PR_SET_PDEATHSIG, KEEPER_GONE, 0, 0, 0) != 0) {
		keeper_say("the kernel is not asked for the app's end (PR_SET_PDEATHSIG):", strerror(errno));
		_exit(1);
	}
	if (getppid() != app) _exit(0);
	return fd;
}

/* The keeper itself: `app` is the process it keeps the stage for, `card`
 * the system card's top, `ask` where zyapp says whether the app has the
 * card ("g", or nothing and the end of the pipe), `say` where this
 * answers: "r" once the stage is there, then "b" once the system card is
 * on it (and the second, where it is in), or "x" where it could not be
 * put there. */
/* For the keeper, set before it is started: the folder with its pipes to
 * portkeys for a send (--send; NULL where this handheld sends nothing for an
 * app), and the app's id, which the system's pages name it by */
static const char *keeper_send_dir, *keeper_app_id;

static void cards_keeper(pid_t app, const char *card, const char *state, const char *serial, int ask, int say)
{
	char watch[ZYAPP_PATH], buf[4096], why[ZYCARD_WHY] = "", c;
	struct pollfd fds[4];
	struct sigaction sa;
	static struct keeper k;
	char *slash;
	bool gone = false;
	uint32_t id;
	ssize_t r;
	int n;

	/* Before anything else: from here on the app's end is never missed */
	fds[0].fd = keeper_follow(app);
	fds[0].events = POLLIN;
	memset(&k, 0, sizeof k);
	k.card = card;
	k.state = state;
	k.serial = serial;
	k.ask_fd = k.said_fd = -1;
	carddo_init(&k.doer);
	k.app = app;
	sendkeep_init(&k.send, keeper_send_dir, keeper_app_id);
	movedkeep_init(&k.moved);
	k.doer.layers = &k;
	k.doer.on = keeper_layer_on;
	k.doer.off = keeper_layer_off;
	snprintf(k.stage, sizeof k.stage, ZYAPP_STAGE "%ld", (long)app);
	snprintf(k.on[0], sizeof k.on[0], "%s/" ZYRUN_STAGE_CARD, k.stage);
	snprintf(k.on[1], sizeof k.on[1], "%s/" ZYRUN_STAGE_CARD2, k.stage);
	snprintf(k.ask, sizeof k.ask, "%s/" ZYRUN_ASK_PIPE, k.stage);
	snprintf(k.said, sizeof k.said, "%s/" ZYRUN_SAID_PIPE, k.stage);
	snprintf(k.aside, sizeof k.aside, "%s.aside", k.stage);
	setsid();
	if (chdir("/") != 0) _exit(1);
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = on_keeper_term;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGTERM, &sa, NULL);
	signal(SIGHUP, SIG_IGN);
	signal(SIGPIPE, SIG_IGN);

	/* cardslot writes its file whole and renames it in: its folder is
	 * what changes. With no watch there is no second card for the app,
	 * and the system card all the same. */
	fds[1].fd = -1;
	fds[1].events = POLLIN;
	if (k.state) {
		n = snprintf(watch, sizeof watch, "%s", k.state);
		slash = n > 0 && n < (int)sizeof watch ? strrchr(watch, '/') : NULL;
		if (slash && slash != watch) {
			*slash = '\0';
			fds[1].fd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
		}
		if (fds[1].fd < 0 ||
		    inotify_add_watch(fds[1].fd, watch, IN_MOVED_TO | IN_CLOSE_WRITE | IN_DELETE | IN_MOVED_FROM) < 0) {
			keeper_say("no watch for the second card on", k.state);
			if (fds[1].fd >= 0) close(fds[1].fd);
			fds[1].fd = -1;
			k.state = NULL;
		}
	}
	/* The stage; one left by a process of this number that was killed
	 * goes first */
	if (mkdir(ZYAPP_RUN, 0755) != 0 && errno != EEXIST) {
		keeper_say("making " ZYAPP_RUN ":", strerror(errno));
		_exit(1);
	}
	umount2(k.stage, MNT_DETACH);
	if ((mkdir(k.stage, 0755) != 0 && errno != EEXIST) ||
	    mount("zyapp", k.stage, "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "size=16k,mode=0755") != 0) {
		keeper_say("making its stage:", strerror(errno));
		rmdir(k.stage);
		_exit(1);
	}
	if (mount(NULL, k.stage, NULL, MS_SHARED, NULL) != 0) {
		keeper_say("sharing its stage:", strerror(errno));
		keeper_end(&k, 1);
	}
	if (write(say, "r", 1) != 1) keeper_end(&k, 1);
	do r = read(ask, &c, 1);
	while (r < 0 && errno == EINTR);
	close(ask);
	/* An app that does not ask for the card, or one that never started */
	if (r != 1 || c != 'g') keeper_end(&k, 0);
	/* The system card, in its layers, on its folder, with no saved logs at
	 * its top. Where it cannot be put there like that, the folder goes too,
	 * and zyapp starts the app with no card: a stage is never handed on
	 * with a card that has no layers. */
	if (!keeper_logs(k.card)) {
		if (write(say, "x", 1) != 1) {}
		keeper_end(&k, 1);
	}
	if (mkdir(k.on[0], 0555) != 0 || zycard_put(k.card, k.aside, k.on[0], why) != 0) {
		n = errno;
		keeper_say(why[0] ? why : "the card onto the stage", strerror(n));
		if (write(say, "x", 1) != 1) {}
		keeper_end(&k, 1);
	}
	k.doer.card[0].top = k.card;
	k.doer.card[0].view = k.on[0];
	keeper_pipes(&k);
	if (k.state) {
		if (mkdir(k.on[1], 0555) != 0) {
			keeper_say("no folder for the second card on the stage:", strerror(errno));
			k.state = NULL;
		} else {
			keeper_look(&k);
		}
	}
	if (write(say, "b", 1) != 1) keeper_end(&k, 1);
	close(say);
	fds[2].fd = k.ask_fd;
	fds[2].events = POLLIN;
	while (!keeper_term) {
		/* With a copy at work nothing is waited for: what there is to
		 * read is read, and then the copy's next piece */
		const bool working = carddo_working(&k.doer, &id);
		uint32_t sent;
		int ended;

		/* portkeys's pipe for a send, which is asked anew when its writer
		 * left; and a wait with an end only while a send's line is not
		 * taken yet */
		fds[3].fd = sendkeep_fd(&k.send);
		fds[3].events = POLLIN;
		fds[3].revents = 0;
		if (poll(fds, 4, working ? 0 : sendkeep_wait(&k.send, (long)keeper_ms())) < 0) {
			if (errno == EINTR) continue;
			break;
		}
		if (fds[0].revents) {
			gone = true;
			break;
		}
		if (fds[1].fd >= 0 && fds[1].revents) {
			while (read(fds[1].fd, buf, sizeof buf) > 0) {}
			keeper_look(&k);
		}
		if (fds[2].fd >= 0 && fds[2].revents) keeper_asked(&k, false);
		/* A send that waited its turn is judged again now, with the cards
		 * as they are now: the second one may have left, or be another */
		k.send.root[0] = k.doer.card[0].top;
		k.send.root[1] = k.doer.card[1].top;
		n = sendkeep_tick(&k.send, (long)keeper_ms(), fds[3].fd >= 0 && (fds[3].revents & POLLIN) != 0,
		                  fds[3].fd >= 0 && (fds[3].revents & (POLLHUP | POLLERR | POLLNVAL)) != 0, &sent, &ended);
		if (n == SENDKEEP_CONTINUE) {
			/* portkeys stopped the app for the pages and is gone: nobody
			 * else continues it, and an app never stays stopped for a send */
			kill(-k.app, SIGCONT);
			keeper_say("portkeys went away over a send's pages: the app is continued here", NULL);
		}
		if (n != SENDKEEP_NOTHING) {
			keeper_answer(&k, sent, ended);
			fprintf(stderr, "zyapp: the cards: request %lu (a send): %s\n", (unsigned long)sent, cardask_result_text(ended));
		}
		if (carddo_working(&k.doer, &id)) {
			n = carddo_step(&k.doer);
			if (n == CARDDO_WORKING) keeper_far(&k);
			if (n != CARDDO_WORKING) {
				keeper_answer(&k, id, n);
				fprintf(stderr, "zyapp: the cards: request %lu (a BIOS file): %s\n", (unsigned long)id,
				        cardask_result_text(n));
			}
		}
	}
	/* The app has ended, or the keeper is told to: what the app said last
	 * is still in its pipe, which the keeper holds open at both ends. The
	 * list of its moves gets its end only where the app has ended: the end
	 * says that every move the app said is in the list. */
	if (!gone) {
		fds[0].revents = 0;
		gone = poll(fds, 1, 0) > 0 && fds[0].revents;
	}
	/* ...and where the pipe was read empty: with something left unread in
	 * it, a move may be missing */
	if ((k.ask_fd >= 0 && !keeper_asked(&k, true)) || !gone) movedkeep_no_end(&k.moved);
	keeper_end(&k, 0);
}

/* The keeper's process, for the one who started it to take its end where
 * it ends before the app starts (keeper_start, keeper_tell): 0 for none */
static pid_t keeper_pid;

/* The end of a keeper that has ended, or is ending, taken: the app starts
 * with no child that is gone */
static void keeper_reap(void)
{
	int status;

	if (keeper_pid <= 0) return;
	while (waitpid(keeper_pid, &status, 0) < 0 && errno == EINTR) {}
	keeper_pid = 0;
}

/* The keeper started, its stage's path into `stage` ("" with none): a child
 * of this process, which becomes the app, so that the kernel tells it of
 * the app's end (keeper_follow). The two pipes' ends for keeper_tell, in
 * *ask and *say. */
static void keeper_start(const char *card, const char *state, const char *serial, char stage[64], int *ask, int *say)
{
	int a[2], s[2];
	pid_t app = getpid();
	char c;
	ssize_t r;

	stage[0] = '\0';
	*ask = *say = -1;
	if (pipe2(a, O_CLOEXEC) != 0) die("a pipe", NULL);
	if (pipe2(s, O_CLOEXEC) != 0) die("a pipe", NULL);
	if ((keeper_pid = fork()) < 0) die("starting the cards' keeper", NULL);
	if (keeper_pid == 0) {
		close(a[1]);
		close(s[0]);
		cards_keeper(app, card, state, serial, a[0], s[1]);
		_exit(0);
	}
	close(a[0]);
	close(s[1]);
	do r = read(s[0], &c, 1);
	while (r < 0 && errno == EINTR);
	if (r != 1 || c != 'r') {
		/* It said why, and is gone: the app starts with no card */
		close(a[1]);
		close(s[0]);
		keeper_reap();
		return;
	}
	snprintf(stage, 64, ZYAPP_STAGE "%ld", (long)app);
	*ask = a[1];
	*say = s[0];
}

/* The keeper told whether the app has the card. With it, this waits until
 * the cards are on the stage, so the box is built with them in it, and is
 * true; false where the keeper could not put the card there, or where the
 * app has none: the keeper then ends and takes its stage with it. */
static bool keeper_tell(int ask, int say, bool card)
{
	char c = 0;
	ssize_t r = 0;

	if (ask < 0) return false;
	if (card && write(ask, "g", 1) == 1) {
		do r = read(say, &c, 1);
		while (r < 0 && errno == EINTR);
	}
	close(ask);
	close(say);
	/* Without the card on its stage the keeper ends, and takes the stage
	 * with it: its end is taken here, before the app is there */
	if (r != 1 || c != 'b') keeper_reap();
	return r == 1 && c == 'b';
}

/* The folders the player picked that are folders of the card's own now:
 * each asked of its name itself, never through a link */
static void picks_take(const char *file, const char *card_dir, struct zyapp_picks *p)
{
	static char text[ZYAPP_PICKS * (ZYAPP_PICK_MAX + 2) + 1];
	struct zyapp_picks said;
	char path[ZYAPP_PATH];
	struct stat st;
	long n = small_read(file, text, sizeof text - 1);
	int i;

	memset(p, 0, sizeof *p);
	if (n <= 0) return;
	if ((size_t)n > sizeof text - 1) {
		fprintf(stderr, "zyapp: %s is larger than four folders' names; none of it is taken\n", file);
		return;
	}
	zyapp_picks_read(text, (size_t)n, &said);
	for (i = 0; i < said.n; i++) {
		if (snprintf(path, sizeof path, "%s/%s", card_dir, said.name[i]) >= (int)sizeof path ||
		    lstat(path, &st) != 0 || !S_ISDIR(st.st_mode)) {
			fprintf(stderr, "zyapp: the picked folder \"%s\" is no folder of the card's now; left out\n",
			        said.name[i]);
			continue;
		}
		memcpy(p->name[p->n++], said.name[i], sizeof said.name[i]);
	}
}

/* Whether this app was allowed the motor, said to portkeys, which reads the
 * app's pipe: the file ZYRUN_MOTOR_FILE in the pipe's folder holds the word,
 * or is not there (src/zyrun.h, "The motor"). What an earlier start of this
 * run left goes first, so a file is never one start's word for the next.
 * Where it cannot be written the app has no motor in this run, and is told
 * so by its wishes that nothing answers. False where an earlier word could
 * not be removed: the app is then given no pipe at all. */
static bool motor_word(const char *dir, bool allowed)
{
	char path[PATH_MAX];
	int fd;

	if (snprintf(path, sizeof path, "%s/" ZYRUN_MOTOR_FILE, dir) >= (int)sizeof path) return false;
	if (unlink(path) != 0 && errno != ENOENT) {
		fprintf(stderr, "zyapp: %s could not be removed (%s): the app starts with no pipe to portkeys\n", path, strerror(errno));
		return false;
	}
	if (!allowed) return true;
	fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0444);
	if (fd < 0 || write(fd, ZYRUN_MOTOR_WORD "\n", sizeof ZYRUN_MOTOR_WORD) != (ssize_t)sizeof ZYRUN_MOTOR_WORD) {
		fprintf(stderr, "zyapp: %s could not be written (%s): no motor in this run\n", path, strerror(errno));
		if (fd >= 0) {
			close(fd);
			unlink(path);
		}
		/* No word is no motor, which portkeys holds: the pipe stays */
		return true;
	}
	close(fd);
	return true;
}

struct start_more {
	const char *env;     /* --env */
	const char *eq[3];   /* --eq */
	const char *sound[3];  /* --sound: the equalizer's share, the app's two ALSA files */
	const char *card2;   /* --card2: cardslot's state file */
	const char *rumble;  /* --rumble: the folder with the motor's pipe */
	const char *lights;  /* --lights: the folder with the LEDs' pipe */
	const char *keys;    /* --keys: a script for the buttons */
	const char *send;    /* --send: the folder with the keeper's pipes to portkeys for a send */
	const char *kernel;  /* --kernel: the level the handheld's apps need its kernel to state */
	const char *ca;      /* --ca: the system's certificates file */
	bool picker;         /* --picker */
	bool fb;             /* --fb: the frame buffer's node in the box */
	bool computer;       /* --computer: the catalog's start test, no handheld's start */
};

static void tasks_limit(bool must);

static int start(const char *apps_dir, const char *id, const char *card_dir, const struct start_more *given)
{
	struct zyapp_where w;
	struct zyapp_plan p;
	struct zyapp_picks picks;
	struct zyapp_more more;
	struct zyapp_env env;
	zypack_manifest m;
	enum zyapp_bad bad;
	char stage[64] = "", door[16];
	unsigned said;
	int top, ask = -1, say = -1, i;

	/* The id first: nothing is opened by a name that is not one */
	if ((bad = zyapp_where(apps_dir, id, &w)) != ZYAPP_OK)
		refuse("%s: %s", zyapp_bad_text(bad), bad == ZYAPP_BAD_ID ? id : apps_dir);
	if (given->keys && strncmp(given->keys, PLACE "/", strlen(PLACE) + 1) == 0)
		refuse("a script under " PLACE " is not there once the pack is mounted: %s", given->keys);
	/* The kernel's level, before anything of the app is opened: launch.sh
	 * goes by an answer it kept, and this one is the running kernel's */
	if (!given->kernel && !given->computer)
		refuse("%s does not start: whoever asked named no level for this kernel (--kernel)", id);
	if (given->kernel) {
		struct utsname kernel;
		char why[160];

		if (uname(&kernel) != 0) die("uname", NULL);
		if (!zyrun_level_holds(kernel.version, given->kernel, why, sizeof why))
			refuse("%s does not start: %s", id, why);
	}
	/* The launcher's file and the keeper before /tmp is covered and the
	 * namespace is zyapp's own: the file is in /tmp, and the keeper's
	 * stage has to be there when the namespace is copied. A keeper only
	 * for an app the player allowed the card; whether it asks for it is
	 * the pack's to say, which is not read yet (keeper_tell). */
	env_take(given->env, &env);
	said = allowed_read(w.allowed);
	keeper_send_dir = given->send;
	keeper_app_id = id;
	if ((said & ZYAPP_CARD) && card_dir[0] == '/')
		keeper_start(card_dir, given->card2 && env.card2[0] ? given->card2 : NULL, env.card2, stage, &ask, &say);
	memset(&more, 0, sizeof more);
	/* After the cards' keeper, which has no part in the app's end of the
	 * door, and before the pack is mounted, whose mount it would hold */
	if (given->sound[0]) {
		const int others[] = { ask, say }, fd = appsound_start(given->sound[0], others, 2);

		if (fd < 0) die("the sound's door", NULL);
		snprintf(door, sizeof door, "%d", fd);
		more.sound[0] = door;
		more.sound[1] = given->sound[1];
		more.sound[2] = given->sound[2];
	}
	picks_take(w.folders, card_dir, &picks);
	top = pack_mount(pack_open(w.pack), w.pack);
	pack_manifest(top, w.pack, &m);
	close(top);
	more.picks = &picks;
	more.stage = stage[0] ? stage : NULL;
	for (i = 0; i < 3; i++) more.eq[i] = given->eq[i];
	more.rumble = given->rumble;
	more.send = given->send != NULL;
	more.lights = given->lights;
	more.keys = given->keys;
	more.ca = given->ca;
	more.fb = given->fb;
	bad = zyapp_plan(&m, id, said, &w, card_dir, MOUNT, &more, &p);
	if (bad != ZYAPP_OK) keeper_tell(ask, say, false);
	switch (bad) {
	case ZYAPP_OK:
		break;
	case ZYAPP_BAD_OTHER:
		refuse("%s holds the pack of %s, not its own", w.dir, m.id);
		break;
	case ZYAPP_BAD_RUNTIME:
		refuse("%s runs on %s, and only native apps start yet", id, m.runtime);
		break;
	case ZYAPP_BAD_API:
		refuse("%s needs API level %d, and this system gives %d", id, m.api, ZYAPP_API);
		break;
	default:
		refuse("%s: %s", id, zyapp_bad_text(bad));
	}
	if (!keeper_tell(ask, say, p.card) && more.stage) {
		/* No card on a stage: the plan again without one, which no step
		 * of it can refuse now */
		more.stage = NULL;
		if (p.card) fprintf(stderr, "zyapp: %s starts with no card: its keeper could not put one on a stage\n", id);
		if (zyapp_plan(&m, id, said, &w, card_dir, MOUNT, &more, &p) != ZYAPP_OK) refuse("%s: no plan", id);
	}
	if (more.rumble && !motor_word(more.rumble, p.motor)) {
		/* An earlier start's word may stand there, and it is not this
		 * app's: no pipe at all in this run, so no wish reaches portkeys */
		more.rumble = NULL;
		if (zyapp_plan(&m, id, said, &w, card_dir, MOUNT, &more, &p) != ZYAPP_OK) refuse("%s: no plan", id);
	}
	if (mkdir(w.data, 0755) != 0 && errno != EEXIST) die("making", w.data);
	if (mkdir(w.cache, 0755) != 0 && errno != EEXIST) die("making", w.cache);
	if (p.folder[0] && mkdir(p.folder, 0755) != 0 && errno != EEXIST) die("making", p.folder);
	if (setenv("ZY_ALLOWED", p.allowed, 1) != 0 ||
	    (p.picked[0] ? setenv("ZY_PICKED", p.picked, 1) : unsetenv("ZY_PICKED")) != 0 ||
	    (given->picker ? setenv("ZY_PICKER", "1", 1) : unsetenv("ZY_PICKER")) != 0)
		die("the environment", NULL);
	fprintf(stderr, "zyapp: %s %s (build %ld), allowed: %s\n", m.id, m.version, m.build,
	        p.allowed[0] ? p.allowed : "its own folder alone");
	/* Last of all, with its keeper started and everything read: from here
	 * on this process is the app, and what it starts is counted with it */
	tasks_limit(!given->computer);
	execv(p.argv[0], (char *const *)p.argv);
	die("starting", p.argv[0]);
}

/* ---- The app's own group of processes ----
 *
 * How many processes and threads an app has at once (src/zyrun.h, "How
 * many processes", has the reason and the whole layout): one group of the
 * kernel's pids controller a run, under ZYRUN_TASKS_PARENT, with pids.max,
 * and the process that becomes the app moved into it. Nothing is mounted
 * here: the one cgroup2 mount is the system's start's. No other process is
 * moved, the root group gets no setting but "+pids" handed on, and no
 * other controller is named, whatever a kernel has. */

/* statfs's word for cgroup v2 (linux/magic.h) */
#ifndef CGROUP2_SUPER_MAGIC
#define CGROUP2_SUPER_MAGIC 0x63677270
#endif

/* text written whole into the file there is at path */
static bool file_put(const char *path, const char *text)
{
	const int fd = open(path, O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
	ssize_t n = -1;
	int e;

	if (fd >= 0) n = write(fd, text, strlen(text));
	e = errno;
	if (fd >= 0) close(fd);
	errno = e;
	return n == (ssize_t)strlen(text);
}

/* This process, which is about to become the app, into a group of its own
 * with the limit. Where there is none to be had the line says why, and with
 * `must`, a handheld's start, the app does not start. On a computer
 * (--computer) it starts all the same. */
static void tasks_limit(bool must)
{
	char group[96], path[128], text[32], list[512];
	const char *why = NULL;
	struct statfs fs;
	long n;

	errno = 0;
	if (statfs(ZYRUN_TASKS_MOUNT, &fs) != 0 || (unsigned long)fs.f_type != CGROUP2_SUPER_MAGIC) {
		why = "no cgroup2 at " ZYRUN_TASKS_MOUNT " (a kernel with no control groups, or a system whose start "
		      "mounts none)";
		errno = 0;
	} else if ((n = small_read(ZYRUN_TASKS_MOUNT "/cgroup.controllers", list, sizeof list - 2)) < 0 ||
	           (list[n] = '\0', !zyrun_controller_listed(list, "pids"))) {
		why = "this kernel has no pids controller for cgroup v2 (CONFIG_CGROUP_PIDS)";
		errno = 0;
	} else if (!file_put(ZYRUN_TASKS_MOUNT "/cgroup.subtree_control", "+pids")) {
		why = "the root group does not hand the pids controller on";
	} else if (mkdir(ZYRUN_TASKS_PARENT, 0755) != 0 && errno != EEXIST) {
		why = "making " ZYRUN_TASKS_PARENT;
	} else if (!file_put(ZYRUN_TASKS_PARENT "/cgroup.subtree_control", "+pids")) {
		why = ZYRUN_TASKS_PARENT " does not hand the pids controller on";
	} else {
		snprintf(group, sizeof group, ZYRUN_TASKS_GROUP "%ld", (long)getpid());
		if (mkdir(group, 0755) != 0 && errno != EEXIST) {
			why = "making the app's group";
		} else {
			snprintf(path, sizeof path, "%s/pids.max", group);
			snprintf(text, sizeof text, "%d", ZYRUN_TASKS_MOST);
			if (!file_put(path, text)) {
				why = "setting the group's pids.max";
			} else {
				snprintf(path, sizeof path, "%s/cgroup.procs", group);
				snprintf(text, sizeof text, "%ld", (long)getpid());
				if (!file_put(path, text)) why = "moving into the app's group";
			}
			if (why) {
				const int e = errno;

				rmdir(group);
				errno = e;
			}
		}
	}
	if (!why) {
		fprintf(stderr, "zyapp: %d processes and threads at the most (%s)\n", ZYRUN_TASKS_MOST, group);
		return;
	}
	fprintf(stderr, "zyapp: no process limit for this app: %s%s%s\n", why, errno ? ": " : "",
	        errno ? strerror(errno) : "");
	if (must) refuse("an app does not start without one here");
}

/* Whether the group at `group` has no process left, waited for `ms` at the
 * most: its cgroup.events says "populated 0", and the kernel wakes whoever
 * waits on that file when the word changes */
static bool tasks_empty(const char *group, int ms)
{
	char path[352], said[128];
	struct pollfd p;
	const unsigned long long until = keeper_ms() + (unsigned long long)ms;
	bool empty = false;

	snprintf(path, sizeof path, "%s/cgroup.events", group);
	if ((p.fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW)) < 0) return false;
	p.events = POLLPRI;
	for (;;) {
		const ssize_t n = pread(p.fd, said, sizeof said - 1, 0);
		unsigned long long now;

		said[n > 0 ? n : 0] = '\0';
		if (strstr(said, "populated 0")) {
			empty = true;
			break;
		}
		if ((now = keeper_ms()) >= until) break;
		if (poll(&p, 1, (int)(until - now)) < 0 && errno != EINTR) break;
	}
	close(p.fd);
	return empty;
}

/* Every app's group there is, removed: after an app's end its own, which
 * is empty once its processes are gone; before a start one a run that was
 * cut short left. One that still has processes gets the kernel's own kill
 * for a group first, where the kernel has that file (cgroup.kill, Linux
 * 5.14), and 3 s to empty: what is in an app's group is an app's, and
 * launch.sh has signalled it already. The parent and the root are not
 * touched. How many would not go. */
static int tasks_sweep(const char *when, int *gone)
{
	char group[320], path[352];
	struct dirent *e;
	struct stat st;
	DIR *d = opendir(ZYRUN_TASKS_PARENT);
	int stayed = 0;

	*gone = 0;
	if (!d) return 0;
	while ((e = readdir(d)) != NULL) {
		if (strncmp(e->d_name, "app.", 4) != 0) continue;
		if (snprintf(group, sizeof group, ZYRUN_TASKS_PARENT "/%s", e->d_name) >= (int)sizeof group) continue;
		if (lstat(group, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
		if (rmdir(group) != 0) {
			snprintf(path, sizeof path, "%s/cgroup.kill", group);
			if (!file_put(path, "1") && errno != ENOENT)
				fprintf(stderr, "zyapp: sweep%s%s: %s: %s\n", when ? " " : "", when ? when : "", path, strerror(errno));
			if (!tasks_empty(group, 3000) || rmdir(group) != 0) {
				stayed++;
				fprintf(stderr, "zyapp: sweep%s%s: the group %s still has processes; it stays\n", when ? " " : "",
				        when ? when : "", group);
				continue;
			}
		}
		(*gone)++;
	}
	closedir(d);
	return stayed;
}

/* ---- extract ---- */

/* buf as dest's file `name`, whole: a .part beside it, synced, renamed in */
static bool put_whole(int dest, const char *name, const char *buf, size_t n)
{
	char part[64];
	size_t at = 0;
	int fd;

	snprintf(part, sizeof part, "%s.part", name);
	fd = openat(dest, part, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
	if (fd < 0) return false;
	while (at < n) {
		ssize_t r = write(fd, buf + at, n - at);

		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) break;
		at += (size_t)r;
	}
	if (at < n || fsync(fd) != 0 || close(fd) != 0 || renameat(dest, part, dest, name) != 0) {
		int e = errno;

		if (at < n) close(fd);
		unlinkat(dest, part, 0);
		errno = e;
		return false;
	}
	return true;
}

static int extract(const char *pack, const char *dest_dir)
{
	static const struct { const char *name; size_t max; } more[] = {
		{ "icon.png", ZYAPP_ICON_MAX }, { "about.txt", ZYAPP_TEXT_MAX }, { "news.txt", ZYAPP_TEXT_MAX },
	};
	static char buf[ZYAPP_ICON_MAX];
	zypack_manifest m;
	size_t i;
	long n;
	int dest, top, left_out = 0;

	/* Both before /tmp is covered: either may be in it */
	if ((dest = open(dest_dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) < 0) die("opening", dest_dir);
	top = pack_mount(pack_open(pack), pack);
	/* The manifest first, and read as the launcher will read it: a pack
	 * whose manifest breaks a rule gives nothing */
	pack_manifest(top, pack, &m);
	if ((n = pack_read(top, ZYAPP_MANIFEST, buf, ZYPACK_FILE_MAX)) < 0) return ZYAPP_FAILED;
	if (!put_whole(dest, ZYAPP_MANIFEST, buf, (size_t)n)) die("writing", ZYAPP_MANIFEST);
	for (i = 0; i < sizeof more / sizeof more[0]; i++) {
		n = pack_read(top, more[i].name, buf, more[i].max);
		if (n >= 0) {
			if (!put_whole(dest, more[i].name, buf, (size_t)n)) die("writing", more[i].name);
			continue;
		}
		if (n == -2) left_out++;
		/* The pack has none, or none that is taken: no older pack's either */
		if (unlinkat(dest, more[i].name, 0) != 0 && errno != ENOENT) die("removing", more[i].name);
	}
	if (left_out) refuse("%s: %d of its files left out of %s", m.id, left_out, dest_dir);
	return 0;
}

/* ---- log ---- */

static volatile sig_atomic_t log_term;

static void on_term(int sig)
{
	(void)sig;
	log_term = 1;
}

static void write_all(int fd, const char *buf, size_t n)
{
	size_t at = 0;

	while (at < n) {
		ssize_t r = write(fd, buf + at, n - at);

		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) return;
		at += (size_t)r;
	}
}

/* The app's output on its way into the launcher's log. That log is the
 * system's, read by the player and sent with a report, and an app writes
 * what it likes: so what goes on is made of whole lines, each written in
 * one piece to a file opened to be added to, with the app's mark at its
 * head (its id and a bar) and a new line at its end. No byte of an app's
 * stands at the head of a line of that log, and none between two lines of
 * another program's.
 *
 * A line longer than LOG_LINE bytes goes on in further lines, each marked
 * as going on ("|+" for "|"); one the app never ended has its new line
 * added. And no byte that moves a terminal's cursor or changes what is
 * shown reaches that log: a carriage return, an escape, every other
 * control byte and the second set's controls in UTF-8 (C2 80 to C2 9F)
 * become "?", a tab a space. The app's own log.txt is the app's: it has
 * its bytes as they were written. */
#define LOG_LINE 512
#define LOG_MARK 64
struct log_out {
	const char *mark;  /* the app's id; NULL for none */
	char line[LOG_LINE];
	size_t n;
	bool more;         /* the line at work goes on from one cut for its length */
	bool c2;           /* a C2 held back: with the byte after it, it may be a control */
};

/* The line at work, written in one piece */
static void log_line(struct log_out *o)
{
	char out[LOG_MARK + 3 + LOG_LINE + 1];
	size_t at = 0, m = o->mark ? strlen(o->mark) : 0;

	if (m > LOG_MARK) m = LOG_MARK;
	if (o->mark) {
		memcpy(out, o->mark, m);
		at = m;
		out[at++] = '|';
	}
	if (o->more) out[at++] = '+';
	if (o->mark || o->more) out[at++] = ' ';
	memcpy(out + at, o->line, o->n);
	at += o->n;
	out[at++] = '\n';
	write_all(1, out, at);
	o->n = 0;
}

static void log_put(struct log_out *o, char c)
{
	if (o->n == LOG_LINE) {
		log_line(o);
		o->more = true;
	}
	o->line[o->n++] = c;
}

static void log_byte(struct log_out *o, unsigned char c)
{
	if (o->c2) {
		o->c2 = false;
		if (c >= 0x80 && c <= 0x9f) {
			log_put(o, '?');
			return;
		}
		log_put(o, (char)0xc2);
	}
	if (c == '\n') {
		log_line(o);
		o->more = false;
	} else if (c == 0xc2) {
		o->c2 = true;
	} else if (c == '\t') {
		log_put(o, ' ');
	} else if (c < 0x20 || c == 0x7f) {
		log_put(o, '?');
	} else {
		log_put(o, (char)c);
	}
}

/* What is left of a line the app did not end, with its new line */
static void log_end(struct log_out *o)
{
	if (o->c2) {
		o->c2 = false;
		log_put(o, '?');
	}
	if (o->n > 0) log_line(o);
	o->more = false;
}

static int log_copy(const char *path, const char *mark)
{
	char buf[4096];
	struct log_out out = { .mark = mark };
	struct pollfd in = { 0, POLLIN, 0 };
	struct sigaction sa;
	sigset_t term, before;
	long passed = 0, since = 0;
	bool draining = false;
	int fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOFOLLOW, 0644);

	if (fd < 0) fprintf(stderr, "zyapp: %s: %s; its output goes to this log alone\n", path, strerror(errno));
	/* One left over its size by a power cut */
	else logcap_trim(path, ZYAPP_LOG_MAX, ZYAPP_LOG_HEAD, ZYAPP_LOG_TAIL);
	/* TERM is taken only inside the wait for input, so none is missed
	 * between looking at the flag and waiting */
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = on_term;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGTERM, &sa, NULL);
	sigemptyset(&term);
	sigaddset(&term, SIGTERM);
	sigprocmask(SIG_BLOCK, &term, &before);
	sigdelset(&before, SIGTERM);
	for (;;) {
		ssize_t r;

		if (log_term && !draining) {
			/* What is in the pipe already, then the end */
			draining = true;
			fcntl(0, F_SETFL, fcntl(0, F_GETFL) | O_NONBLOCK);
		}
		if (!draining && ppoll(&in, 1, NULL, &before) < 0) {
			if (errno == EINTR) continue;
			break;
		}
		r = read(0, buf, sizeof buf);
		if (r < 0 && errno == EINTR) continue;
		if (r <= 0) break;
		if (fd >= 0) {
			write_all(fd, buf, (size_t)r);
			since += r;
			if (since >= ZYAPP_LOG_MAX / 8) {
				since = 0;
				logcap_trim(path, ZYAPP_LOG_MAX, ZYAPP_LOG_HEAD, ZYAPP_LOG_TAIL);
			}
		}
		if (passed < ZYAPP_LOG_PASS) {
			size_t n = (size_t)r;

			if (passed + (long)n > ZYAPP_LOG_PASS) n = (size_t)(ZYAPP_LOG_PASS - passed);
			size_t i;

			for (i = 0; i < n; i++) log_byte(&out, (unsigned char)buf[i]);
			passed += r;
			if (passed >= ZYAPP_LOG_PASS) {
				char said[ZYAPP_PATH + 64];
				int k = snprintf(said, sizeof said, "zyapp: the rest of its output is in %s\n", path);

				log_end(&out);
				if (k > 0 && k < (int)sizeof said) write_all(1, said, (size_t)k);
			}
		}
	}
	log_end(&out);
	if (fd >= 0) close(fd);
	return 0;
}

/* ---- sweep ---- */

/* semctl's fourth argument, which the C library leaves to its caller */
union sem_arg {
	int val;
	struct semid_ds *buf;
	unsigned short *array;
	struct seminfo *info;
};

static int sweep(const char *when, bool all)
{
	struct shm_info shms;
	struct shmid_ds shm;
	struct seminfo sems;
	struct semid_ds sem;
	struct msginfo msgs;
	struct msqid_ds msg;
	union sem_arg arg;
	int most, i, id, segments = 0, held = 0, sets = 0, queues = 0, stayed = 0, groups = 0;

	/* Each kind by its place in the kernel's table, up to the last in use:
	 * the id of what is there, then that id removed. One made meanwhile is
	 * the next sweep's. A kernel with no System V IPC has none (ENOSYS). */
	most = all ? shmctl(0, SHM_INFO, (struct shmid_ds *)&shms) : -1;
	for (i = 0; i <= most; i++) {
		if ((id = shmctl(i, SHM_STAT, &shm)) < 0) continue;
		if (shmctl(id, IPC_RMID, NULL) != 0) {
			stayed++;
			continue;
		}
		segments++;
		if (shm.shm_nattch > 0) {
			held++;
			fprintf(stderr, "zyapp: sweep%s%s: the segment with key 0x%lx is still attached by %lu (made by "
			        "process %ld, last used by %ld); taken from its key, theirs until they let go\n",
			        when ? " " : "", when ? when : "", (unsigned long)shm.shm_perm.__key,
			        (unsigned long)shm.shm_nattch, (long)shm.shm_cpid, (long)shm.shm_lpid);
		}
	}
	arg.info = &sems;
	most = all ? semctl(0, 0, SEM_INFO, arg) : -1;
	arg.buf = &sem;
	for (i = 0; i <= most; i++) {
		if ((id = semctl(i, 0, SEM_STAT, arg)) < 0) continue;
		if (semctl(id, 0, IPC_RMID) == 0) sets++;
		else stayed++;
	}
	most = all ? msgctl(0, MSG_INFO, (struct msqid_ds *)&msgs) : -1;
	for (i = 0; i <= most; i++) {
		if ((id = msgctl(i, MSG_STAT, &msg)) < 0) continue;
		if (msgctl(id, IPC_RMID, NULL) == 0) queues++;
		else stayed++;
	}
	/* And the groups of processes apps had (above) */
	stayed += tasks_sweep(when, &groups);
	fprintf(stderr, "zyapp: sweep%s%s: %d shared memory segments (%d still attached), %d semaphore sets and %d "
	        "message queues removed, %d groups of an app's processes%s\n", when ? " " : "", when ? when : "",
	        segments, held, sets, queues, groups, stayed ? "; some could not be" : "");
	return stayed ? ZYAPP_FAILED : 0;
}

/* start's words after its three: each option once, all its values there */
static bool start_more(int argc, char **argv, struct start_more *more)
{
	int i;

	memset(more, 0, sizeof *more);
	for (i = 0; i < argc; i++) {
		if (strcmp(argv[i], "--picker") == 0 && !more->picker) {
			more->picker = true;
		} else if (strcmp(argv[i], "--fb") == 0 && !more->fb) {
			more->fb = true;
		} else if (strcmp(argv[i], "--env") == 0 && !more->env && i + 1 < argc) {
			more->env = argv[++i];
		} else if (strcmp(argv[i], "--card2") == 0 && !more->card2 && i + 1 < argc && argv[i + 1][0] == '/') {
			more->card2 = argv[++i];
		} else if (strcmp(argv[i], "--rumble") == 0 && !more->rumble && i + 1 < argc && argv[i + 1][0] == '/') {
			more->rumble = argv[++i];
		} else if (strcmp(argv[i], "--send") == 0 && !more->send && i + 1 < argc && argv[i + 1][0] == '/') {
			more->send = argv[++i];
		} else if (strcmp(argv[i], "--lights") == 0 && !more->lights && i + 1 < argc && argv[i + 1][0] == '/') {
			more->lights = argv[++i];
		} else if (strcmp(argv[i], "--keys") == 0 && !more->keys && i + 1 < argc && argv[i + 1][0] == '/') {
			more->keys = argv[++i];
		} else if (strcmp(argv[i], "--kernel") == 0 && !more->kernel && i + 1 < argc) {
			more->kernel = argv[++i];
		} else if (strcmp(argv[i], "--computer") == 0 && !more->computer) {
			more->computer = true;
		} else if (strcmp(argv[i], "--ca") == 0 && !more->ca && i + 1 < argc && argv[i + 1][0] == '/') {
			more->ca = argv[++i];
		} else if (strcmp(argv[i], "--eq") == 0 && !more->eq[0] && i + 3 < argc) {
			more->eq[0] = argv[i + 1];
			more->eq[1] = argv[i + 2];
			more->eq[2] = argv[i + 3];
			i += 3;
		} else if (strcmp(argv[i], "--sound") == 0 && !more->sound[0] && i + 3 < argc) {
			more->sound[0] = argv[i + 1];
			more->sound[1] = argv[i + 2];
			more->sound[2] = argv[i + 3];
			i += 3;
		} else {
			return false;
		}
	}
	/* A handheld's start or a computer's, never both; and one way to the
	 * sound */
	return !(more->kernel && more->computer) && !(more->eq[0] && more->sound[0]);
}

int main(int argc, char **argv)
{
	struct start_more more;

	if (argc >= 5 && strcmp(argv[1], "start") == 0 && start_more(argc - 5, argv + 5, &more))
		return start(argv[2], argv[3], argv[4], &more);
	if (argc == 4 && strcmp(argv[1], "extract") == 0) return extract(argv[2], argv[3]);
	if ((argc == 3 || argc == 4) && strcmp(argv[1], "log") == 0) return log_copy(argv[2], argc == 4 ? argv[3] : NULL);
	if (argc >= 2 && strcmp(argv[1], "sweep") == 0) {
		const bool groups = argc > 2 && strcmp(argv[2], "--groups") == 0;

		if (argc <= 3 + groups) return sweep(argc == 3 + groups ? argv[2 + groups] : NULL, !groups);
	}
	fprintf(stderr, "usage: zyapp start APPS_DIR ID CARD_DIR [--env FILE]\n"
	                "                   [--eq SHARE CONF HOOK | --sound SHARE CONF HOOK]\n"
	                "                   [--card2 STATE] [--rumble DIR] [--send DIR] [--picker] [--keys FILE] [--fb]\n"
	                "                   [--ca FILE] [--lights DIR]\n"
	                "                   --kernel LEVEL | --computer\n"
	                "       zyapp extract PACK DEST_DIR\n"
	                "       zyapp log FILE [MARK]\n"
	                "       zyapp sweep [--groups] [WHEN]\n");
	return ZYAPP_FAILED;
}
