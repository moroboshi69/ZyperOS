/* gl32-server: the 64-bit program that draws for a 32-bit port. Its window
 * is SDL2's, so it is the handheld's own way to the screen: the pvrfb
 * driver on the Brick and the Smart Pro, KMSDRM on the Smart Pro S. */
#include <SDL2/SDL.h>
#include <GLES2/gl2.h>
#include <stdio.h>
#include <stdlib.h>

#include "serve.h"

static SDL_Window   *g_win;
static SDL_GLContext g_ctx;

const char *gl32_win_name(void)
{
	const char *driver = SDL_GetCurrentVideoDriver();

	return driver ? driver : "SDL2, not open yet";
}

static bool win_try(void)
{
	/* No pad and no sound here: those are the port's */
	if (SDL_Init(SDL_INIT_VIDEO) != 0) {
		fprintf(stderr, "gl32-server: no display: %s\n", SDL_GetError());
		return false;
	}
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
	SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
	g_win = SDL_CreateWindow("gl32", 0, 0, 0, 0, SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN_DESKTOP);
	if (!g_win || !(g_ctx = SDL_GL_CreateContext(g_win))) {
		fprintf(stderr, "gl32-server: no OpenGL ES 2 window: %s\n", SDL_GetError());
		/* Not half open: a second try starts from nothing */
		if (g_win) SDL_DestroyWindow(g_win);
		g_win = NULL;
		SDL_Quit();
		return false;
	}
	return true;
}

bool gl32_win_open(int *w, int *h)
{
	if (g_win && g_ctx) { SDL_GL_GetDrawableSize(g_win, w, h); return true; }
	if (!gl32_win_tries(win_try)) return false;
	/* What the driver itself says, for a tester's log: the port is told OpenGL ES 2.0 */
	fprintf(stderr, "gl32-server: the driver: %s, %s\n", (const char *)glGetString(GL_VERSION), (const char *)glGetString(GL_RENDERER));
	SDL_ShowCursor(SDL_DISABLE);
	SDL_GL_GetDrawableSize(g_win, w, h);
	fprintf(stderr, "gl32-server: window %dx%d on %s\n", *w, *h, gl32_win_name());
	return true;
}

void gl32_win_reset(void)
{
	if (!g_win) return;
	if (g_ctx) SDL_GL_DeleteContext(g_ctx);
	if (!(g_ctx = SDL_GL_CreateContext(g_win))) fprintf(stderr, "gl32-server: no new OpenGL ES 2 context: %s\n", SDL_GetError());
}

void gl32_win_interval(int interval) { if (g_win) SDL_GL_SetSwapInterval(interval); }

void gl32_win_swap(void)
{
	if (!g_win) return;
	SDL_GL_SwapWindow(g_win);
	/* Nothing is done with events, but SDL must see them go by */
	SDL_PumpEvents();
	SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
}

void gl32_win_end(void)
{
	if (g_ctx) SDL_GL_DeleteContext(g_ctx);
	if (g_win) SDL_DestroyWindow(g_win);
	SDL_Quit();
}

int main(void)
{
	/* A port that carries gl4es names its own 32-bit libraries here for its
	 * SDL2, and this program has the port's environment: SDL2 in it must load
	 * the handheld's driver */
	unsetenv("SDL_VIDEO_GL_DRIVER");
	unsetenv("SDL_VIDEO_EGL_DRIVER");
	return gl32_serve();
}
