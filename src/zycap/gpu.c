/* SPDX-License-Identifier: GPL-3.0-only */
/* See gpu.h. */
#include "gpu.h"
#include "../zypernet/capture.h"

#define EGL_EGLEXT_PROTOTYPES
#define GL_GLEXT_PROTOTYPES
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <errno.h>
#include <fcntl.h>
#include <gbm.h>
#include <linux/dma-buf.h>
#include <linux/udmabuf.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define FMT_R8   0x20203852u          /* 'R8  ' */
#define FMT_GR88 0x38385247u
#define FMT_AR24 0x34325241u

/* Each in-flight read owns its pages, mapping and native fence. */
typedef struct {
	int          mem, buf, fence;
	const uint8_t *map;
	EGLImageKHR  im[2];
	GLuint       tex[2], fbo[2];
	source_job   job;
} target;

static struct {
	int                node;
	struct gbm_device *gbm;
	EGLDisplay         d;
	EGLContext         c;
	PFNEGLCREATEIMAGEKHRPROC            image;
	PFNEGLDESTROYIMAGEKHRPROC           gone;
	PFNGLEGLIMAGETARGETTEXTURE2DOESPROC target;
	PFNEGLCREATESYNCKHRPROC             sync;
	PFNEGLDESTROYSYNCKHRPROC            destroy;
	PFNEGLDUPNATIVEFENCEFDANDROIDPROC   dup;

	/* The panel's buffers as textures, beside panel.c's */
	struct { unsigned made; EGLImageKHR im; GLuint tex; } from[PANEL_KEEP];

	/* The picture: pages of this program's, which the GPU draws into */
	uint32_t       w, h, pitch, rows, bytes;
	bool           turn, rgb;
	size_t         len;
	uint8_t       *tight;         /* rows without pitch padding; one borrowed frame */
	GLuint         prog[2];
	zn_capture     ring;
	target         out[ZN_CAPTURE_SLOTS];
	target        *reading;
	source_job    *submitted;
} G = { .node = -1, .d = EGL_NO_DISPLAY, .c = EGL_NO_CONTEXT };

