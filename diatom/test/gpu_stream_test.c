/* SPDX-License-Identifier: MPL-2.0 */
/* Real ES3 contexts and fences on Mesa's surfaceless display. No SDL,
 * display server, handheld, core binary or game needed. */
#include "diatom_port.h"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { \
	fprintf(stderr, "gpu-stream: line %d: %s (egl %x, gl %x)\n", __LINE__, #x, eglGetError(), glGetError()); \
	exit(1); \
} } while (0)

/* Only the fields the stream reads, in place of the rest of a port. */
static EGLDisplay g_egl_display;
static EGLContext g_egl_context;
static EGLConfig g_egl_config;
typedef struct {
	int w, h, tex_w, tex_h;
	bool gpu, top_down, plain;
	GLuint gpu_tex;
} mailbox_frame;

/* Force the race where the GPU finishes two copies between the first
 * and second fence polls. All other waits go straight to the driver. */
static GLsync delayed;
static GLenum poll_fence(GLsync fence, GLbitfield flags, GLuint64 timeout)
{
	CHECK(fence);
	if (fence == delayed && !timeout) {
		delayed = NULL;
		return GL_TIMEOUT_EXPIRED;
	}
	return glClientWaitSync(fence, flags, timeout);
}

#define glClientWaitSync poll_fence
#include "../port/gles_stream.h"
#undef glClientWaitSync

enum { W = 640, H = 480, STRIDE = W + 16, ROWS = H + 8 };
static uint8_t source[ROWS][STRIDE][4], copy[W * H * 4];
static atomic_uint period, requests, frames, errors, warnings;
static atomic_bool hold;
static pthread_t presenter;
static int width, height;

void diatom_port_log(diatom_log_level level, const char *message)
{
	CHECK(level == DIATOM_LOG_WARN && message);
	warnings++;
}

static uint32_t interval(void *ctx)
{
	CHECK(ctx == source);
	requests++;
	return period;
}

static void picture(void *ctx, const uint8_t *rgba, int w, int h)
{
	CHECK(ctx == source);
	if (!rgba) {
		CHECK(!w && !h);
		errors++;
		return;
	}
	CHECK(!pthread_equal(pthread_self(), presenter));
	CHECK(w > 0 && w <= W && h > 0 && h <= H);
	width = w;
	height = h;
	memcpy(copy, rgba, (size_t)w * h * 4);
	frames++;
	/* The consumer can be busy while the presenter keeps going. */
	while (hold) sched_yield();
}

static void verify(const mailbox_frame *f, unsigned expected)
{
	while (frames < expected && !errors) sched_yield();
	CHECK(!errors && frames == expected && width == f->w && height == f->h);
	for (int y = 0; y < height; y++) {
		int row = f->top_down ? y : height - 1 - y;
		CHECK(!memcmp(copy + y * width * 4, source[row], (size_t)width * 4));
	}
}

static uint64_t issued(void)
{
	pthread_mutex_lock(&gs.lock);
	uint64_t n = gs.ring.issued;
	pthread_mutex_unlock(&gs.lock);
	return n;
}

/* The presenter deliberately skips a busy worker, including while it
 * creates its context. Offer the same image until one copy is submitted. */
static void submit(const mailbox_frame *f, int64_t tick)
{
	uint64_t before = issued();
	do {
		stream_copy(f, tick);
		glFlush();
		CHECK(!errors && glGetError() == GL_NO_ERROR);
		sched_yield();
	} while (issued() == before);
	CHECK(issued() == before + 1);
}

static int64_t stamp(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static int compare(const void *a, const void *b)
{
	return (*(const int64_t *)a > *(const int64_t *)b) - (*(const int64_t *)a < *(const int64_t *)b);
}

/* Optional offscreen timing probe. One 60 Hz texture producer feeds a
 * 30 Hz consumer. Measure submission and completion independently. */
static void measure(mailbox_frame *f, const diatom_gpu_stream *sink)
{
	enum { N = 120 };
	int64_t elapsed[N];
	period = 0;
	CHECK(diatom_port_gpu_stream(sink));
	submit(f, stamp());
	verify(f, 1);
	int64_t start = stamp();
	uint64_t before = issued();
	unsigned completed = frames;
	for (int i = 0; i < N; i++) {
		int64_t deadline = start + (i + 1) * 1000000ll / 60;
		struct timespec t = { deadline / 1000000, deadline % 1000000 * 1000 };
		CHECK(!clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL));
		int64_t now = stamp();
		stream_copy(f, now);
		glFlush();
		elapsed[i] = stamp() - now;
	}
	const uint64_t taken = issued() - before;
	CHECK(diatom_port_gpu_stream(NULL));
	CHECK(!errors && taken && frames > completed);
	qsort(elapsed, N, sizeof *elapsed, compare);
	printf("%s %dx%d: %llu submitted, %u completed over %.3f s. Copy + flush p50 %lld us, p95 %lld us, max %lld us\n",
	       glGetString(GL_RENDERER), f->w, f->h, (unsigned long long)taken, frames - completed,
	       (stamp() - start) / 1e6, (long long)elapsed[N / 2], (long long)elapsed[N * 95 / 100], (long long)elapsed[N - 1]);
}

