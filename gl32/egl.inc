/* EGL 1.4 for the 32-bit side: one display, one config (8888, depth 24,
 * stencil 8), one OpenGL ES 2 context, one window over the whole screen.
 * The server has the real window and context from eglInitialize on; what
 * is here keeps the names a port holds and answers its questions. The
 * library is one file under two names, libEGL.so.1 and libGLESv2.so.2.
 * Types and values as in Khronos's EGL/egl.h. */

typedef int32_t EGLint;
typedef unsigned int EGLBoolean, EGLenum;
typedef void *EGLDisplay, *EGLConfig, *EGLSurface, *EGLContext, *EGLNativeDisplayType, *EGLNativeWindowType, *EGLNativePixmapType;
typedef void (*gl32_egl_proc)(void);

enum {
	EGL_SUCCESS = 0x3000, EGL_NOT_INITIALIZED, EGL_BAD_ACCESS, EGL_BAD_ALLOC, EGL_BAD_ATTRIBUTE, EGL_BAD_CONFIG,
	EGL_BAD_CONTEXT, EGL_BAD_CURRENT_SURFACE, EGL_BAD_DISPLAY, EGL_BAD_MATCH, EGL_BAD_NATIVE_PIXMAP,
	EGL_BAD_NATIVE_WINDOW, EGL_BAD_PARAMETER, EGL_BAD_SURFACE,
	EGL_BUFFER_SIZE = 0x3020, EGL_ALPHA_SIZE, EGL_BLUE_SIZE, EGL_GREEN_SIZE, EGL_RED_SIZE, EGL_DEPTH_SIZE,
	EGL_STENCIL_SIZE, EGL_CONFIG_CAVEAT, EGL_CONFIG_ID, EGL_LEVEL, EGL_MAX_PBUFFER_HEIGHT, EGL_MAX_PBUFFER_PIXELS,
	EGL_MAX_PBUFFER_WIDTH, EGL_NATIVE_RENDERABLE, EGL_NATIVE_VISUAL_ID, EGL_NATIVE_VISUAL_TYPE,
	EGL_SAMPLES = 0x3031, EGL_SAMPLE_BUFFERS, EGL_SURFACE_TYPE, EGL_TRANSPARENT_TYPE,
	EGL_NONE = 0x3038, EGL_BIND_TO_TEXTURE_RGB, EGL_BIND_TO_TEXTURE_RGBA, EGL_MIN_SWAP_INTERVAL,
	EGL_MAX_SWAP_INTERVAL, EGL_LUMINANCE_SIZE, EGL_ALPHA_MASK_SIZE, EGL_COLOR_BUFFER_TYPE, EGL_RENDERABLE_TYPE,
	EGL_CONFORMANT = 0x3042,
	EGL_VENDOR = 0x3053, EGL_VERSION, EGL_EXTENSIONS, EGL_HEIGHT, EGL_WIDTH,
	EGL_DRAW = 0x3059, EGL_READ,
	EGL_BACK_BUFFER = 0x3084, EGL_RENDER_BUFFER = 0x3086, EGL_CLIENT_APIS = 0x308D, EGL_RGB_BUFFER,
	EGL_CONTEXT_CLIENT_TYPE = 0x3097, EGL_CONTEXT_CLIENT_VERSION, EGL_OPENGL_ES_API = 0x30A0,
	EGL_SWAP_BEHAVIOR = 0x3093, EGL_BUFFER_DESTROYED = 0x3095,
};
#define EGL_WINDOW_BIT      4
#define EGL_OPENGL_ES2_BIT  4
#define EGL_DONT_CARE       (-1)

/* The names a port holds: places in this library, never looked into */
static char e_display, e_config, e_surface, e_context;
#define THE_DISPLAY ((EGLDisplay)&e_display)
#define THE_CONFIG  ((EGLConfig)&e_config)
#define THE_SURFACE ((EGLSurface)&e_surface)
#define THE_CONTEXT ((EGLContext)&e_context)

static EGLint e_error = EGL_SUCCESS;
static bool   e_ready, e_has_surface, e_has_context, e_current;
static GLint  e_size[2];

