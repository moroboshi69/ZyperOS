/* SPDX-License-Identifier: GPL-3.0-only */
/* See crashcode.h. The comparison of a crash's code with the card's.
 *
 * Read from the card and not from memory: a file on the games' or the boot
 * partition with O_DIRECT. The system's partition is a squashfs, which has no
 * such read, and a second mount of it is the first one's, its copies in
 * memory with it. So its partition is mounted a second time through a loop
 * device that reads the card directly, in a mount namespace of this process's
 * own, and goes with it: never in the launcher's, and without the other
 * partitions, so a games card the launcher lets go is not held here. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "crashcode.h"
#include "crashrec.h"
#include "spawn.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/loop.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#endif

#define COMPARE_S 10   /* a card that does not answer: the report goes without */

#ifdef CRASHCODE_CHECK
/* tools/crashcode-check.c: its own crashlog, and a card that is slow */
extern const char *crashcode_check_crashlog;
extern int         crashcode_check_slow_ms;
#undef CRASHLOG
#define CRASHLOG crashcode_check_crashlog
#undef COMPARE_S
#define COMPARE_S 2
#define CARD_SLOW() usleep((useconds_t)crashcode_check_slow_ms * 1000)
#else
#define CARD_SLOW() ((void)0)
#endif

/* The file's name, for the log: a program's or a library's. Any other is not
 * named, as it could be a player's own */
static const char *code_name(const char *path)
{
	const char *base = strrchr(path, '/');
	const char *so;

	base = base ? base + 1 : path;
	so = strstr(base, ".so");
	if (so && (!so[3] || so[3] == '.')) return base;
	if (!strcmp(base, "zyperos.elf") || !strcmp(base, "diatom")) return base;
	if (!strncmp(path, "/usr/", 5) || !strncmp(path, "/lib", 4) || !strncmp(path, "/bin/", 5)) return base;
	return "another file";
}

static bool same(const uint8_t *a, const uint8_t *b, unsigned n) { return memcmp(a, b, n) == 0; }

void crashcode_verdict(char *out, unsigned size, const crashcode_part *p, const char *what, const uint8_t *a, int na,
                       const uint8_t *b, int nb, const char *why)
{
	char where[320];
	unsigned i, n = 0, bits = 0, first = 0;

	if (!p->path[0]) {
		snprintf(out, size, "crash: code: %s 0x%llx, in no program's file", what, (unsigned long long)p->at);
		return;
	}
	snprintf(where, sizeof where, "%s %s +0x%llx", what, code_name(p->path),
	         (unsigned long long)(p->offset + p->in_page));
	if (!p->got || na <= 0 || nb <= 0) {
		snprintf(out, size, "crash: code: %s: not compared with the card (%s)", where,
		         !p->got ? "not in memory" : why && *why ? why : "not read");
		return;
	}
	if (na != nb || !same(a, b, (unsigned)na)) {
		snprintf(out, size, "crash: code: %s: the card gave two different answers for it", where);
		return;
	}
	/* The end of a file's last page is the kernel's zeros, on no card */
	if ((unsigned)na > p->got) na = (int)p->got;
	for (i = 0; i < (unsigned)na; i++)
		if (p->mem[i] != a[i]) {
			if (!n++) first = i;
			bits += (unsigned)__builtin_popcount((unsigned)(p->mem[i] ^ a[i]));
		}
	if (!n) {
		snprintf(out, size, "crash: code: %s: the same in memory as on the card (%d bytes)", where, na);
		return;
	}
	snprintf(out, size,
	         "crash: code: %s: NOT THE CARD'S: %u of %d bytes in memory differ, %u bits; the first at +0x%llx, "
	         "memory %02x, card %02x",
	         where, n, na, bits, (unsigned long long)(p->offset + first), p->mem[first], a[first]);
}

