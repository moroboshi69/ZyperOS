/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
#ifndef ZYPEROS_CRASHCODE_H
#define ZYPEROS_CRASHCODE_H

/* Was the code still the card's when a program crashed?
 *
 * A handheld whose memory changes by itself crashes as a program with a
 * mistake does, only each time somewhere else. Two Smart Pro S units stopped
 * on an instruction their library does not have (Board #219, 2026-12-22): the
 * file was right, its copy in memory was not. Nothing said so, and it took
 * the libraries of a release beside the logs to see it.
 *
 * So a crash keeps the page of code it stopped in and the page it came from,
 * as they are in memory: crashcode_take, in the launcher's handler
 * (src/crashrec.c) and in Diatom's (diatom/src/main.c). It only copies, with
 * open, read, pread and write, all a signal handler may do, and reads the
 * code through /proc/self/mem, which answers with an error where a pointer
 * would fault. No comparison there and no wait: the program ends as before.
 * Only a page that is in memory is copied: another would be read from the
 * card first, which may be gone. And only code, a file's page that can be run
 * and not written: a game's memory, the heap and the stacks are never kept.
 *
 * The comparison is a process of its own (CRASHCODE_ARG, src/crashcode.c),
 * once the crashed one is gone. It reads the same page from the card past the
 * kernel's own copy, since that copy is the very memory in question, and says
 * in the log whether they are the same.
 *
 * One file for both programs, so under Diatom's license too. */

#include <stdint.h>

/* The launcher's page beside its record (CRASHREC_PATH with this at its
 * end), and Diatom's own; /run, so gone with a restart */
#define CRASHCODE_END ".code"
#define CRASHCODE_DIATOM "/run/zyperos-diatom-crash.code"
/* Another place for Diatom's, for a check on a computer */
#define CRASHCODE_ENV "ZYPEROS_DIATOM_CRASHCODE"

#define CRASHCODE_PAGE 4096
#define CRASHCODE_MAGIC 0x31306363u /* "cc01" */

typedef struct {
	uint64_t at;                  /* the address: where it stopped, or came from */
	uint64_t offset;              /* the page's place in its file */
	uint64_t inode;               /* its file's, so another put in its place is not compared */
	uint32_t dev_major, dev_minor;
	uint32_t in_page;             /* the address's place in the page */
	uint32_t got;                 /* bytes read of the page, 0 for none */
	char     path[232];           /* its file, "" when it is in none */
	uint8_t  mem[CRASHCODE_PAGE];
} crashcode_part;

typedef struct {
	uint32_t       magic, parts;
	crashcode_part part[2];       /* where it stopped, and where that was called from */
	uint32_t       end;           /* CRASHCODE_MAGIC again: written whole */
} crashcode_raw;

#ifdef __linux__
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <unistd.h>

static inline uint64_t crashcode_hex(const char **p)
{
	uint64_t v = 0;

	for (;; (*p)++) {
		char c = **p;

		if (c >= '0' && c <= '9') v = v << 4 | (uint64_t)(c - '0');
		else if (c >= 'a' && c <= 'f') v = v << 4 | (uint64_t)(c - 'a' + 10);
		else return v;
	}
}

/* One line of /proc/self/maps: `START-END PERM OFFSET MAJOR:MINOR INODE   PATH` */
static inline void crashcode_line(crashcode_raw *r, const char *l)
{
	uint64_t from = crashcode_hex(&l), to, off, page, inode = 0;
	uint32_t maj, min, i;
	char x, w;

	if (*l++ != '-') return;
	to = crashcode_hex(&l);
	if (*l++ != ' ' || !l[0] || !l[1] || !l[2] || !l[3]) return;
	w = l[1];
	x = l[2];
	l += 5;
	off = crashcode_hex(&l);
	if (*l++ != ' ') return;
	maj = (uint32_t)crashcode_hex(&l);
	if (*l++ != ':') return;
	min = (uint32_t)crashcode_hex(&l);
	if (*l++ != ' ') return;
	while (*l >= '0' && *l <= '9') inode = inode * 10 + (uint64_t)(*l++ - '0');
	while (*l && *l != '/' && *l != '[') l++;
	if (x != 'x' || w == 'w' || *l != '/' || !inode) return;   /* code, and a file's */
	/* A translated game's code can be a file's too, one with no name */
	if (!strncmp(l, "/memfd:", 7) || !strncmp(l, "/dev/", 5) || strstr(l, " (deleted)")) return;
	for (i = 0; i < r->parts; i++) {
		crashcode_part *p = &r->part[i];
		size_t n = 0;

		if (p->at < from || p->at >= to || p->path[0]) continue;
		page = p->at & ~(uint64_t)(CRASHCODE_PAGE - 1);
		if (page < from) continue;
		p->inode = inode;
		p->offset = page - from + off;
		p->dev_major = maj;
		p->dev_minor = min;
		while (l[n] && l[n] != '\n' && n + 1 < sizeof p->path) { p->path[n] = l[n]; n++; }
		if (l[n] && l[n] != '\n') n = 0;       /* too long to be found again */
		p->path[n] = '\0';
	}
}

