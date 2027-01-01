/* SPDX-License-Identifier: GPL-3.0-only */
/* Exercise the real ES2 external-texture shader and orientation on
 * surfaceless Mesa. An EGL texture image takes the place of a DRM panel.
 * DMA-BUF import and native fence timing require a real handheld. */
#include "../src/zycap/gpu.c"

#define CHECK(x) do { if (!(x)) { \
	fprintf(stderr, "zycap-gpu: line %d: %s (egl %x, gl %x)\n", __LINE__, #x, eglGetError(), glGetError()); \
	exit(1); \
} } while (0)

/* No physical display or capture socket in this check. */
static panel_fb input;
const panel_fb *panel_kept(int i) { return i == 0 ? &input : NULL; }
static int permission_checks;
bool source_current(const source_job *job) { (void)job; permission_checks++; return input.made != 0; }

/* No DMA buffer is mapped here. If a revoked job ever tries to read
 * pixels this check fails. Pipe ends model sync_file poll readiness. */
static void revoked(void)
{
	int fd[ZN_CAPTURE_SLOTS][2];
	source_job job;
	double elapsed;
	const uint8_t *px;

	for (int i = 0; i < ZN_CAPTURE_SLOTS; i++) {
		CHECK(pipe(fd[i]) == 0);
		G.out[i].fence = fd[i][0];
		zn_capture_submit(&G.ring, i, now_us());
	}
	CHECK(gpu_fd() == fd[0][0] && zn_capture_free(&G.ring) < 0);
	CHECK(gpu_take(&job, &elapsed, &px) && !px && !permission_checks);
	/* Complete two at once, then a superseded older one. */
	for (int i = 1; i < ZN_CAPTURE_SLOTS; i++) CHECK(write(fd[i][1], "x", 1) == 1);
	CHECK(gpu_take(&job, &elapsed, &px) && !px && permission_checks == 1);
	CHECK(gpu_fd() == fd[0][0] && zn_capture_free(&G.ring) == 1);
	CHECK(write(fd[0][1], "x", 1) == 1);
	CHECK(gpu_take(&job, &elapsed, &px) && !px && permission_checks == 1);
	CHECK(gpu_fd() == -1 && zn_capture_free(&G.ring) == 0);
	for (int i = 0; i < ZN_CAPTURE_SLOTS; i++) close(fd[i][1]);
}

/* Exercise every channel, including the least significant bits. */
static uint32_t pixel(size_t index)
{
	return (index * 0x89abcdu + 0xfedcbau) & 0xffffffu;
}

static void probe(uint32_t w, uint32_t h, bool turn)
{
	const uint32_t pw = turn ? h : w, ph = turn ? w : h;
	const EGLint attrs[] = { EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE };
	GLuint in, ext, out;
	EGLImageKHR im;
	target dst = { 0 };
	uint32_t *data = malloc((size_t)w * h * 4);

	CHECK(data && size(w, h, turn, true));
	for (size_t i = 0; i < (size_t)w * h; i++) data[i] = pixel(i) | 0xff000000u;
	glGenTextures(1, &in);
	glBindTexture(GL_TEXTURE_2D, in);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)pw, (GLsizei)ph, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
	CHECK(glGetError() == GL_NO_ERROR);
	im = G.image(G.d, G.c, EGL_GL_TEXTURE_2D_KHR, (EGLClientBuffer)(uintptr_t)in, attrs);
	CHECK(im != EGL_NO_IMAGE_KHR);
	glGenTextures(1, &ext);
	glBindTexture(GL_TEXTURE_EXTERNAL_OES, ext);
	G.target(GL_TEXTURE_EXTERNAL_OES, im);
	CHECK(glGetError() == GL_NO_ERROR);
	glGenTextures(1, &out);
	glBindTexture(GL_TEXTURE_2D, out);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)w, (GLsizei)h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glGenFramebuffers(1, &dst.fbo[0]);
	glBindFramebuffer(GL_FRAMEBUFFER, dst.fbo[0]);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, out, 0);
	CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
	draw(&dst, ext);
	CHECK(glGetError() == GL_NO_ERROR);
	glReadPixels(0, 0, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_UNSIGNED_BYTE, data);
	CHECK(glGetError() == GL_NO_ERROR);
	for (uint32_t y = 0; y < h; y++) {
		for (uint32_t x = 0; x < w; x++) {
			const uint32_t index = turn ? (ph - 1 - x) * pw + y : y * pw + x;
			CHECK(data[y * w + x] == pixel(index));
		}
	}
	printf("zycap-gpu: %ux%u, %s, %u exact RGB pixels\n", w, h, turn ? "turned" : "upright", w * h);
	free(data);
	glDeleteFramebuffers(1, &dst.fbo[0]);
	glDeleteTextures(1, &in);
	glDeleteTextures(1, &out);
	glDeleteTextures(1, &ext);
	CHECK(G.gone(G.d, im));
}

