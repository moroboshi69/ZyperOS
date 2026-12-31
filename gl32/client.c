/* The 32-bit side: libGLESv2's functions, each one a record in the ring.
 * One thread draws; a port that draws from two is not served yet. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#define GL32_API __attribute__((visibility("default")))
#include "gl32_api.h"
#include "proto.h"
#include "futex.h"
#include "client.h"

extern char **environ;

static struct gl32_shared *S;
static unsigned char *g_ring, *g_resp;
static uint32_t g_ring_bytes, g_head, g_size, g_asked;
static int      g_wait, g_dead = -1;
pid_t gl32_server;               /* for the test, which ends it to see what the port then does */
static uint64_t g_calls, g_waits;
static GLenum   g_error;            /* an error found on this side, for the next glGetError */
static uint32_t gl32_unpack = 4, gl32_pack = 4;

void gl32_fail(GLenum error) { if (!g_error) g_error = error; }

/* The server is gone: nothing can be drawn any more. The port's log says
 * so, and the port ends, as it would without a display. */
static void server_look(void)
{
	struct pollfd pf = { g_dead, POLLIN, 0 };

	if (poll(&pf, 1, 0) <= 0 || !(pf.revents & (POLLHUP | POLLERR))) return;
	fprintf(stderr, "gl32: the drawing server ended; this port cannot draw any more and ends\n");
	_exit(70);
}

static void room_wait(uint32_t n)
{
	for (;;) {
		uint32_t tail = atomic_load_explicit(&S->tail, memory_order_acquire);

		if (g_ring_bytes - (g_head - tail) >= n) return;
		atomic_store(&S->client_room, 1);
		if (atomic_load(&S->tail) != tail) continue;
		gl32_wait(&S->tail, tail, GL32_LOOK_MS);
		server_look();
	}
}

static void publish(void)
{
	/* The store and the load after it in this order, on every CPU: the
	 * server sets its flag and then reads head, so one of the two sees the other */
	atomic_store(&S->head, g_head);
	if (atomic_load(&S->server_sleeps)) gl32_wake(&S->head);
}

uint32_t *gl32_begin(unsigned op, uint64_t bytes, int wait)
{
	uint32_t size, pos;
	struct gl32_rec *r;

	if (!S) return NULL;
	/* A record may fill the whole ring: where it does not fit before the
	 * ring's end, a pad goes there and the record starts at 0, and each of
	 * the two waits for its own room. Larger than the ring: as if the driver
	 * had no memory for it. */
	if (bytes > g_ring_bytes - sizeof *r - 8) {
		gl32_fail(0x0505);
		return NULL;
	}
	size = GL32_PAD8(sizeof *r + (uint32_t)bytes);
	pos = g_head & (g_ring_bytes - 1);
	if (pos + size > g_ring_bytes) {
		uint32_t pad = g_ring_bytes - pos;

		room_wait(pad);
		r = (struct gl32_rec *)(g_ring + pos);
		r->size = pad;
		r->op = GL32_OP_PAD;
		r->flags = 0;
		g_head += pad;
		publish();
		pos = 0;
	}
	room_wait(size);
	r = (struct gl32_rec *)(g_ring + pos);
	r->size = size;
	r->op = (uint16_t)op;
	r->flags = wait ? GL32_WAIT : 0;
	g_size = size;
	g_wait = wait;
	g_calls++;
	return (uint32_t *)(r + 1);
}

/* The record goes; for a waiting call, its answer */
const unsigned char *gl32_end(void)
{
	int spin = GL32_SPIN;

	g_head += g_size;
	publish();
	if (!g_wait) return NULL;
	g_waits++;
	g_asked++;
	for (;;) {
		uint32_t seen = atomic_load_explicit(&S->answered, memory_order_acquire);

		if (seen == g_asked) return g_resp;
		if (spin-- > 0) continue;
		atomic_store(&S->client_sleeps, 1);
		if (atomic_load(&S->answered) == seen) gl32_wait(&S->answered, seen, GL32_LOOK_MS);
		atomic_store(&S->client_sleeps, 0);
		server_look();
	}
}

/* What comes back must fit the answer memory, or the call is not sent: the
 * server would not make it, and nothing here may be copied for it */
static bool gl32_out_ok(int64_t bytes)
{
	if (bytes >= 0 && S && bytes <= (int64_t)S->resp_bytes / 2) return true;
	gl32_fail(0x0501);
	return false;
}