static int64_t now_us(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static bool no(const char *what)
{
	fprintf(stderr, "zycap: the GPU: %s (%s, egl %x, gl %x)\n", what, strerror(errno), eglGetError(),
	        G.c != EGL_NO_CONTEXT ? glGetError() : 0);
	return false;
}

bool gpu_open(void)
{
	const EGLint low[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_CONTEXT_PRIORITY_LEVEL_IMG, EGL_CONTEXT_PRIORITY_LOW_IMG, EGL_NONE };
	static const float corners[] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	PFNEGLGETPLATFORMDISPLAYEXTPROC display;

	if (G.c != EGL_NO_CONTEXT) return true;
	for (int i = 0; i < ZN_CAPTURE_SLOTS; i++)
		G.out[i] = (target){ .mem = -1, .buf = -1, .fence = -1 };
	for (int i = 128; i < 132 && G.node < 0; i++) {
		char name[32];

		snprintf(name, sizeof name, "/dev/dri/renderD%d", i);
		G.node = open(name, O_RDWR | O_CLOEXEC);
	}
	if (G.node < 0) return no("no render node");
	if (!(G.gbm = gbm_create_device(G.node))) return no("no GBM device");
	/* By name, and the extension's: the Smart Pro S's library is EGL 1.4 and has no eglGetPlatformDisplay to link */
	display = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
	if (!display || (G.d = display(EGL_PLATFORM_GBM_KHR, G.gbm, NULL)) == EGL_NO_DISPLAY ||
	    !eglInitialize(G.d, NULL, NULL) || !eglBindAPI(EGL_OPENGL_ES_API))
		return no("no display");
	if ((G.c = eglCreateContext(G.d, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, low)) == EGL_NO_CONTEXT ||
	    !eglMakeCurrent(G.d, EGL_NO_SURFACE, EGL_NO_SURFACE, G.c))
		return no("no context");
	G.image = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
	G.gone = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
	G.target = (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
	if (!G.image || !G.gone || !G.target) return no("no EGL images");
	/* A native sync_file lets the same poll service a private screen,
	 * new audio and the GPU. Never guess readiness from DMA_BUF_SYNC:
	 * that ioctl handles CPU cache access, not completion. */
	const char *ext = eglQueryString(G.d, EGL_EXTENSIONS);
	G.sync = (PFNEGLCREATESYNCKHRPROC)eglGetProcAddress("eglCreateSyncKHR");
	G.destroy = (PFNEGLDESTROYSYNCKHRPROC)eglGetProcAddress("eglDestroySyncKHR");
	G.dup = (PFNEGLDUPNATIVEFENCEFDANDROIDPROC)eglGetProcAddress("eglDupNativeFenceFDANDROID");
	if (!ext || !strstr(ext, "EGL_ANDROID_native_fence_sync") || !G.sync || !G.destroy || !G.dup)
		return no("no native fences");
	glDisable(GL_DITHER);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
	glEnableVertexAttribArray(0);
	return true;
}

static EGLImageKHR image(int buf, uint32_t w, uint32_t h, uint32_t fmt, uint32_t off, uint32_t pitch, uint64_t mod)
{
	const EGLint a[] = { EGL_WIDTH, (EGLint)w, EGL_HEIGHT, (EGLint)h, EGL_LINUX_DRM_FOURCC_EXT, (EGLint)fmt,
	                     EGL_DMA_BUF_PLANE0_FD_EXT, buf, EGL_DMA_BUF_PLANE0_OFFSET_EXT, (EGLint)off,
	                     EGL_DMA_BUF_PLANE0_PITCH_EXT, (EGLint)pitch,
	                     mod ? EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT : EGL_NONE, (EGLint)(mod & 0xffffffff),
	                     EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, (EGLint)(mod >> 32), EGL_NONE };

	return G.image(G.d, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, a);
}

static GLuint program(const char *vs, const char *fs)
{
	const char *src[2] = { vs, fs };
	const GLuint p = glCreateProgram();
	GLint ok = 0;

	for (int i = 0; i < 2; i++) {
		const GLuint s = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);

		glShaderSource(s, 1, &src[i], NULL);
		glCompileShader(s);
		glAttachShader(p, s);
		glDeleteShader(s);
	}
	glBindAttribLocation(p, 0, "p");
	glLinkProgram(p);
	glGetProgramiv(p, GL_LINK_STATUS, &ok);
	if (ok) return p;
	glDeleteProgram(p);
	return 0;
}

static void size_gone(void)
{
	for (int i = 0; i < ZN_CAPTURE_SLOTS; i++) {
		target *t = &G.out[i];

		for (int k = 0; k < 2; k++) {
			if (t->fbo[k]) glDeleteFramebuffers(1, &t->fbo[k]);
			if (t->tex[k]) glDeleteTextures(1, &t->tex[k]);
			if (t->im[k]) G.gone(G.d, t->im[k]);
		}
		if (t->map) munmap((void *)(uintptr_t)t->map, G.len);
		if (t->fence >= 0) close(t->fence);
		if (t->buf >= 0) close(t->buf);
		if (t->mem >= 0) close(t->mem);
		*t = (target){ .mem = -1, .buf = -1, .fence = -1 };
	}
	zn_capture_clear(&G.ring);
	for (int i = 0; i < 2; i++) {
		if (G.prog[i]) glDeleteProgram(G.prog[i]);
		G.prog[i] = 0;
	}
	free(G.tight);
	G.tight = NULL;
	G.reading = NULL;
	G.submitted = NULL;
	G.w = G.h = 0;
}

static bool sync_read(const target *t, bool end);

/* Lazily allocate only as many targets as overlap. */
static bool pages(target *t)
{
	struct udmabuf_create u = { .flags = UDMABUF_FLAGS_CLOEXEC };
	void *m;
	int dev;
	const int planes = G.rgb ? 1 : 2;

	if (t->map) return true;
	if ((t->mem = memfd_create("zycap-gpu", MFD_ALLOW_SEALING | MFD_CLOEXEC)) < 0 || ftruncate(t->mem, (off_t)G.len) != 0 ||
	    fcntl(t->mem, F_ADD_SEALS, F_SEAL_SHRINK) != 0)
		return no("no memory of its own");
	if ((dev = open("/dev/udmabuf", O_RDWR | O_CLOEXEC)) < 0) return no("no udmabuf");
	u.memfd = (uint32_t)t->mem;
	u.size = G.len;
	t->buf = ioctl(dev, UDMABUF_CREATE, &u);
	close(dev);
	if (t->buf < 0) return no("no udmabuf");
	m = mmap(NULL, G.len, PROT_READ, MAP_SHARED, t->buf, 0);
	if (m == MAP_FAILED) return no("no map");
	t->map = m;
	/* udmabuf creates its CPU scatterlist on first access. Transfer
	 * ownership of the newly zeroed pages before the first GPU write.
	 * Doing this only after the fence left stale zero cache lines on
	 * the first frame on Panfrost (zycap-gpu-check --dma). */
	if (!sync_read(t, false) || !sync_read(t, true)) return false;
	glGenTextures(planes, t->tex);
	glGenFramebuffers(planes, t->fbo);
	for (int i = 0; i < planes; i++) {
		t->im[i] = image(t->buf, i ? G.w / 2 : G.w, i ? G.h / 2 : G.h, G.rgb ? FMT_AR24 : i ? FMT_GR88 : FMT_R8,
		                 i ? G.pitch * G.h : 0, G.pitch, 0);
		if (t->im[i] == EGL_NO_IMAGE_KHR) return no("cannot draw into it");
		glBindTexture(GL_TEXTURE_2D, t->tex[i]);
		G.target(GL_TEXTURE_2D, t->im[i]);
		glBindFramebuffer(GL_FRAMEBUFFER, t->fbo[i]);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->tex[i], 0);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return no("cannot draw into it");
	}
	return true;
}