/* A real render node, native fences and the same DMA-BUF layout as a
 * panel, without opening the display or touching the user's picture. */
static void dma(void)
{
	const uint32_t w = 640, h = 480;
	CHECK(gpu_open());
	printf("zycap: %s\n", glGetString(GL_RENDERER));
	CHECK(size(w, h, false, true));
	/* The last slot is the synthetic input. Read each output before
	 * requesting another so the input is never a capture destination. */
	target *src = &G.out[ZN_CAPTURE_SLOTS - 1];
	CHECK(pages(src));
	input = (panel_fb){ .made = 1, .buf = src->buf, .w = w, .h = h, .pitch = G.pitch, .fmt = FMT_AR24 };
	const cap_slot is = { .w = w, .h = h, .fmt = CAP_XRGB8888 };
	double total = 0;
	for (int i = 0; i < 31; i++) {
		source_job job;
		const uint8_t *px;
		double ms;
		const unsigned offset = (unsigned)i * w;
		struct dma_buf_sync sync = { DMA_BUF_SYNC_WRITE | DMA_BUF_SYNC_START };
		CHECK(ioctl(src->buf, DMA_BUF_IOCTL_SYNC, &sync) == 0);
		uint32_t *map = mmap(NULL, G.len, PROT_WRITE, MAP_SHARED, src->mem, 0);
		CHECK(map != MAP_FAILED);
		for (uint32_t i = 0; i < w * h; i++) map[i] = pixel(i + offset);
		CHECK(munmap(map, G.len) == 0);
		sync.flags = DMA_BUF_SYNC_WRITE | DMA_BUF_SYNC_END;
		CHECK(ioctl(src->buf, DMA_BUF_IOCTL_SYNC, &sync) == 0);
		CHECK(gpu_submit(&input, &is, false));
		source_job *sent = gpu_submitted();
		CHECK(sent);
		sent->is = is;
		struct pollfd fd = { gpu_fd(), POLLIN, 0 };
		CHECK(fd.fd >= 0 && poll(&fd, 1, 1000) == 1);
		CHECK(gpu_take(&job, &ms, &px) && px && job.is.w == w);
		if (i) total += ms;
		for (uint32_t j = 0; j < w * h; j++)
			if (((const uint32_t *)(const void *)px)[j] != pixel(j + offset)) {
				fprintf(stderr, "frame %d, pixel %u/%u, %08x expected %08x (input %08x)\n", i, j % w, j / w,
				        ((const uint32_t *)(const void *)px)[j], pixel(j + offset), ((const uint32_t *)(const void *)src->map)[j]);
				exit(1);
			}
		CHECK(gpu_done());
	}
	printf("zycap: 30 full-size 640x480 copies, mean GPU submission to native fence %.3f ms\n", total / 30);
	gpu_close();
}

int main(int argc, char **argv)
{
	static const GLfloat corners[] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	const EGLint attrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	PFNEGLGETPLATFORMDISPLAYEXTPROC display = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");

	alarm(30);
	if (argc == 2 && !strcmp(argv[1], "--dma")) { dma(); return 0; }
	for (int i = 0; i < ZN_CAPTURE_SLOTS; i++) G.out[i] = (target){ .mem = -1, .buf = -1, .fence = -1 };
	CHECK(display);
	G.d = display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
	CHECK(G.d != EGL_NO_DISPLAY && eglInitialize(G.d, NULL, NULL));
	CHECK(eglBindAPI(EGL_OPENGL_ES_API));
	G.c = eglCreateContext(G.d, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attrs);
	CHECK(G.c != EGL_NO_CONTEXT && eglMakeCurrent(G.d, EGL_NO_SURFACE, EGL_NO_SURFACE, G.c));
	G.image = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
	G.gone = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
	G.target = (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
	CHECK(G.image && G.gone && G.target);
	glDisable(GL_DITHER);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
	glEnableVertexAttribArray(0);
	revoked();
	for (int i = 0; i < 2; i++) {
		probe(320, 240, i);
		probe(640, 480, i);
		probe(854, 480, i);
		probe(1280, 960, i);
	}
	gpu_close();
	return 0;
}
