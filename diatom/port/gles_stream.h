/* SPDX-License-Identifier: MPL-2.0 */
/* The presenting context copies the game texture only. All readback
 * and color conversion run on a second, surfaceless context.
 * The core never lends a texture to this context or waits for its job. */
#include "../../src/zypernet/capture.h"
#include <pthread.h>
#include <errno.h>
#include <unistd.h>
#include <stdlib.h>

static struct {
	pthread_mutex_t lock;
	pthread_cond_t wake;
	pthread_t worker;
	bool active, stop, failed, wanted, allocated;
	diatom_gpu_stream sink;
	zn_capture ring;
	int64_t last, period;
	GLuint texture[ZN_CAPTURE_SLOTS];
	GLsync fence[ZN_CAPTURE_SLOTS];
	int w[ZN_CAPTURE_SLOTS], h[ZN_CAPTURE_SLOTS];
} gs = { .lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER };

/* These framebuffer names belong to the presenting context. Never keep
 * an attachment to a core texture past the blit. */
static GLuint gs_fb[2];

static void stream_stop_gl(void)
{
	glDeleteFramebuffers(2, gs_fb);
	gs_fb[0] = gs_fb[1] = 0;
}

static void stream_fail(void)
{
	gs.failed = true;
	gs.sink.frame(gs.sink.target, NULL, 0, 0);
	diatom_port_log(DIATOM_LOG_WARN, "GPU capture failed. The guest keeps controls and audio.");
}

static void *stream_reader(void *unused)
{
	const EGLint attr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
	EGLContext ctx = EGL_NO_CONTEXT;
	GLuint read_fb = 0;
	uint8_t *cached = NULL;
	bool current = false;
	const diatom_gpu_stream *s = &gs.sink;

	pthread_mutex_lock(&gs.lock);
	while (!gs.stop && !gs.wanted) pthread_cond_wait(&gs.wake, &gs.lock);
	if (gs.stop) goto end;
	pthread_mutex_unlock(&gs.lock);
#ifdef __linux__
	errno = 0;
	if (nice(5) == -1 && errno) diatom_port_log(DIATOM_LOG_WARN, "GPU capture: cannot change priority");
#endif
	ctx = eglCreateContext(g_egl_display, g_egl_config, g_egl_context, attr);
	if (ctx != EGL_NO_CONTEXT)
		current = eglMakeCurrent(g_egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx);
	if (current) {
		glGenTextures(ZN_CAPTURE_SLOTS, gs.texture);
		for (int i = 0; i < ZN_CAPTURE_SLOTS; i++) {
			glBindTexture(GL_TEXTURE_2D, gs.texture[i]);
			glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, s->max_w, s->max_h);
		}
		glGenFramebuffers(1, &read_fb);
		glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fb);
		/* The copy and conversion read cached CPU memory. In a 640x480
		 * offscreen run the Pixel 2 delivered 59/60 pictures this way
		 * and 47/60 when reading through a mapped GL pixel pack buffer. */
		cached = malloc((size_t)s->max_w * s->max_h * 4);
		glFlush();
	}
	pthread_mutex_lock(&gs.lock);
	if (!current || !cached || glGetError() != GL_NO_ERROR) {
		stream_fail();
		goto end;
	}
	gs.allocated = true;
	while (!gs.stop && !gs.failed) {
		int slot = -1;
		/* Commands on the single presenting context execute in order.
		 * Until a fence signals, its texture is not reusable. */
		int newest = -1;
		for (int i = 0; i < ZN_CAPTURE_SLOTS; i++) {
			if (!zn_capture_pending(&gs.ring, i)) continue;
			GLenum r = glClientWaitSync(gs.fence[i], 0, 0);
			if (r == GL_WAIT_FAILED) { stream_fail(); goto end; }
			if (r == GL_TIMEOUT_EXPIRED) {
				if (newest < 0 || zn_capture_time(&gs.ring, i) > zn_capture_time(&gs.ring, newest))
					newest = i;
				continue;
			}
			glDeleteSync(gs.fence[i]);
			gs.fence[i] = NULL;
			zn_capture_ready(&gs.ring, i);
		}
		slot = zn_capture_take(&gs.ring);
		if (slot < 0) {
			if (newest < 0) pthread_cond_wait(&gs.wake, &gs.lock);
			else {
				/* Only this worker sleeps on GPU completion. */
				pthread_mutex_unlock(&gs.lock);
				GLenum r = glClientWaitSync(gs.fence[newest], 0, GL_TIMEOUT_IGNORED);
				pthread_mutex_lock(&gs.lock);
				if (r == GL_WAIT_FAILED) stream_fail();
			}
			continue;
		}
		if (s->interval(s->target) == UINT32_MAX) continue;
		const int w = gs.w[slot], h = gs.h[slot];
		const GLuint tex = gs.texture[slot];
		/* Keep this slot out of the free list while reading its pixels.
		 * The producer skips a busy slot, including one borrowed here. */
		gs.ring.slot[slot].borrowed = true;
		pthread_mutex_unlock(&gs.lock);
		glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
		glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, cached);
		bool ok = glGetError() == GL_NO_ERROR;
		if (ok) s->frame(s->target, cached, w, h);
		pthread_mutex_lock(&gs.lock);
		gs.ring.slot[slot].borrowed = false;
		if (!ok) stream_fail();
	}