#ifdef __linux__
/* The page at `off` of `path`, past the kernel's copies: its length, or -1 */
static int read_direct(const char *path, uint64_t off, uint8_t *page)
{
	int fd = open(path, O_RDONLY | O_DIRECT | O_CLOEXEC | O_NOFOLLOW), n;

	if (fd < 0) return -1;
	n = (int)pread(fd, page, CRASHCODE_PAGE, (off_t)off);
	close(fd);
	return n;
}

/* /dev's name of a block device, by its numbers */
static bool dev_name(unsigned maj, unsigned min, char *out, size_t size)
{
	char path[64], line[128];
	FILE *f;
	bool got = false;

	snprintf(path, sizeof path, "/sys/dev/block/%u:%u/uevent", maj, min);
	if (!(f = fopen(path, "r"))) return false;
	while (fgets(line, sizeof line, f))
		if (!strncmp(line, "DEVNAME=", 8)) {
			line[strcspn(line, "\n")] = '\0';
			snprintf(out, size, "/dev/%s", line + 8);
			got = true;
		}
	fclose(f);
	return got;
}

/* Where the file system of these numbers is mounted whole: "" for the root */
static bool mounted_at(unsigned maj, unsigned min, const char *path, char *out, size_t size)
{
	char line[1024], at[512], root[256];
	unsigned a, b;
	bool got = false;
	FILE *f = fopen("/proc/self/mountinfo", "r");

	if (!f) return false;
	while (fgets(line, sizeof line, f)) {
		size_t n;

		if (sscanf(line, "%*d %*d %u:%u %255s %511s", &a, &b, root, at) != 4 || a != maj || b != min ||
		    strcmp(root, "/"))
			continue;
		n = strcmp(at, "/") ? strlen(at) : 0;
		if (strncmp(path, at, n) || path[n] != '/') continue;
		snprintf(out, size, "%.*s", (int)n, at);
		got = true;
	}
	fclose(f);
	return got;
}

/* A view of the mounts of this process's own, once, with the other partitions
 * let go in it but for those that `keep` is under */
static bool own_view(unsigned maj, unsigned min, const char *keep)
{
	static int view;
	char line[1024], at[16][256];
	unsigned a, b, n = 0;
	FILE *f;

	if (!view) view = unshare(CLONE_NEWNS) == 0 && mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) == 0 ? 1 : -1;
	if (view < 0) return false;
	if (!(f = fopen("/proc/self/mountinfo", "r"))) return true;
	while (n < 16 && fgets(line, sizeof line, f)) {
		size_t len;

		if (sscanf(line, "%*d %*d %u:%u %*s %255s", &a, &b, at[n]) != 3 || !a || (a == maj && b == min)) continue;
		len = strlen(at[n]);
		if (!strcmp(at[n], "/") || (!strncmp(keep, at[n], len) && (keep[len] == '/' || !keep[len]))) continue;
		n++;
	}
	fclose(f);
	while (n--) umount2(at[n], MNT_DETACH | UMOUNT_NOFOLLOW);
	return true;
}