static bool size(uint32_t w, uint32_t h, bool turn, bool rgb)
{
	/* BT.601 at studio range, as src/zyrec/picture.c makes it */
	static const char *const px[2] = {
		"gl_FragColor = vec4(dot(c, vec3(0.2568, 0.5041, 0.0979)) + 0.0627, 0.0, 0.0, 1.0);",
		"gl_FragColor = vec4(dot(c, vec3(-0.1482, -0.2910, 0.4392)) + 0.502, dot(c, vec3(0.4392, -0.3678, -0.0714)) + 0.502, 0.0, 1.0);" };

	if (G.w == w && G.h == h && G.turn == turn && G.rgb == rgb) return true;
	size_gone();
	G.w = w;
	G.h = h;
	G.turn = turn;
	G.rgb = rgb;
	G.bytes = rgb ? 4 * w : w;
	G.rows = rgb ? h : h * 3 / 2;
	G.pitch = (G.bytes + 63) & ~63u;
	G.len = ((size_t)G.pitch * G.rows + 4095) & ~(size_t)4095;
	if (G.pitch != G.bytes && !(G.tight = malloc((size_t)G.bytes * G.rows))) return no("no memory");
	for (int i = 0; i < (rgb ? 1 : 2); i++) {
		char f[640];

		snprintf(f, sizeof f, "#extension GL_OES_EGL_image_external : require\n"
		         "precision mediump float; varying highp vec2 t; uniform mediump samplerExternalOES s;"
		         "void main() { vec3 c = texture2D(s, t).rgb; %s }", rgb ? "gl_FragColor = vec4(c, 0.0);" : px[i]);
		G.prog[i] = program(turn
			? "attribute vec2 p; varying highp vec2 t; void main() { gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); t = vec2(p.y, 1.0 - p.x); }"
			: "attribute vec2 p; varying highp vec2 t; void main() { gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); t = p; }", f);
		if (!G.prog[i]) return no("no shader");
	}
	return true;
}

static void from_gone(int i)
{
	if (!G.from[i].made) return;
	glDeleteTextures(1, &G.from[i].tex);
	G.gone(G.d, G.from[i].im);
	memset(&G.from[i], 0, sizeof G.from[i]);
}

/* `f`'s texture, made as it is first seen; those panel.c let go of are gone too */
static GLuint texture(const panel_fb *f)
{
	int at = -1;

	for (int i = 0; i < PANEL_KEEP; i++) {
		if (G.from[i].made && G.from[i].made != panel_kept(i)->made) from_gone(i);
		if (panel_kept(i) == f) at = i;
	}
	if (at < 0) return 0;
	if (G.from[at].made) return G.from[at].tex;
	G.from[at].im = image(f->buf, f->w, f->h, f->fmt, f->off, f->pitch, f->mod);
	if (G.from[at].im == EGL_NO_IMAGE_KHR) {
		no("the panel's buffer is not for it");
		return 0;
	}
	G.from[at].made = f->made;
	glGenTextures(1, &G.from[at].tex);
	glBindTexture(GL_TEXTURE_EXTERNAL_OES, G.from[at].tex);
	G.target(GL_TEXTURE_EXTERNAL_OES, G.from[at].im);
	return G.from[at].tex;
}

static bool sync_read(const target *t, bool end)
{
	struct dma_buf_sync s = { DMA_BUF_SYNC_READ | (end ? DMA_BUF_SYNC_END : DMA_BUF_SYNC_START) };

	return ioctl(t->buf, DMA_BUF_IOCTL_SYNC, &s) == 0 || no("DMA buffer access");
}

