/* SPDX-License-Identifier: GPL-3.0-only */
/* Real SDL software render targets, no display or device. */
#include "device/rg35xxsp_still.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static int failed;
static void ok(bool pass, const char *name)
{
	printf("  %s %s\n", pass ? "ok  " : "FAIL", name);
	if (!pass) failed++;
}

static size_t untouched(const void *data, size_t n)
{
	const unsigned char *p = data;
	size_t count = 0;

	for (size_t i = 0; i < n; i++) if (p[i] == 0xa5) count++;
	return count;
}

static bool colored(const uint32_t *data, size_t count)
{
	for (size_t i = 0; i < count; i++)
		if ((data[i] & UINT32_C(0x00ffffff)) != UINT32_C(0x00112233)) return false;
	return true;
}

static bool clear_color(SDL_Renderer *ren)
{
	return SDL_SetRenderDrawColor(ren, 0x11, 0x22, 0x33, 0xff) == 0 &&
	       SDL_RenderClear(ren) == 0;
}

int main(void)
{
	SDL_Surface *surface = NULL;
	SDL_Renderer *ren = NULL;
	SDL_Texture *target = NULL;
	SDL_version ver;
	uint32_t px[16 * 12];
	SDL_Rect full = { 0, 0, 16, 12 };
	SDL_Rect cases[] = { { 3, 2, 7, 5 }, { 0, 0, 0, 0 }, { 20, 20, 2, 2 } };
	const char *names[] = { "clipped", "empty", "outside" };

	SDL_GetVersion(&ver);
	printf("rg35xxsp-still: SDL %u.%u.%u software renderer\n", ver.major, ver.minor, ver.patch);
	if (SDL_Init(SDL_INIT_VIDEO) != 0 ||
	    !(surface = SDL_CreateRGBSurfaceWithFormat(0, 16, 12, 32, SDL_PIXELFORMAT_XRGB8888)) ||
	    !(ren = SDL_CreateSoftwareRenderer(surface))) goto setup_failed;
	if (!clear_color(ren)) goto setup_failed;
	memset(px, 0xa5, sizeof px);
	ok(rg35xxsp_still_read(ren, NULL, 16, 12, px, sizeof px) && colored(px, 16 * 12),
	   "full default target: every pixel read");
	for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
		if (SDL_RenderSetViewport(ren, &cases[i]) != 0) goto setup_failed;
		memset(px, 0xa5, sizeof px);
		int raw = SDL_RenderReadPixels(ren, &full, SDL_PIXELFORMAT_XRGB8888, px, 16 * 4);
		size_t missing = untouched(px, sizeof px);
		printf("  raw %s: rc=%d, sentinel bytes=%zu/%zu\n", names[i], raw, missing, sizeof px);
		/* A newer SDL might reject a partial read itself. The guard must
		 * refuse it either way, before the caller could publish the still. */
		memset(px, 0xa5, sizeof px);
		ok(!rg35xxsp_still_read(ren, NULL, 16, 12, px, sizeof px) &&
		   untouched(px, sizeof px) == sizeof px, names[i]);
	}
	if (SDL_RenderSetViewport(ren, NULL) != 0 || SDL_RenderSetScale(ren, 2.0f, 2.0f) != 0)
		goto setup_failed;
	memset(px, 0xa5, sizeof px);
	ok(!rg35xxsp_still_read(ren, NULL, 16, 12, px, sizeof px) &&
	   untouched(px, sizeof px) == sizeof px, "non-unit scale refused");
	if (SDL_RenderSetScale(ren, 1.0f, 1.0f) != 0 || SDL_RenderSetViewport(ren, NULL) != 0)
		goto setup_failed;
	ok(!rg35xxsp_still_read(ren, NULL, 12, 16, px, sizeof px), "wrong raster dimensions refused");
	ok(!rg35xxsp_still_read(ren, NULL, 16, 12, px, sizeof px - 4), "short buffer refused");

	/* A portrait texture has the same area as the landscape default target,
	 * so size and identity cannot be inferred from the byte count. */
	if (!(target = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_TARGET, 12, 16)) ||
	    SDL_SetRenderTarget(ren, target) != 0 || !clear_color(ren)) goto setup_failed;
	memset(px, 0xa5, sizeof px);
	ok(!rg35xxsp_still_read(ren, NULL, 12, 16, px, sizeof px), "wrong target refused");
	ok(rg35xxsp_still_read(ren, target, 12, 16, px, sizeof px) && colored(px, 12 * 16),
	   "full portrait texture: every pixel read");
	if (SDL_RenderSetViewport(ren, &(SDL_Rect){ 1, 1, 3, 4 }) != 0) goto setup_failed;
	ok(!rg35xxsp_still_read(ren, target, 12, 16, px, sizeof px), "clipped texture refused");
	if (SDL_SetRenderTarget(ren, NULL) != 0 || !clear_color(ren)) goto setup_failed;
	ok(rg35xxsp_still_read(ren, NULL, 16, 12, px, sizeof px) && colored(px, 16 * 12),
	   "default target still works after the texture");
	goto done;
setup_failed:
	fprintf(stderr, "SDL setup: %s\n", SDL_GetError());
	failed++;
done:
	if (target) SDL_DestroyTexture(target);
	if (ren) SDL_DestroyRenderer(ren);
	if (surface) SDL_FreeSurface(surface);
	SDL_Quit();
	printf("rg35xxsp-still: %d failed\n", failed);
	return failed != 0;
}