/* From a signal handler: the code around the crash `uc` tells, into `path`.
 * Nothing said and nothing kept when it cannot be. */
static inline void crashcode_take(const char *path, const void *uc)
{
	static crashcode_raw r;
	static char line[512];
	const ucontext_t *u = uc;
	const char *b = (const char *)&r;
	char chunk[1024];
	size_t len = 0, at = 0;
	ssize_t got, i;
	uint64_t pc, from;
	unsigned char in = 0;
	int fd;

	if (!path || !path[0] || !u) return;
#if defined(__aarch64__)
	pc = u->uc_mcontext.pc;
	from = u->uc_mcontext.regs[30];
#elif defined(__arm__)
	pc = u->uc_mcontext.arm_pc;
	from = u->uc_mcontext.arm_lr & ~1u;
#elif defined(__x86_64__)
	/* No register has the caller there; the computer's checks only */
	pc = (uint64_t)u->uc_mcontext.gregs[16 /* REG_RIP */];
	from = 0;
#else
	return;
#endif
	r.magic = r.end = CRASHCODE_MAGIC;
	r.part[0].at = pc;
	/* Before the place it returns to: the call itself */
	r.part[1].at = from >= 4 ? from - 4 : 0;
	r.parts = 2;
	if (!r.part[1].at || r.part[1].at / CRASHCODE_PAGE == pc / CRASHCODE_PAGE) r.parts = 1;
	if ((fd = open("/proc/self/maps", O_RDONLY | O_CLOEXEC)) < 0) return;
	while ((got = read(fd, chunk, sizeof chunk)) > 0)
		for (i = 0; i < got; i++) {
			if (chunk[i] != '\n') {
				if (len + 1 < sizeof line) line[len++] = chunk[i];
				continue;
			}
			line[len] = '\0';
			crashcode_line(&r, line);
			len = 0;
		}
	close(fd);
	if ((fd = open("/proc/self/mem", O_RDONLY | O_CLOEXEC)) >= 0) {
		for (i = 0; i < (ssize_t)r.parts; i++) {
			crashcode_part *p = &r.part[i];

			p->in_page = (uint32_t)(p->at & (CRASHCODE_PAGE - 1));
			if (!p->path[0]) continue;
			if (mincore((void *)(uintptr_t)(p->at - p->in_page), CRASHCODE_PAGE, &in) != 0 || !(in & 1))
				continue;
			got = pread(fd, p->mem, sizeof p->mem, (off_t)(p->at - p->in_page));
			p->got = got > 0 ? (uint32_t)got : 0;
		}
		close(fd);
	}
	if ((fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600)) < 0) return;
	while (at < sizeof r && (got = write(fd, b + at, sizeof r - at)) > 0) at += (size_t)got;
	close(fd);
}
#else
static inline void crashcode_take(const char *path, const void *uc)
{
	(void)path;
	(void)uc;
}
#endif

/* ---- the launcher's half: src/crashcode.c ------------------------------- */

/* This binary's own mode: `zyperos.elf --crash-code RAW [RECORD]`. Says in
 * the log what the comparison of RAW found and removes it; with RECORD, the
 * launcher's crash record, adds it there and hands that to crashlog. */
#define CRASHCODE_ARG "--crash-code"
int crashcode_main(int argc, char *argv[]);

/* Start that mode beside this process, when there is a RAW to compare: 0 and
 * the record left where it is without one. RAW and the record are renamed
 * first, so their names are free for the next crash. */
int crashcode_start(const char *raw, const char *record);

/* The verdict on one page, a line of text without its end: `a` and `b` are
 * the page read from the card twice, `na` and `nb` their lengths or -1 when
 * it could not be read (`why` says why). For the check as well. */
void crashcode_verdict(char *out, unsigned size, const crashcode_part *p, const char *what, const uint8_t *a, int na,
                       const uint8_t *b, int nb, const char *why);

#endif
