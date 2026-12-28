/* The two sides' waits: a futex on a word of the shared memory */
#ifndef GL32_FUTEX_H
#define GL32_FUTEX_H

#include <linux/futex.h>
#include <stdatomic.h>
#include <stdint.h>
#include <sys/syscall.h>
#include <unistd.h>

/* The kernel's own layout for this call, also in a 32-bit program */
struct gl32_time { long sec, nsec; };

static inline void gl32_wait(_Atomic uint32_t *word, uint32_t seen, int ms)
{
	struct gl32_time t = { ms / 1000, (ms % 1000) * 1000000L };

	syscall(SYS_futex, (uint32_t *)word, FUTEX_WAIT, seen, &t, NULL, 0);
}

static inline void gl32_wake(_Atomic uint32_t *word)
{
	syscall(SYS_futex, (uint32_t *)word, FUTEX_WAKE, 1, NULL, NULL, 0);
}

/* A short look before a sleep: an answer mostly comes within microseconds,
 * and a sleep costs two system calls */
#define GL32_SPIN 2000

#endif
