/* SPDX-License-Identifier: GPL-3.0-only */
/* oneclock: a program's clocks go on after a restart, on a kernel with no
 * time namespaces (Linux 4.9): one offset for the whole program, as a time
 * namespace has.
 *
 * A program saved with CRIU sleeps until times on the kernel's clock, which
 * a restart sets back to 0: loaded then, it would stand still for as long as
 * the handheld had been on. Loaded into the program at its start
 * (LD_PRELOAD), this adds the offset in the file ZYPEROS_CLOCK names (8 bytes,
 * nanoseconds, mapped shared) to each clock read. Whoever loads a state
 * writes it first (diatom/src/procclock.h).
 *
 * And a wait on a condition is for a length of time here, begun anew when it
 * is broken off (CRIU ends each such wait with EINTR), where glibc's is
 * until a time on the kernel's clock. So the conditions are this file's own,
 * all of them or none: within one process alone, which is what a Java program
 * has. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

#define BN 1000000000LL

static const volatile int64_t zero, *off = &zero;
static int (*real_get)(clockid_t, struct timespec *);

__attribute__((constructor)) static void init(void)
{
	const char *p = getenv("ZYPEROS_CLOCK");
	void *m;
	int   fd;

	if (!real_get) *(void **)&real_get = dlsym(RTLD_NEXT, "clock_gettime");
	if (off != &zero || !p || (fd = open(p, O_RDONLY | O_CLOEXEC)) < 0) return;
	m = mmap(NULL, sizeof(int64_t), PROT_READ, MAP_SHARED, fd, 0);
	close(fd);
	if (m != MAP_FAILED) off = m;
}

/* The clocks that count from the start of the kernel */
static int ours(clockid_t c)
{
	return c == CLOCK_MONOTONIC || c == CLOCK_MONOTONIC_RAW || c == CLOCK_MONOTONIC_COARSE || c == CLOCK_BOOTTIME;
}

static void add(struct timespec *t, int64_t ns)
{
	int64_t v = t->tv_sec * BN + t->tv_nsec + ns;

	if (v < 0) v = 0;
	t->tv_sec = v / BN;
	t->tv_nsec = v % BN;
}

int clock_gettime(clockid_t c, struct timespec *t)
{
	int r;

	if (!real_get) init();
	r = real_get(c, t);
	if (!r && *off && ours(c)) add(t, *off);
	return r;
}

/* Until a time: as the length that is left. The kernel would begin a sleep
 * until a time again with the old time after a restart; one for a length
 * ends there with EINTR, as at a signal, which the caller has to expect. */
int clock_nanosleep(clockid_t c, int flags, const struct timespec *a, struct timespec *left)
{
	struct timespec t;
	int64_t n;

	if (!(flags & TIMER_ABSTIME) || !ours(c))
		return syscall(SYS_clock_nanosleep, c, flags, a, left) ? errno : 0;
	clock_gettime(c, &t);
	n = (a->tv_sec - t.tv_sec) * BN + a->tv_nsec - t.tv_nsec;
	if (n <= 0) return 0;
	t.tv_sec = n / BN;
	t.tv_nsec = n % BN;
	return syscall(SYS_clock_nanosleep, CLOCK_MONOTONIC, 0, &t, NULL) ? errno : 0;
}

int timerfd_settime(int fd, int flags, const struct itimerspec *n, struct itimerspec *o)
{
	struct itimerspec t = *n;

	if ((flags & TFD_TIMER_ABSTIME) && (t.it_value.tv_sec || t.it_value.tv_nsec)) add(&t.it_value, -*off);
	return (int)syscall(SYS_timerfd_settime, fd, flags, &t, o);
}

/* A condition: a count that each signal moves, and the clock its times are
 * on. A pthread_cond_t set to zeros, PTHREAD_COND_INITIALIZER, is one. */
typedef struct { uint32_t seq; int32_t clock; } cond;
_Static_assert(sizeof(cond) <= sizeof(pthread_cond_t), "in the place of glibc's");

int pthread_cond_init(pthread_cond_t *pc, const pthread_condattr_t *attr)
{
	cond *c = (cond *)pc;
	clockid_t clock = CLOCK_REALTIME;

	if (attr) pthread_condattr_getclock(attr, &clock);
	c->seq = 0;
	c->clock = clock;
	return 0;
}

int pthread_cond_destroy(pthread_cond_t *pc)
{
	(void)pc;
	return 0;
}

static int wake(pthread_cond_t *pc, int n)
{
	cond *c = (cond *)pc;

	__atomic_fetch_add(&c->seq, 1, __ATOMIC_SEQ_CST);
	syscall(SYS_futex, &c->seq, FUTEX_WAKE_PRIVATE, n, NULL, NULL, 0);
	return 0;
}
int pthread_cond_signal(pthread_cond_t *c) { return wake(c, 1); }
int pthread_cond_broadcast(pthread_cond_t *c) { return wake(c, INT32_MAX); }

static int waits(pthread_cond_t *pc, pthread_mutex_t *m, clockid_t clock, const struct timespec *until)
{
	cond    *c = (cond *)pc;
	uint32_t seq = __atomic_load_n(&c->seq, __ATOMIC_SEQ_CST);
	int      r = 0;

	if (until && (until->tv_nsec < 0 || until->tv_nsec >= BN)) return EINVAL;
	pthread_mutex_unlock(m);
	while (__atomic_load_n(&c->seq, __ATOMIC_SEQ_CST) == seq) {
		struct timespec t;

		if (until) {
			int64_t left;

			clock_gettime(clock, &t);
			/* A time so far off that it means never, kept in range */
			left = until->tv_sec - t.tv_sec > BN ? BN * BN
			       : (until->tv_sec - t.tv_sec) * BN + until->tv_nsec - t.tv_nsec;
			if (left <= 0) { r = ETIMEDOUT; break; }
			t.tv_sec = left / BN;
			t.tv_nsec = left % BN;
		}
		syscall(SYS_futex, &c->seq, FUTEX_WAIT_PRIVATE, seq, until ? &t : NULL, NULL, 0);
	}
	pthread_mutex_lock(m);
	return r;
}
int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) { return waits(c, m, CLOCK_REALTIME, NULL); }
int pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *t)
{
	return waits(c, m, ((cond *)c)->clock, t);
}
int pthread_cond_clockwait(pthread_cond_t *c, pthread_mutex_t *m, clockid_t clock, const struct timespec *t)
{
	return waits(c, m, clock, t);
}
