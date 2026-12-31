/* SPDX-License-Identifier: GPL-3.0-only */
/* See far.h, and src/farwin.h for the window. */
#include "far.h"
#include "../farwin.h"

#include <fcntl.h>
#include <libavformat/avformat.h>
#include <libavutil/mem.h>
#include <libavutil/avstring.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define BUF 32768

typedef struct {
	int       fd;
	far_head *h;
	int       me;                /* its place among the readers */
	uint32_t  id;
	int64_t   at;
	bool    (*stop)(void *);
	void     *ctx;
} far_file;

static atomic_int  g_waits;
static atomic_uint g_waited;

bool far_is(const char *path) { return strstr(path, FAR_DIR) != NULL; }
bool far_waits(void) { return atomic_load(&g_waits) > 0; }
unsigned far_waited(void) { return atomic_load(&g_waited); }

static long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

/* The window is another video's, or closed. One the server refused is there
 * still: what came of it is read, and the rest is not waited for. */
static bool gone(const far_file *f)
{
	return FAR_GET(f->h->id) != f->id || FAR_GET(f->h->state) == FAR_CLOSED;
}

/* Until block `b` is here and its slot, or -1 */
static int wait_for(far_file *f, uint64_t b)
{
	far_reader *r = &f->h->reader[f->me];
	uint32_t beat = FAR_GET(f->h->beat);
	long heard = now_ms();
	int s;

	if (gone(f)) return -1;
	if ((s = far_slot(f->h, b)) >= 0) return s;
	FAR_SET(r->waits, 1u);
	atomic_fetch_add(&g_waits, 1);
	atomic_fetch_add(&g_waited, 1);
	while ((s = far_slot(f->h, b)) < 0) {
		if (gone(f) || FAR_GET(f->h->state) != FAR_OPEN || (f->stop && f->stop(f->ctx))) break;
		if (FAR_GET(f->h->beat) != beat) { beat = FAR_GET(f->h->beat); heard = now_ms(); }
		if (now_ms() - heard > FAR_GONE_MS) break;
		usleep(5000);
	}
	atomic_fetch_sub(&g_waits, 1);
	FAR_SET(r->waits, 0u);
	return s;
}

/* Its size, which the first block says */
static int64_t size_of(far_file *f)
{
	uint64_t n = FAR_GET(f->h->size);

	if (!n && wait_for(f, 0) >= 0) n = FAR_GET(f->h->size);
	return (int64_t)n;
}

static int rd(void *ctx, uint8_t *out, int n)
{
	far_file *f = ctx;
	far_reader *r = &f->h->reader[f->me];
	const int64_t size = size_of(f);

	if (size <= 0) return AVERROR_EXIT;
	if (f->at >= size) return AVERROR_EOF;
	for (;;) {
		const uint64_t b = (uint64_t)f->at / FAR_BLOCK;
		const int off = (int)(f->at % FAR_BLOCK);
		const int s = wait_for(f, b);
		int k = n;
		ssize_t got;

		if (s < 0) return AVERROR_EXIT;
		if (k > FAR_BLOCK - off) k = FAR_BLOCK - off;
		if (k > size - f->at) k = (int)(size - f->at);
		got = pread(f->fd, out, (size_t)k, FAR_HEAD + (off_t)s * FAR_BLOCK + off);
		if (got != k) return AVERROR(EIO);
		/* Another block may have taken its slot meanwhile */
		__atomic_thread_fence(__ATOMIC_ACQUIRE);
		if (FAR_GET(f->h->tag[s]) != b + 1) continue;
		FAR_SET(f->h->used[s], __atomic_add_fetch(&f->h->uses, 1, __ATOMIC_ACQ_REL));
		if (FAR_GET(r->live) == FAR_OPENING) FAR_SET(f->h->keep[s], 1u);
		f->at += k;
		FAR_SET(r->at, (uint64_t)f->at);
		return k;
	}
}

static int64_t sk(void *ctx, int64_t to, int whence)
{
	far_file *f = ctx;
	int64_t size;

	whence &= ~AVSEEK_FORCE;
	if (whence == AVSEEK_SIZE || whence == SEEK_END) {
		if ((size = size_of(f)) <= 0) return AVERROR_EXIT;
		if (whence == AVSEEK_SIZE) return size;
		to += size;
	} else if (whence == SEEK_CUR) {
		to += f->at;
	}
	if (to < 0) return AVERROR(EINVAL);
	f->at = to;
	FAR_SET(f->h->reader[f->me].at, (uint64_t)to);
	return to;
}