static EGLBoolean e_fail(EGLint error) { e_error = error; return 0; }
static EGLBoolean e_ok(void) { e_error = EGL_SUCCESS; return 1; }
static bool e_check(EGLDisplay dpy)
{
	if (dpy != THE_DISPLAY) { e_error = EGL_BAD_DISPLAY; return false; }
	if (!e_ready) { e_error = EGL_NOT_INITIALIZED; return false; }
	return true;
}

/* The context ends: the server makes a new one in its place and both sides
 * forget what they kept, so the port's next context is a new one's, with
 * nothing bound. Without this the next one got the old one's state, and a
 * pointer given with "no buffer bound" went out as an offset into the old
 * one's buffer. */
static void e_context_gone(void)
{
	gl32_send_gl32WinReset();
	gl32_forget();
}

GL32_API EGLint eglGetError(void) { EGLint e = e_error; e_error = EGL_SUCCESS; return e; }
GL32_API EGLDisplay eglGetDisplay(EGLNativeDisplayType native) { (void)native; return THE_DISPLAY; }

GL32_API EGLBoolean eglInitialize(EGLDisplay dpy, EGLint *major, EGLint *minor)
{
	if (dpy != THE_DISPLAY) return e_fail(EGL_BAD_DISPLAY);
	if (!e_ready) {
		if (gl32_connect() != 0 || gl32_send_gl32WinOpen(e_size) != 1) {
			fprintf(stderr, "gl32: the drawing server has no window; this port has no graphics\n");
			return e_fail(EGL_NOT_INITIALIZED);
		}
		e_ready = true;
	}
	if (major) *major = 1;
	if (minor) *minor = 4;
	return e_ok();
}

/* The server and its window stay until the port ends: a port may ask again */
GL32_API EGLBoolean eglTerminate(EGLDisplay dpy)
{
	if (dpy != THE_DISPLAY) return e_fail(EGL_BAD_DISPLAY);
	if (e_ready && e_has_context) e_context_gone();
	e_has_surface = e_has_context = e_current = false;
	return e_ok();
}

GL32_API const char *eglQueryString(EGLDisplay dpy, EGLint name)
{
	if (!e_check(dpy)) return NULL;
	e_error = EGL_SUCCESS;
	switch (name) {
	case EGL_VENDOR: return "ZyperOS";
	case EGL_VERSION: return "1.4 gl32";
	case EGL_EXTENSIONS: return "";
	case EGL_CLIENT_APIS: return "OpenGL_ES";
	}
	e_error = EGL_BAD_PARAMETER;
	return NULL;
}

/* The one config's value for `attribute`; false for a name that is none */
static bool e_value(EGLint attribute, EGLint *value)
{
	switch (attribute) {
	case EGL_BUFFER_SIZE: *value = 32; break;
	case EGL_RED_SIZE: case EGL_GREEN_SIZE: case EGL_BLUE_SIZE: case EGL_ALPHA_SIZE: case EGL_STENCIL_SIZE: *value = 8; break;
	case EGL_DEPTH_SIZE: *value = 24; break;
	case EGL_CONFIG_CAVEAT: case EGL_TRANSPARENT_TYPE: *value = EGL_NONE; break;
	case EGL_CONFIG_ID: *value = 1; break;
	case EGL_MAX_SWAP_INTERVAL: *value = 1; break;
	case EGL_LEVEL: case EGL_SAMPLES: case EGL_SAMPLE_BUFFERS: case EGL_LUMINANCE_SIZE: case EGL_ALPHA_MASK_SIZE:
	case EGL_NATIVE_VISUAL_ID: case EGL_NATIVE_VISUAL_TYPE: case EGL_NATIVE_RENDERABLE: case EGL_MIN_SWAP_INTERVAL:
	case EGL_BIND_TO_TEXTURE_RGB: case EGL_BIND_TO_TEXTURE_RGBA: case EGL_MAX_PBUFFER_WIDTH:
	case EGL_MAX_PBUFFER_HEIGHT: case EGL_MAX_PBUFFER_PIXELS: *value = 0; break;
	case EGL_SURFACE_TYPE: *value = EGL_WINDOW_BIT; break;
	case EGL_COLOR_BUFFER_TYPE: *value = EGL_RGB_BUFFER; break;
	case EGL_RENDERABLE_TYPE: case EGL_CONFORMANT: *value = EGL_OPENGL_ES2_BIT; break;
	default: return false;
	}
	return true;
}