static void draw(const target *t, GLuint tex)
{
	glBindTexture(GL_TEXTURE_EXTERNAL_OES, tex);
	glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, G.rgb ? GL_NEAREST : GL_LINEAR);
	glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, G.rgb ? GL_NEAREST : GL_LINEAR);
	for (int i = 0; i < (G.rgb ? 1 : 2); i++) {
		glBindFramebuffer(GL_FRAMEBUFFER, t->fbo[i]);
		glViewport(0, 0, (GLsizei)(i ? G.w / 2 : G.w), (GLsizei)(i ? G.h / 2 : G.h));
		glUseProgram(G.prog[i]);
		glClear(GL_COLOR_BUFFER_BIT);
		glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	}
}

bool gpu_submit(const panel_fb *f, const cap_slot *is, bool turn)
{
	int slot;
	target *t;
	GLuint tex;
	EGLSyncKHR sync;
	int64_t start;

	if (!size(is->w, is->h, turn, is->fmt == CAP_XRGB8888)) return false;
	if ((slot = zn_capture_free(&G.ring)) < 0) return true;
	t = &G.out[slot];
	if (!pages(t) || !(tex = texture(f))) return false;
	start = now_us();
	draw(t, tex);
	sync = G.sync(G.d, EGL_SYNC_NATIVE_FENCE_ANDROID, NULL);
	if (sync == EGL_NO_SYNC_KHR) return no("cannot fence a capture");
	glFlush();
	t->fence = G.dup(G.d, sync);
	if (!G.destroy(G.d, sync) || t->fence < 0 || glGetError() != GL_NO_ERROR) return no("cannot submit a capture");
	zn_capture_submit(&G.ring, slot, start);
	G.submitted = &t->job;
	return true;
}

source_job *gpu_submitted(void)
{
	source_job *job = G.submitted;

	G.submitted = NULL;
	return job;
}

/* Same context: wait in the main event poll on its earliest submission.
 * On wake check all fences and take only the newest completed frame. */
int gpu_fd(void)
{
	int first = -1;

	for (int i = 0; i < ZN_CAPTURE_SLOTS; i++)
		if (zn_capture_pending(&G.ring, i) &&
		    (first < 0 || zn_capture_time(&G.ring, i) < zn_capture_time(&G.ring, first))) first = i;
	return first < 0 ? -1 : G.out[first].fence;
}

bool gpu_take(source_job *job, double *ms, const uint8_t **px)
{
	struct pollfd f[ZN_CAPTURE_SLOTS];
	target *t;
	int slot, n;

	*px = NULL;
	for (int i = 0; i < ZN_CAPTURE_SLOTS; i++)
		f[i] = (struct pollfd){ G.out[i].fence, POLLIN, 0 };
	n = poll(f, ZN_CAPTURE_SLOTS, 0);
	if (n < 0 && errno != EINTR) return no("cannot check fences");
	if (n <= 0) return true;
	for (int i = 0; i < ZN_CAPTURE_SLOTS; i++) {
		if (!f[i].revents) continue;
		if (f[i].revents != POLLIN) return no("capture fence failed");
		close(G.out[i].fence);
		G.out[i].fence = -1;
		zn_capture_ready(&G.ring, i);
	}
	if ((slot = zn_capture_take(&G.ring)) < 0) return true;
	*ms = (double)(now_us() - zn_capture_time(&G.ring, slot)) / 1000;
	t = &G.out[slot];
	if (!source_current(&t->job)) return true;
	if (!sync_read(t, false)) return false;
	G.reading = t;
	*job = t->job;
	if (!G.tight) *px = t->map;
	else {
		for (uint32_t y = 0; y < G.rows; y++)
			memcpy(G.tight + (size_t)y * G.bytes, t->map + (size_t)y * G.pitch, G.bytes);
		*px = G.tight;
	}
	return true;
}

bool gpu_done(void)
{
	const bool ok = sync_read(G.reading, true);

	G.reading = NULL;
	return ok;
}

void gpu_close(void)
{
	if (G.c != EGL_NO_CONTEXT) {
		for (int i = 0; i < PANEL_KEEP; i++) from_gone(i);
		size_gone();
		eglMakeCurrent(G.d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
		eglDestroyContext(G.d, G.c);
	}
	if (G.d != EGL_NO_DISPLAY) eglTerminate(G.d);
	if (G.gbm) gbm_device_destroy(G.gbm);
	if (G.node >= 0) close(G.node);
	G.c = EGL_NO_CONTEXT;
	G.d = EGL_NO_DISPLAY;
	G.gbm = NULL;
	G.node = -1;
}
