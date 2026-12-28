/* The 64-bit side: reads the ring and makes each call on the real driver.
 * What it reads was written by another program, so every size and length is
 * checked against the memory before it is used: a broken port can end its
 * own server, and can never make it read or write outside. That holds for
 * the server's own memory: the ring, the answers, the copies of a port's
 * vertices. What the driver does with a draw from buffer objects whose
 * offsets are wrong is the driver's own (the data is the GPU's, not this
 * program's).
 *
 * A draw from buffer objects whose offsets or indices pass a buffer's end
 * is not checked here, and OpenGL ES 2.0 does not promise that the driver
 * checks it. It may draw from other graphics memory of this same port, or
 * end this server and with it the port. Not known for the two drivers this
 * is for; a context with robust access, where the driver has it, or a size
 * kept here for each buffer, would close it. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef GL32_TEST
#include "gl32_api.h"
#include "enums.h"
#else
#include <GLES2/gl2.h>
#define GL32_CALLS_ONLY
#include "gl32_api.h"
#endif
#include "proto.h"
#include "futex.h"
#include "serve.h"

static struct gl32_shared *S;
static uint32_t g_ring_bytes, g_resp_bytes;
static uint64_t g_calls, g_waits, g_refused, g_frames;
static GLenum   g_error;        /* for a call that was not made, at the next glGetError */
static uint32_t gl32_unpack = 4, gl32_pack = 4;

/* One read of a word that the other program can change at any time */
static inline uint32_t gl32_rd(const uint32_t *p) { return *(const volatile uint32_t *)p; }
static inline void gl32_wr(unsigned char *at, uint32_t v) { memcpy(at, &v, 4); }

/* A block of bytes of a record: its place and length, or NULL when it
 * would end outside the record */
static const unsigned char *gl32_get(const unsigned char *p, const unsigned char *end, const void **data, uint32_t *n)
{
	uint32_t len;

	if (end - p < 4) return NULL;
	len = gl32_rd((const uint32_t *)(const void *)p);
	p += 4;
	if (len == GL32_NIL) { *data = NULL; *n = 0; return p; }
	if (len > (uint32_t)(end - p) || GL32_PAD4(len) > (uint32_t)(end - p)) return NULL;
	*data = p;
	*n = len;
	return p + GL32_PAD4(len);
}

/* A string of a record as this program's own, with its end: what the
 * driver then reads cannot be changed under it by the other side */
static void *gl32_own(const void *s, uint32_t n)
{
	char *c = malloc(n ? n : 1);

	if (!c) return NULL;
	if (n) memcpy(c, s, n);
	c[n ? n - 1 : 0] = '\0';
	return c;
}

#include "serve_hand.inc"
#include "gen_server.inc"

bool gl32_win_tries(bool (*try)(void))
{
	const char *asked = getenv("SDL_VIDEODRIVER");
	char was[64];

	if (try()) return true;
	if (!asked || !asked[0]) return false;
	snprintf(was, sizeof was, "%s", asked);
	unsetenv("SDL_VIDEODRIVER");
	fprintf(stderr, "gl32-server: no window with SDL_VIDEODRIVER=%s, which the port handed down; once more without it\n", was);
	return try();
}

static void fatal(const char *what)
{
	fprintf(stderr, "gl32-server: %s; it ends, and so does the port\n", what);
	exit(1);
}

static void client_look(void)
{
	struct pollfd pf = { GL32_FD_ALIVE, POLLIN, 0 };

	if (poll(&pf, 1, 0) > 0 && (pf.revents & (POLLHUP | POLLERR))) {
		fprintf(stderr, "gl32-server: the port ended. %llu calls, %llu waited, %llu not made, %llu frames\n",
		        (unsigned long long)g_calls, (unsigned long long)g_waits, (unsigned long long)g_refused,
		        (unsigned long long)g_frames);
		gl32_win_end();
		exit(0);
	}
}

/* Only the three descriptors of this job stay: a port's pad, sound or files
 * must not be held open by a second program */