GL32_API EGLBoolean eglGetConfigAttrib(EGLDisplay dpy, EGLConfig config, EGLint attribute, EGLint *value)
{
	if (!e_check(dpy)) return 0;
	if (config != THE_CONFIG) return e_fail(EGL_BAD_CONFIG);
	if (!value || !e_value(attribute, value)) return e_fail(EGL_BAD_ATTRIBUTE);
	return e_ok();
}

GL32_API EGLBoolean eglGetConfigs(EGLDisplay dpy, EGLConfig *configs, EGLint config_size, EGLint *num_config)
{
	if (!e_check(dpy)) return 0;
	if (!num_config) return e_fail(EGL_BAD_PARAMETER);
	*num_config = configs && config_size < 1 ? 0 : 1;
	if (configs && config_size >= 1) configs[0] = THE_CONFIG;
	return e_ok();
}

/* The one config fits when it has at least what is asked for; a bit mask
 * must be all in it; a fixed choice must be the same */
GL32_API EGLBoolean eglChooseConfig(EGLDisplay dpy, const EGLint *attrib_list, EGLConfig *configs, EGLint config_size, EGLint *num_config)
{
	bool fits = true;

	if (!e_check(dpy)) return 0;
	if (!num_config) return e_fail(EGL_BAD_PARAMETER);
	for (; attrib_list && attrib_list[0] != EGL_NONE; attrib_list += 2) {
		EGLint want = attrib_list[1], have;

		if (!e_value(attrib_list[0], &have)) return e_fail(EGL_BAD_ATTRIBUTE);
		if (want == EGL_DONT_CARE) continue;
		switch (attrib_list[0]) {
		case EGL_SURFACE_TYPE: case EGL_RENDERABLE_TYPE: case EGL_CONFORMANT: fits = fits && (want & ~have) == 0; break;
		case EGL_CONFIG_CAVEAT: case EGL_TRANSPARENT_TYPE: case EGL_COLOR_BUFFER_TYPE: case EGL_LEVEL: case EGL_CONFIG_ID:
		case EGL_NATIVE_RENDERABLE: case EGL_BIND_TO_TEXTURE_RGB: case EGL_BIND_TO_TEXTURE_RGBA:
			fits = fits && want == have; break;
		case EGL_MAX_SWAP_INTERVAL: case EGL_MIN_SWAP_INTERVAL: case EGL_NATIVE_VISUAL_TYPE: case EGL_NATIVE_VISUAL_ID:
		case EGL_MAX_PBUFFER_WIDTH: case EGL_MAX_PBUFFER_HEIGHT: case EGL_MAX_PBUFFER_PIXELS: break;
		default: fits = fits && want <= have;
		}
	}
	*num_config = fits && !(configs && config_size < 1) ? 1 : 0;
	if (fits && configs && config_size >= 1) configs[0] = THE_CONFIG;
	return e_ok();
}

GL32_API EGLSurface eglCreateWindowSurface(EGLDisplay dpy, EGLConfig config, EGLNativeWindowType win, const EGLint *attrib_list)
{
	(void)win; (void)attrib_list;
	if (!e_check(dpy)) return NULL;
	if (config != THE_CONFIG) { e_error = EGL_BAD_CONFIG; return NULL; }
	/* The screen has one window */
	if (e_has_surface) { e_error = EGL_BAD_ALLOC; return NULL; }
	e_has_surface = true;
	e_error = EGL_SUCCESS;
	return THE_SURFACE;
}

/* Drawing that is not shown: not in the first version; a port's own frame
 * buffer objects work */
GL32_API EGLSurface eglCreatePbufferSurface(EGLDisplay dpy, EGLConfig config, const EGLint *attrib_list)
{
	(void)config; (void)attrib_list;
	if (e_check(dpy)) e_error = EGL_BAD_MATCH;
	return NULL;
}

GL32_API EGLSurface eglCreatePixmapSurface(EGLDisplay dpy, EGLConfig config, EGLNativePixmapType pixmap, const EGLint *attrib_list)
{
	(void)config; (void)pixmap; (void)attrib_list;
	if (e_check(dpy)) e_error = EGL_BAD_MATCH;
	return NULL;
}