end:
	gs.allocated = false;
	pthread_mutex_unlock(&gs.lock);
	if (current) {
		for (int i = 0; i < ZN_CAPTURE_SLOTS; i++)
			if (gs.fence[i]) glDeleteSync(gs.fence[i]);
		free(cached);
		glDeleteFramebuffers(1, &read_fb);
		glDeleteTextures(ZN_CAPTURE_SLOTS, gs.texture);
		eglMakeCurrent(g_egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	}
	if (ctx != EGL_NO_CONTEXT) eglDestroyContext(g_egl_display, ctx);
	return unused;
}

bool diatom_port_gpu_stream(const diatom_gpu_stream *s)
{
	pthread_mutex_lock(&gs.lock);
	if (!s) {
		if (gs.active) {
			gs.active = false;
			gs.stop = true;
			pthread_cond_signal(&gs.wake);
			pthread_mutex_unlock(&gs.lock);
			pthread_join(gs.worker, NULL);
			return true;
		}
	} else {
		if (gs.active || g_egl_context == EGL_NO_CONTEXT) {
			pthread_mutex_unlock(&gs.lock);
			return false;
		}
		gs.sink = *s;
		gs.stop = gs.failed = gs.wanted = false;
		gs.last = gs.period = 0;
		memset(gs.fence, 0, sizeof gs.fence);
		zn_capture_clear(&gs.ring);
		gs.active = pthread_create(&gs.worker, NULL, stream_reader, NULL) == 0;
	}
	bool ok = gs.active || !s;
	pthread_mutex_unlock(&gs.lock);
	return ok;
}

/* Called on the presenting context before its normal texture reuse fence.
 * One unfiltered copy of the logical rectangle, even on a rotated panel.
 * No menu, scaling filter, overlay, border or unused texture edge. */
static void stream_copy(const mailbox_frame *f, int64_t now)
{
	if (!f->gpu || f->plain || pthread_mutex_trylock(&gs.lock)) return;
	if (!gs.active || gs.failed) goto out;
	uint32_t interval = gs.sink.interval(gs.sink.target);
	if (interval == UINT32_MAX) goto out;
	if (!gs.allocated) {
		if (!gs.wanted) {
			gs.wanted = true;
			pthread_cond_signal(&gs.wake);
		}
		goto out;
	}
	if (f->w <= 0 || f->h <= 0 || f->w > gs.sink.max_w || f->h > gs.sink.max_h ||
	    f->w > f->tex_w || f->h > f->tex_h) {
		stream_fail();
		pthread_cond_signal(&gs.wake);
		goto out;
	}
	/* An absolute deadline avoids accidentally halving a 30 Hz game when
	 * one frame arrives just ahead of the next sample. No catch-up queue. */
	if (interval < 1000000u / 30) interval = 1000000u / 30;
	if (gs.last && now < gs.last + gs.period) goto out;
	int i = zn_capture_free(&gs.ring);
	if (i < 0) goto out;

	GLint read, draw;
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
	if (!gs_fb[0]) glGenFramebuffers(2, gs_fb);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, gs_fb[0]);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, gs_fb[1]);
	glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, f->gpu_tex, 0);
	glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gs.texture[i], 0);
	glBlitFramebuffer(0, f->top_down ? 0 : f->h, f->w, f->top_down ? f->h : 0,
	                  0, 0, f->w, f->h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
	glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw);
	gs.fence[i] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
	if (!gs.fence[i] || glGetError() != GL_NO_ERROR) stream_fail();
	else {
		gs.w[i] = f->w;
		gs.h[i] = f->h;
		zn_capture_submit(&gs.ring, i, now);
		gs.last = gs.last && now < gs.last + 2 * gs.period ? gs.last + gs.period : now;
		gs.period = interval;
		/* The normal presenter flush follows, before the core can reuse
		 * its texture. The worker has no dependency on the next frame. */
	}
	pthread_cond_signal(&gs.wake);
out:
	pthread_mutex_unlock(&gs.lock);
}
