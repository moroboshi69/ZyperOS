/* SPDX-License-Identifier: GPL-3.0-only */
#include "video.h"

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* A byte each way wakes the thread or poll(). The release/acquire pairs
 * hand ownership of the job and its buffers to the other thread. Only the
 * socket loop touches guest state, including the ACK window and controls. */
static int channel[2] = { -1, -1 };
static pthread_t thread;
static atomic_bool posted;
static video_job work;
static zn_share_head *source;
static uint8_t *pixels;

static uint64_t clock_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

static void *encode(void *arg)
{
	uint32_t frame = 0;
	unsigned w = 0, h = 0;
	char byte;

#ifdef __linux__
	/* Linux tracks niceness by thread. The socket loop already runs
	 * below Diatom. Give it precedence over compression too. */
	errno = 0;
	if (nice(5) == -1 && errno) perror("p2d: video priority");
#endif
	for (;;) {
		ssize_t n = recv(channel[1], &byte, 1, 0);
		if (n < 0 && errno == EINTR) continue;
		if (n != 1 || !atomic_load_explicit(&posted, memory_order_acquire)) break;
		uint64_t start = clock_us();
		/* Reuse one read across guests. A torn read must invalidate it. */
		if (!frame || frame != __atomic_load_n(&source->frame, __ATOMIC_ACQUIRE)) {
			if (!zn_share_read(source, pixels, ZN_SHARE_SLOT_BYTES, &w, &h, &frame)) frame = 0;
		}
		if (frame) {
			if (work.reset) {
				if (work.stream) zn_pic_stream(work.enc);
				else zn_pic_legacy(work.enc);
			}
			work.frame = frame;
			work.bytes = zn_pic_encode(work.enc, pixels, w, h, frame, work.out, work.cap);
			uint64_t us = clock_us() - start;
			work.cost_us = us < UINT32_MAX ? (uint32_t)us : UINT32_MAX - 1;
		}
		atomic_store_explicit(&posted, false, memory_order_release);
		if (send(channel[1], &byte, 1, MSG_DONTWAIT) != 1) break;
	}
	shutdown(channel[1], SHUT_RDWR);
	return NULL;
}

bool video_open(zn_share_head *share)
{
	source = share;
	pixels = malloc(ZN_SHARE_SLOT_BYTES);
	if (!pixels) return false;
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, channel) == 0) {
		if (pthread_create(&thread, NULL, encode, NULL) == 0) return true;
		close(channel[0]);
		close(channel[1]);
		channel[0] = channel[1] = -1;
	}
	free(pixels);
	return false;
}

int video_fd(void) { return channel[0]; }

bool video_post(video_job job)
{
	work = job;
	atomic_store_explicit(&posted, true, memory_order_release);
	return send(channel[0], "V", 1, MSG_DONTWAIT) == 1;
}

int video_take(video_job *job)
{
	char byte;
	ssize_t n = recv(channel[0], &byte, 1, MSG_DONTWAIT);

	if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return 0;
	if (n != 1 || atomic_load_explicit(&posted, memory_order_acquire)) return -1;
	*job = work;
	return 1;
}

void video_close(void)
{
	if (channel[0] < 0) return;
	shutdown(channel[0], SHUT_RDWR);
	pthread_join(thread, NULL);
	close(channel[0]);
	close(channel[1]);
	channel[0] = channel[1] = -1;
	free(pixels);
}