GL32_API EGLBoolean eglDestroySurface(EGLDisplay dpy, EGLSurface surface)
{
	if (!e_check(dpy)) return 0;
	if (surface != THE_SURFACE || !e_has_surface) return e_fail(EGL_BAD_SURFACE);
	e_has_surface = false;
	return e_ok();
}

GL32_API EGLBoolean eglQuerySurface(EGLDisplay dpy, EGLSurface surface, EGLint attribute, EGLint *value)
{
	if (!e_check(dpy)) return 0;
	if (surface != THE_SURFACE || !e_has_surface) return e_fail(EGL_BAD_SURFACE);
	if (!value) return e_fail(EGL_BAD_PARAMETER);
	switch (attribute) {
	case EGL_WIDTH: *value = e_size[0]; break;
	case EGL_HEIGHT: *value = e_size[1]; break;
	case EGL_CONFIG_ID: *value = 1; break;
	case EGL_RENDER_BUFFER: *value = EGL_BACK_BUFFER; break;
	case EGL_SWAP_BEHAVIOR: *value = EGL_BUFFER_DESTROYED; break;
	default: return e_fail(EGL_BAD_ATTRIBUTE);
	}
	return e_ok();
}

GL32_API EGLBoolean eglSurfaceAttrib(EGLDisplay dpy, EGLSurface surface, EGLint attribute, EGLint value)
{
	(void)attribute; (void)value;
	if (!e_check(dpy)) return 0;
	if (surface != THE_SURFACE) return e_fail(EGL_BAD_SURFACE);
	return e_ok();
}

GL32_API EGLBoolean eglBindAPI(EGLenum api) { return api == EGL_OPENGL_ES_API ? e_ok() : e_fail(EGL_BAD_PARAMETER); }
GL32_API EGLenum eglQueryAPI(void) { return EGL_OPENGL_ES_API; }

GL32_API EGLContext eglCreateContext(EGLDisplay dpy, EGLConfig config, EGLContext share_context, const EGLint *attrib_list)
{
	EGLint version = 1;

	if (!e_check(dpy)) return NULL;
	if (config != THE_CONFIG) { e_error = EGL_BAD_CONFIG; return NULL; }
	for (; attrib_list && attrib_list[0] != EGL_NONE; attrib_list += 2)
		if (attrib_list[0] == EGL_CONTEXT_CLIENT_VERSION) version = attrib_list[1];
	/* OpenGL ES 2 only: the driver behind may know more, the forwarder does not */
	if (version != 2) { e_error = EGL_BAD_MATCH; return NULL; }
	/* One context in the first version: a second one, or a shared one, is not there */
	if (e_has_context || share_context) {
		fprintf(stderr, "gl32: this port asks for a second OpenGL context, which is not there yet\n");
		e_error = EGL_BAD_ALLOC;
		return NULL;
	}
	e_has_context = true;
	e_error = EGL_SUCCESS;
	return THE_CONTEXT;
}

GL32_API EGLBoolean eglDestroyContext(EGLDisplay dpy, EGLContext ctx)
{
	if (!e_check(dpy)) return 0;
	if (ctx != THE_CONTEXT || !e_has_context) return e_fail(EGL_BAD_CONTEXT);
	e_context_gone();
	e_has_context = e_current = false;
	return e_ok();
}

GL32_API EGLBoolean eglMakeCurrent(EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext ctx)
{
	if (dpy != THE_DISPLAY) return e_fail(EGL_BAD_DISPLAY);
	if (!ctx && !draw && !read) { e_current = false; return e_ok(); }
	if (!e_ready) return e_fail(EGL_NOT_INITIALIZED);
	if (ctx != THE_CONTEXT || !e_has_context) return e_fail(EGL_BAD_CONTEXT);
	if (draw != THE_SURFACE || read != THE_SURFACE || !e_has_surface) return e_fail(EGL_BAD_SURFACE);
	e_current = true;
	return e_ok();
}