int main(int argc, char **argv)
{
	const EGLint config[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE };
	const EGLint attrs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
	const diatom_gpu_stream sink = { source, W, H, interval, picture };
	mailbox_frame f = { .w = W, .h = H, .tex_w = STRIDE, .tex_h = ROWS, .gpu = true, .top_down = true };
	EGLint count;
	GLuint original[2];
	GLint read, draw;

	alarm(30); /* A broken fence or teardown must fail the check. */
	presenter = pthread_self();
	CHECK(!diatom_port_gpu_stream(&sink));
	g_egl_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	CHECK(g_egl_display != EGL_NO_DISPLAY && eglInitialize(g_egl_display, NULL, NULL));
	CHECK(eglBindAPI(EGL_OPENGL_ES_API));
	CHECK(eglChooseConfig(g_egl_display, config, &g_egl_config, 1, &count) && count == 1);
	g_egl_context = eglCreateContext(g_egl_display, g_egl_config, EGL_NO_CONTEXT, attrs);
	CHECK(g_egl_context != EGL_NO_CONTEXT);
	CHECK(eglMakeCurrent(g_egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, g_egl_context));
	glGenFramebuffers(2, original);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, original[0]);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, original[1]);
	glGenTextures(1, &f.gpu_tex);
	glBindTexture(GL_TEXTURE_2D, f.gpu_tex);
	memset(source, 0xd3, sizeof source);
	for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
		source[y][x][0] = (uint8_t)(x ^ y);
		source[y][x][1] = (uint8_t)(x + 17 * y);
		source[y][x][2] = (uint8_t)(y ^ (x >> 8));
		source[y][x][3] = 255;
	}
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, STRIDE, ROWS, 0, GL_RGBA, GL_UNSIGNED_BYTE, source);
	CHECK(glGetError() == GL_NO_ERROR);

	if (argc == 2 && !strcmp(argv[1], "--measure")) {
		for (int i = 0; i < 2; i++) {
			f.w = i ? 640 : 320;
			f.h = i ? 480 : 240;
			frames = 0;
			measure(&f, &sink);
		}
		goto finish;
	}

	period = UINT32_MAX;
	CHECK(diatom_port_gpu_stream(&sink));
	CHECK(!diatom_port_gpu_stream(&sink));
	while (!requests) stream_copy(&f, 1000000);
	CHECK(!issued() && !gs.wanted);
	CHECK(diatom_port_gpu_stream(NULL));

	period = 50000;
	CHECK(diatom_port_gpu_stream(&sink));
	f.plain = true;
	stream_copy(&f, 1000000);
	f.plain = false;
	CHECK(!issued() && !gs.wanted);
	submit(&f, 1000000);
	verify(&f, 1);
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
	CHECK((GLuint)read == original[0] && (GLuint)draw == original[1]);
	stream_copy(&f, 1049999);
	CHECK(issued() == 1);
	period = UINT32_MAX;
	stream_copy(&f, 1050000);
	CHECK(issued() == 1);
	period = 50000;
	f.w = 319;
	f.h = 239;
	f.top_down = false;
	hold = true;
	submit(&f, 1050000);
	verify(&f, 2);
	/* One slot is borrowed. Fill the rest and drop a frame without
	 * waiting for the callback or reusing the borrowed texture. */
	submit(&f, 1100000);
	submit(&f, 1150000);
	stream_copy(&f, 1200000);
	CHECK(issued() == 4 && frames == 2);
	/* Both pending blits are complete. Report the older as busy once.
	 * Only the newer picture is delivered. The next scan must retire
	 * the stale fence without waiting on a deleted object. */
	glFinish();
	pthread_mutex_lock(&gs.lock);
	for (int i = 0; i < ZN_CAPTURE_SLOTS; i++)
		if (zn_capture_time(&gs.ring, i) == 1100000) delayed = gs.fence[i];
	CHECK(delayed);
	pthread_mutex_unlock(&gs.lock);
	hold = false;
	verify(&f, 3);
	for (;;) {
		bool pending = false;
		pthread_mutex_lock(&gs.lock);
		for (int i = 0; i < ZN_CAPTURE_SLOTS; i++) pending |= zn_capture_pending(&gs.ring, i);
		pthread_mutex_unlock(&gs.lock);
		if (!pending) break;
		sched_yield();
	}
	submit(&f, 1200000);
	verify(&f, 4);
	CHECK(diatom_port_gpu_stream(NULL));
	CHECK(!gs.active && !gs.allocated && !errors);

	/* A different stream cannot inherit old fences, pictures or timing. */
	CHECK(diatom_port_gpu_stream(&sink));
	unsigned expected = frames + 1;
	submit(&f, 1);
	verify(&f, expected);
	f.w = W + 1;
	while (!errors) stream_copy(&f, 50001);
	CHECK(diatom_port_gpu_stream(NULL));
	CHECK(errors == 1 && warnings == 1 && frames == expected);
	CHECK(diatom_port_gpu_stream(NULL));
finish:
	stream_stop_gl();
	glDeleteFramebuffers(2, original);
	glDeleteTextures(1, &f.gpu_tex);
	CHECK(glGetError() == GL_NO_ERROR);
	CHECK(eglMakeCurrent(g_egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
	CHECK(eglDestroyContext(g_egl_display, g_egl_context));
	CHECK(eglTerminate(g_egl_display));
	puts("gpu-stream: exact upright and inverted RGBA, demand, pressure, stop and failure OK");
	return 0;
}