static void others_close(void)
{
	DIR *d = opendir("/proc/self/fd");
	struct dirent *e;
	int  fds[1024], n = 0, i;

	if (!d) return;
	while ((e = readdir(d)) && n < 1024) {
		int fd = atoi(e->d_name);

		if (e->d_name[0] != '.' && fd > 2 && fd != dirfd(d) && fd != GL32_FD_MEM && fd != GL32_FD_ALIVE && fd != GL32_FD_DEAD)
			fds[n++] = fd;
	}
	closedir(d);
	for (i = 0; i < n; i++) close(fds[i]);
}

int gl32_serve(void)
{
	struct stat st;
	unsigned char *ring, *resp;
	uint32_t tail = 0;
	void *map;

	others_close();
	if (fstat(GL32_FD_MEM, &st) != 0 || st.st_size < (off_t)GL32_HEAD) fatal("no shared memory was handed over");
	map = mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, GL32_FD_MEM, 0);
	if (map == MAP_FAILED) fatal("the shared memory cannot be mapped");
	S = map;
	/* Read once and checked against the file's real size; never read again */
	g_ring_bytes = S->ring_bytes;
	g_resp_bytes = S->resp_bytes;
	if (S->magic != GL32_MAGIC || S->version != GL32_VERSION) fatal("the 32-bit side is of another version");
	if (g_ring_bytes < 4096 || (g_ring_bytes & (g_ring_bytes - 1)) || g_resp_bytes < 4096 ||
	    (uint64_t)GL32_HEAD + g_ring_bytes + g_resp_bytes != (uint64_t)st.st_size) fatal("the shared memory's sizes are wrong");
	ring = (unsigned char *)map + GL32_HEAD;
	resp = ring + g_ring_bytes;
	fprintf(stderr, "gl32-server: version %u, ring %u MB, answers %u MB, window: %s\n", GL32_VERSION, g_ring_bytes >> 20,
	        g_resp_bytes >> 20, gl32_win_name());

	for (;;) {
		uint32_t head = atomic_load_explicit(&S->head, memory_order_acquire), avail, pos, size, op, flags;
		const uint32_t *rec;
		int spin = GL32_SPIN, r;

		while (head == tail && spin-- > 0) head = atomic_load_explicit(&S->head, memory_order_acquire);
		if (head == tail) {
			atomic_store(&S->server_sleeps, 1);
			if (atomic_load(&S->head) == tail) {
				gl32_wait(&S->head, tail, GL32_LOOK_MS);
				client_look();
			}
			atomic_store(&S->server_sleeps, 0);
			continue;
		}
		avail = head - tail;
		pos = tail & (g_ring_bytes - 1);
		if (avail > g_ring_bytes || (avail & 7)) fatal("the ring's counters are broken");
		rec = (const uint32_t *)(const void *)(ring + pos);
		size = gl32_rd(rec);
		op = gl32_rd(rec + 1) & 0xffff;
		flags = gl32_rd(rec + 1) >> 16;
		if (size < 8 || (size & 7) || size > avail || size > g_ring_bytes - pos) fatal("a record's size is broken");
		if (op != GL32_OP_PAD) {
			g_calls++;
			if (flags & GL32_WAIT) memset(resp, 0, 64);
			r = op < GL32_CALLS && gl32_readers[op]
			    ? gl32_readers[op](rec + 2, ring + pos + size, resp, resp + g_resp_bytes) : -1;
			if (r < 0) {
				/* Not made: its bytes did not fit what it asked for */
				if (g_refused++ < 8)
					fprintf(stderr, "gl32-server: %s was not made: its record is %s\n",
					        op < GL32_CALLS ? gl32_names[op] : "an unknown call", r == -1 ? "broken" : "too short for its sizes");
				if (!g_error) g_error = 0x0501;
			}
			if (flags & GL32_WAIT) {
				g_waits++;
				/* This store and the load after it in this order, on every CPU, as in the client */
				atomic_fetch_add(&S->answered, 1);
				if (atomic_load(&S->client_sleeps)) gl32_wake(&S->answered);
			}
		}
		tail += size;
		atomic_store(&S->tail, tail);
		if (atomic_exchange(&S->client_room, 0)) gl32_wake(&S->tail);
	}
}