unsigned char *gl32_put(unsigned char *p, const void *data, uint32_t n)
{
	uint32_t len = data ? n : GL32_NIL;

	memcpy(p, &len, 4);
	if (data && n) memcpy(p + 4, data, n);
	return p + 4 + GL32_PAD4(data ? n : 0);
}

static inline uint32_t gl32_word(const unsigned char *a) { uint32_t u; memcpy(&u, a, 4); return u; }

static void report(void)
{
	if (S) fprintf(stderr, "gl32: %llu calls, %llu of them waited for an answer\n",
	               (unsigned long long)g_calls, (unsigned long long)g_waits);
}

/* `fd` under a number above the three the server finds; the old number is
 * closed, or this program would keep the server's end of a pipe open and
 * never see the server end */
static int gl32_up(int fd)
{
	int up = fcntl(fd, F_DUPFD_CLOEXEC, GL32_FD_DEAD + 1);

	close(fd);
	return up;
}

/* The memory, and the server started on it. 0, or -1 with a line in the log. */
int gl32_connect(void)
{
	const char *path = getenv("GL32_SERVER"), *mb = getenv("GL32_RING_MB");
	uint32_t ring = (mb && atoi(mb) > 0 ? (uint32_t)atoi(mb) : GL32_RING_MB) << 20, resp = GL32_RESP_MB << 20;
	posix_spawn_file_actions_t fa;
	char *argv[2];
	int   mem, alive[2], dead[2], err;
	pid_t pid;
	void *map;

	if (S) return 0;
	if (!path || !path[0]) path = "/usr/libexec/gl32-server";
	if (ring & (ring - 1)) ring = GL32_RING_MB << 20;
	mem = memfd_create("gl32", MFD_CLOEXEC);
	if (mem < 0 || ftruncate(mem, (off_t)GL32_HEAD + ring + resp) != 0 || pipe2(alive, O_CLOEXEC) != 0 ||
	    pipe2(dead, O_CLOEXEC) != 0) {
		fprintf(stderr, "gl32: no shared memory: %s\n", strerror(errno));
		return -1;
	}
	map = mmap(NULL, (size_t)GL32_HEAD + ring + resp, PROT_READ | PROT_WRITE, MAP_SHARED, mem, 0);
	if (map == MAP_FAILED) {
		fprintf(stderr, "gl32: the shared memory cannot be mapped: %s\n", strerror(errno));
		return -1;
	}
	S = map;
	S->magic = GL32_MAGIC;
	S->version = GL32_VERSION;
	S->ring_bytes = ring;
	S->resp_bytes = resp;
	g_ring = (unsigned char *)map + GL32_HEAD;
	g_resp = g_ring + ring;
	g_ring_bytes = ring;
	/* Out of the way of the three numbers the server finds them under: a
	 * port with many open files can have one of these there already, and the
	 * first copy would then go over the second's source */
	mem = gl32_up(mem);
	alive[0] = gl32_up(alive[0]);
	dead[1] = gl32_up(dead[1]);
	if (mem < 0 || alive[0] < 0 || dead[1] < 0) {
		fprintf(stderr, "gl32: no free file numbers for the drawing server: %s\n", strerror(errno));
		munmap(map, (size_t)GL32_HEAD + ring + resp);
		S = NULL;
		return -1;
	}
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_adddup2(&fa, mem, GL32_FD_MEM);
	posix_spawn_file_actions_adddup2(&fa, alive[0], GL32_FD_ALIVE);
	posix_spawn_file_actions_adddup2(&fa, dead[1], GL32_FD_DEAD);
	argv[0] = (char *)path;
	argv[1] = NULL;
	err = posix_spawn(&pid, path, &fa, NULL, argv, environ);
	posix_spawn_file_actions_destroy(&fa);
	close(mem);
	close(alive[0]);
	close(dead[1]);
	if (err) {
		fprintf(stderr, "gl32: %s did not start: %s\n", path, strerror(err));
		munmap(map, (size_t)GL32_HEAD + ring + resp);
		S = NULL;
		return -1;
	}
	gl32_server = pid;
	/* alive[1] stays open for as long as this program lives, however it ends */
	g_dead = dead[0];
	atexit(report);
	return 0;
}

#include "client_hand.inc"
#include "gen_client.inc"
#include "client_own.inc"
#include "egl.inc"