/* The same page through a mount of its own on `dir`, for a squashfs */
static int read_second_mount(const crashcode_part *p, uint8_t *page, const char *dir, const char **why)
{
	char dev[160], at[512], loop[32], file[800];
	struct loop_info64 li;
	int ctl = -1, back = -1, lo = -1, n = -1, k;

	*why = "its partition was not found";
	if (!dev_name(p->dev_major, p->dev_minor, dev, sizeof dev) ||
	    !mounted_at(p->dev_major, p->dev_minor, p->path, at, sizeof at))
		return -1;
	*why = "no mounts of its own to read it by";
	if (!own_view(p->dev_major, p->dev_minor, at)) return -1;
	*why = "no loop device that reads the card directly";
	if ((back = open(dev, O_RDONLY | O_DIRECT | O_CLOEXEC)) < 0 ||
	    (ctl = open("/dev/loop-control", O_RDWR | O_CLOEXEC)) < 0)
		goto out;
	/* Another program can take the free one first */
	for (k = 0; k < 5; k++) {
		int free_one = ioctl(ctl, LOOP_CTL_GET_FREE);

		if (free_one < 0) goto out;
		snprintf(loop, sizeof loop, "/dev/loop%d", free_one);
		if ((lo = open(loop, O_RDONLY | O_CLOEXEC)) < 0) goto out;
		if (ioctl(lo, LOOP_SET_FD, back) == 0) break;
		close(lo);
		lo = -1;
		if (errno != EBUSY) goto out;
	}
	if (lo < 0) goto out;
	memset(&li, 0, sizeof li);
	li.lo_flags = LO_FLAGS_READ_ONLY | LO_FLAGS_AUTOCLEAR;
	if (ioctl(lo, LOOP_SET_STATUS64, &li) != 0 || ioctl(lo, LOOP_SET_DIRECT_IO, 1UL) != 0) {
		ioctl(lo, LOOP_CLR_FD, 0);
		goto out;
	}
	*why = "its partition was not mounted again";
	if (!dir[0]) goto out;
	if (mount(loop, dir, "squashfs", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL) == 0) {
		int fd;

		*why = "not read";
		snprintf(file, sizeof file, "%s%s", dir, p->path + strlen(at));
		if ((fd = open(file, O_RDONLY | O_CLOEXEC | O_NOFOLLOW)) >= 0) {
			n = (int)pread(fd, page, CRASHCODE_PAGE, (off_t)p->offset);
			close(fd);
		}
		umount2(dir, MNT_DETACH);
	}
out:
	if (lo >= 0) close(lo);
	if (ctl >= 0) close(ctl);
	if (back >= 0) close(back);
	return n;
}

#define SQUASHFS_NUMBER 0x73717368

static bool on_squashfs(const crashcode_part *p)
{
	struct statfs fs;

	return statfs(p->path, &fs) == 0 && (unsigned long)fs.f_type == SQUASHFS_NUMBER;
}

static int read_card(const crashcode_part *p, uint8_t *page, const char *dir, const char **why)
{
	struct stat st;

	*why = "its file is gone";
	if (stat(p->path, &st) != 0 || !S_ISREG(st.st_mode)) return -1;
	/* An exFAT or FAT file has its number from the kernel, a new one each time
	 * it comes back to memory: another number is not surely another file */
	*why = "not surely the same file";
	if ((uint64_t)st.st_ino != p->inode || major(st.st_dev) != p->dev_major || minor(st.st_dev) != p->dev_minor)
		return -1;
	*why = "no read past the memory on its partition";
	if (on_squashfs(p)) return read_second_mount(p, page, dir, why);
	return read_direct(p->path, p->offset, page);
}

static void compare(const crashcode_raw *r, const char *dir, int to)
{
	static uint8_t a[CRASHCODE_PAGE] __attribute__((aligned(CRASHCODE_PAGE)));
	static uint8_t b[CRASHCODE_PAGE] __attribute__((aligned(CRASHCODE_PAGE)));
	char line[2][640];
	bool second[2] = { false, false };
	uint32_t i, k;

	CARD_SLOW();
	for (i = 0; i < r->parts; i++) second[i] = r->part[i].path[0] && on_squashfs(&r->part[i]);
	/* The system's partition last: after it the others are let go */
	for (k = 0; k < 2 * r->parts; k++) {
		const crashcode_part *p = &r->part[i = k % r->parts];
		const char *why = "";
		int na = -1, nb = -1;

		if (second[i] != (k >= r->parts)) continue;
		if (p->path[0] && p->got) {
			na = read_card(p, a, dir, &why);
			if (na > 0) nb = read_card(p, b, dir, &why);
		}
		crashcode_verdict(line[i], sizeof line[i] - 1, p, i ? "called from" : "it stopped at", a, na, b, nb, why);
		strcat(line[i], "\n");
	}
	for (i = 0; i < r->parts; i++)
		if (write(to, line[i], strlen(line[i])) < 0) return;
}
#endif