GL32_API EGLContext eglGetCurrentContext(void) { return e_current ? THE_CONTEXT : NULL; }
GL32_API EGLDisplay eglGetCurrentDisplay(void) { return e_current ? THE_DISPLAY : NULL; }
GL32_API EGLSurface eglGetCurrentSurface(EGLint readdraw) { (void)readdraw; return e_current ? THE_SURFACE : NULL; }

GL32_API EGLBoolean eglQueryContext(EGLDisplay dpy, EGLContext ctx, EGLint attribute, EGLint *value)
{
	if (!e_check(dpy)) return 0;
	if (ctx != THE_CONTEXT || !e_has_context) return e_fail(EGL_BAD_CONTEXT);
	if (!value) return e_fail(EGL_BAD_PARAMETER);
	switch (attribute) {
	case EGL_CONFIG_ID: *value = 1; break;
	case EGL_CONTEXT_CLIENT_TYPE: *value = EGL_OPENGL_ES_API; break;
	case EGL_CONTEXT_CLIENT_VERSION: *value = 2; break;
	case EGL_RENDER_BUFFER: *value = EGL_BACK_BUFFER; break;
	default: return e_fail(EGL_BAD_ATTRIBUTE);
	}
	return e_ok();
}

/* The frame is shown. The call waits for the server's swap, so a port
 * cannot run frames ahead of the screen. */
GL32_API EGLBoolean eglSwapBuffers(EGLDisplay dpy, EGLSurface surface)
{
	if (!e_check(dpy)) return 0;
	if (surface != THE_SURFACE || !e_has_surface) return e_fail(EGL_BAD_SURFACE);
	gl32_send_gl32Swap();
	return e_ok();
}

GL32_API EGLBoolean eglSwapInterval(EGLDisplay dpy, EGLint interval)
{
	if (!e_check(dpy)) return 0;
	gl32_send_gl32WinInterval(interval < 0 ? 0 : interval > 1 ? 1 : interval);
	return e_ok();
}

GL32_API EGLBoolean eglWaitClient(void) { if (e_current) glFinish(); return e_ok(); }
GL32_API EGLBoolean eglWaitGL(void) { return eglWaitClient(); }
GL32_API EGLBoolean eglWaitNative(EGLint engine) { (void)engine; return e_ok(); }
GL32_API EGLBoolean eglReleaseThread(void) { e_current = false; return e_ok(); }
GL32_API EGLBoolean eglCopyBuffers(EGLDisplay dpy, EGLSurface surface, EGLNativePixmapType target)
{
	(void)dpy; (void)surface; (void)target;
	return e_fail(EGL_BAD_NATIVE_PIXMAP);
}
GL32_API EGLBoolean eglBindTexImage(EGLDisplay dpy, EGLSurface surface, EGLint buffer) { (void)dpy; (void)surface; (void)buffer; return e_fail(EGL_BAD_SURFACE); }
GL32_API EGLBoolean eglReleaseTexImage(EGLDisplay dpy, EGLSurface surface, EGLint buffer) { (void)dpy; (void)surface; (void)buffer; return e_fail(EGL_BAD_SURFACE); }

/* A function by its name: only what this library itself has */
GL32_API gl32_egl_proc eglGetProcAddress(const char *procname)
{
	Dl_info mine;
	void   *self, *found;

	if (!procname || (strncmp(procname, "gl", 2) != 0 && strncmp(procname, "egl", 3) != 0)) return NULL;
	/* In this library itself, by its own file: a port that loaded another
	 * library with these names first (its gl4es) must get ours here */
	if (!dladdr((void *)(uintptr_t)eglGetError, &mine) || !mine.dli_fname) return NULL;
	if (!(self = dlopen(mine.dli_fname, RTLD_LAZY | RTLD_NOLOAD))) return NULL;
	found = dlsym(self, procname);
	dlclose(self);
	return (gl32_egl_proc)(uintptr_t)found;
}

/* For SDL2's gl32 video driver: the screen's size, which is the server's
 * window's. It starts the server. 1, or 0 when there is no window. */
GL32_API int gl32_screen(int *w, int *h)
{
	if (!eglInitialize(THE_DISPLAY, NULL, NULL)) return 0;
	*w = e_size[0];
	*h = e_size[1];
	return 1;
}