static void file_close(far_file *f)
{
	if (!f) return;
	if (f->h) {
		if (f->me >= 0) FAR_SET(f->h->reader[f->me].live, (uint32_t)FAR_FREE);
		munmap(f->h, FAR_HEAD);
	}
	if (f->fd >= 0) close(f->fd);
	free(f);
}

static pthread_mutex_t places = PTHREAD_MUTEX_INITIALIZER;

static far_file *file_open(const char *path)
{
	const uint32_t pid = (uint32_t)getpid(), id = (uint32_t)strtoul(strstr(path, FAR_DIR) + strlen(FAR_DIR), NULL, 10);
	far_file *f = calloc(1, sizeof *f);
	struct stat st;
	void *p;

	if (!f) return NULL;
	f->me = -1;
	f->id = id;
	f->fd = open(FAR_PATH, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
	if (f->fd < 0 || fstat(f->fd, &st) != 0 || st.st_size < FAR_HEAD + (off_t)FAR_SLOTS * FAR_BLOCK) goto fail;
	if ((p = mmap(NULL, FAR_HEAD, PROT_READ | PROT_WRITE, MAP_SHARED, f->fd, 0)) == MAP_FAILED) goto fail;
	f->h = p;
	if (f->h->magic != FAR_MAGIC || f->h->version != FAR_VERSION || gone(f)) goto fail;
	/* The sound's thread and the picture's: a place that one has taken says
	 * whose it is before the other looks */
	pthread_mutex_lock(&places);
	for (int i = 0; i < FAR_READERS; i++) {
		far_reader *r = &f->h->reader[i];
		uint32_t was = FAR_FREE;

		if (FAR_GET(r->live) != FAR_FREE && FAR_GET(r->pid) != pid) FAR_SET(r->live, (uint32_t)FAR_FREE);
		if (f->me < 0 && __atomic_compare_exchange_n(&r->live, &was, FAR_OPENING, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
			FAR_SET(r->pid, pid);
			FAR_SET(r->waits, 0u);
			FAR_SET(r->at, (uint64_t)0);
			f->me = i;
		}
	}
	pthread_mutex_unlock(&places);
	if (f->me >= 0) return f;
fail:
	file_close(f);
	return NULL;
}

int far_open(AVFormatContext **out, const char *path, bool (*stop)(void *), void *ctx)
{
	AVFormatContext *c;
	AVIOContext *io;
	far_file *f;
	uint8_t *buf;
	int r;

	if (!far_is(path)) return avformat_open_input(out, path, NULL, NULL);
	if (!(f = file_open(path))) return AVERROR(ENOENT);
	f->stop = stop;
	f->ctx = ctx;
	buf = av_malloc(BUF);
	io = buf ? avio_alloc_context(buf, BUF, 0, f, rd, NULL, sk) : NULL;
	c = io ? avformat_alloc_context() : NULL;
	if (!c) {
		if (io) avio_context_free(&io);
		av_free(buf);
		file_close(f);
		return AVERROR(ENOMEM);
	}
	c->pb = io;
	c->flags |= AVFMT_FLAG_CUSTOM_IO;
	/* The kinds a phone or a camera makes, and never one that is a list of
	 * other files: what a server sends opens nothing of the card */
	c->format_whitelist = av_strdup("mov,mp4,m4a,3gp,3g2,mj2,matroska,webm,avi,mpegts,mpeg,mpegvideo,flv,asf,ogg");
	if ((r = avformat_open_input(&c, "far", NULL, NULL)) < 0) {
		/* It freed the context, and not what was ours */
		av_freep(&io->buffer);
		avio_context_free(&io);
		file_close(f);
		return r;
	}
	*out = c;
	return 0;
}

static far_file *of(AVFormatContext *c)
{
	return c && (c->flags & AVFMT_FLAG_CUSTOM_IO) && c->pb ? c->pb->opaque : NULL;
}

void far_ready(AVFormatContext *c)
{
	far_file *f = of(c);

	if (f) FAR_SET(f->h->reader[f->me].live, (uint32_t)FAR_READING);
}

void far_again(AVFormatContext *c)
{
	if (!of(c)) return;
	c->pb->error = 0;
	c->pb->eof_reached = 0;
}

void far_close(AVFormatContext **c)
{
	far_file *f = of(*c);
	AVIOContext *io = f ? (*c)->pb : NULL;

	avformat_close_input(c);
	if (!f) return;
	av_freep(&io->buffer);
	avio_context_free(&io);
	file_close(f);
}