static bool read_raw(const char *path, crashcode_raw *r)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	size_t at = 0;
	ssize_t got = 0;
	uint32_t i;

	if (fd < 0) return false;
	while (at < sizeof *r && (got = read(fd, (char *)r + at, sizeof *r - at)) > 0) at += (size_t)got;
	close(fd);
	if (at != sizeof *r || r->magic != CRASHCODE_MAGIC || r->end != CRASHCODE_MAGIC || r->parts > 2) return false;
	for (i = 0; i < r->parts; i++) {
		r->part[i].path[sizeof r->part[i].path - 1] = '\0';
		if (r->part[i].got > CRASHCODE_PAGE || r->part[i].in_page >= CRASHCODE_PAGE) return false;
	}
	return true;
}

int crashcode_main(int argc, char *argv[])
{
	static crashcode_raw r;
	const char *raw = argc > 2 ? argv[2] : NULL, *record = argc > 3 ? argv[3] : NULL;
	bool ok;

	if (!raw) return 2;
	ok = read_raw(raw, &r);
	unlink(raw);
	if (ok) {
#ifdef __linux__
		char text[1400], dir[] = "/tmp/crashcode.XXXXXX";
		size_t len = 0;
		int p[2], waited, st;
		pid_t kid;

		if (nice(10) < 0) { }
		/* Made here: a child that is ended leaves nothing behind */
		if (!mkdtemp(dir)) dir[0] = '\0';
		/* The card is read in a child: one that never answers holds up
		 * neither the report nor this process */
		if (pipe2(p, O_CLOEXEC) == 0 && (kid = fork()) >= 0) {
			if (kid == 0) {
				compare(&r, dir, p[1]);
				_exit(0);
			}
			close(p[1]);
			for (waited = 0; waitpid(kid, &st, WNOHANG) == 0; waited++) {
				if (waited == COMPARE_S * 20) {
					kill(kid, SIGKILL);
					break;
				}
				usleep(50 * 1000);
			}
			if (waited < COMPARE_S * 20) {
				ssize_t got;

				while (len + 1 < sizeof text && (got = read(p[0], text + len, sizeof text - 1 - len)) > 0)
					len += (size_t)got;
			} else {
				len = (size_t)snprintf(text, sizeof text, "crash: code: the card did not answer in %d s\n",
				                       COMPARE_S);
			}
			close(p[0]);
			text[len] = '\0';
			fputs(text, stderr);
			/* Never a new one: a record that is gone is somebody's already */
			if (record) {
				int fd = open(record, O_WRONLY | O_APPEND | O_CLOEXEC | O_NOFOLLOW);

				if (fd >= 0) {
					if (write(fd, text, len) < 0) { /* the log has it */ }
					close(fd);
				}
			}
		}
		if (dir[0]) rmdir(dir);
#endif
	}
	if (record && access(CRASHLOG, X_OK) == 0) {
		execl(CRASHLOG, CRASHLOG, "--launcher", record, (char *)NULL);
		return 1;
	}
	return 0;
}

int crashcode_start(const char *raw, const char *record)
{
#ifdef __linux__
	static unsigned nth;
	char own[320], kept[320];
	char *argv[] = { "/proc/self/exe", CRASHCODE_ARG, own, NULL, NULL };

	/* Names of this comparison's own, before it starts: a crash meanwhile
	 * leaves its own page and record, and a launcher that starts meanwhile
	 * finds none of these */
	snprintf(own, sizeof own, "%s.%ld-%u", raw, (long)getpid(), ++nth);
	if (rename(raw, own) != 0) return 0;
	/* Only a record that crashlog takes away: where there is none it stays,
	 * its time is its name to the launcher (main.c, lastboot_crash_seen) */
	if (record && access(CRASHLOG, X_OK) == 0) {
		snprintf(kept, sizeof kept, "%s.%ld-%u", record, (long)getpid(), nth);
		if (rename(record, kept) == 0) argv[3] = kept;
	}
	if (spawn_detached(argv, NULL, "/") > 0) return 1;
	if (argv[3]) rename(kept, record);
	unlink(own);
	return 0;
#else
	(void)raw;
	(void)record;
	return 0;
#endif
}
