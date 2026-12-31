/* See rewsave.h. */
#include "rewsave.h"

#include <pthread.h>
#include <stdio.h>
#include <unistd.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <zlib.h>

#include "diatom.h"

#define MAGIC "ZREWIND1"
/* More than any core's states come to: a length past it is a broken file's */
#define MOST  (256u << 20)

typedef struct {
	char     magic[8];
	uint32_t state, state_n;           /* the state file's sum and length */
	uint32_t raw_n, raw;               /* what is packed after this: its length and its sum */
} head;

static struct {
	pthread_t th;
	bool      busy;
	char      state[1024];
	uint8_t  *raw;
	size_t    n;
} W;

static bool name_of(const char *state, char *out, size_t n)
{
	const size_t len = strlen(state), k = strlen(".state");

	if (len <= k || strcmp(state + len - k, ".state")) return false;
	return snprintf(out, n, "%.*s.rew", (int)(len - k), state) < (int)n;
}

static uint8_t *whole(const char *path, size_t *n)
{
	FILE *f = fopen(path, "rbe");
	uint8_t *b = NULL;
	long len = -1;

	if (!f) return NULL;
	if (!fseek(f, 0, SEEK_END)) len = ftell(f);
	if (len > 0 && (unsigned long)len < MOST && !fseek(f, 0, SEEK_SET) && (b = malloc((size_t)len)) &&
	    fread(b, 1, (size_t)len, f) != (size_t)len) {
		free(b);
		b = NULL;
	}
	fclose(f);
	*n = (size_t)len;
	return b;
}

static void *run(void *arg)
{
	char path[1024];
	size_t sn = 0;
	uint8_t *st = whole(W.state, &sn), *out = NULL;
	uLongf z = compressBound((uLong)W.n);
	bool ok = false;

	if (st && name_of(W.state, path, sizeof path) && (out = malloc(sizeof(head) + z)) &&
	    compress2(out + sizeof(head), &z, W.raw, (uLong)W.n, 1) == Z_OK) {
		head h = { { 0 }, 0, (uint32_t)sn, (uint32_t)W.n, 0 };

		memcpy(h.magic, MAGIC, sizeof h.magic);
		h.state = (uint32_t)crc32(0, st, (uInt)sn);
		h.raw = (uint32_t)crc32(0, W.raw, (uInt)W.n);
		memcpy(out, &h, sizeof h);
		ok = diatom_write_atomic(path, out, sizeof h + z);
	}
	if (ok) printf("diatom: the rewind is beside the state: %s, %zu KB\n", path, (sizeof(head) + z) / 1024);
	else fprintf(stderr, "diatom: no rewind beside %s\n", W.state);
	fflush(stdout);
	free(out);
	free(st);
	free(W.raw);
	W.raw = NULL;
	return arg;
}

void rs_wait(void)
{
	if (!W.busy) return;
	pthread_join(W.th, NULL);
	W.busy = false;
}

void rs_write(const char *state, uint8_t *raw, size_t n, bool at_once)
{
	rs_wait();
	snprintf(W.state, sizeof W.state, "%s", state);
	W.raw = raw;
	W.n = n;
	if (!at_once && !pthread_create(&W.th, NULL, run, NULL)) W.busy = true;
	else run(NULL);
}

void rs_drop(const char *state)
{
	char path[1024];

	rs_wait();
	if (name_of(state, path, sizeof path) && unlink(path) && errno != ENOENT)
		fprintf(stderr, "diatom: %s stays: %s\n", path, strerror(errno));
}

uint8_t *rs_read(const char *state, size_t *n, long *age)
{
	char path[1024];
	struct stat st;
	size_t fn = 0, sn = 0;
	uint8_t *f, *s = NULL, *raw = NULL;
	uLongf got;
	head h;

	if (!name_of(state, path, sizeof path) || stat(path, &st) || !(f = whole(path, &fn))) return NULL;
	if (fn <= sizeof h) goto done;
	memcpy(&h, f, sizeof h);
	if (memcmp(h.magic, MAGIC, sizeof h.magic) || !h.raw_n || h.raw_n > MOST) goto done;
	if (!(s = whole(state, &sn)) || sn != h.state_n || crc32(0, s, (uInt)sn) != h.state) {
		printf("diatom: %s is another state's\n", path);
		goto done;
	}
	got = h.raw_n;
	if (!(raw = malloc(h.raw_n))) goto done;
	if (uncompress(raw, &got, f + sizeof h, (uLong)(fn - sizeof h)) != Z_OK || got != h.raw_n ||
	    crc32(0, raw, h.raw_n) != h.raw) {
		free(raw);
		raw = NULL;
		goto done;
	}
	*n = h.raw_n;
	*age = (long)(time(NULL) - st.st_mtime);
done:
	free(s);
	free(f);
	return raw;
}
