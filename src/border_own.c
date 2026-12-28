/* SPDX-License-Identifier: GPL-3.0-only */
/* Your Own border's picture. See src/border_own.h. */
#include "border_own.h"

#include <SDL_image.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

SDL_Surface *border_own_surface(const char *png, int w, int h)
{
	SDL_Surface *raw = png ? IMG_Load(png) : NULL, *src, *dst;
	int cx, cy, cw, ch, x, y;

	if (!raw || w <= 0 || h <= 0) { if (raw) SDL_FreeSurface(raw); return NULL; }
	src = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0);
	SDL_FreeSurface(raw);
	if (!src) return NULL;
	dst = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!dst) { SDL_FreeSurface(src); return NULL; }
	/* The picture's middle in the surface's shape, never stretched out of
	 * its own: a 16:9 overlay made for another handheld loses its sides */
	if ((long)src->w * h > (long)src->h * w) {
		ch = src->h;
		cw = (int)((long)src->h * w / h);
	} else {
		cw = src->w;
		ch = (int)((long)src->w * h / w);
	}
	cx = (src->w - cw) / 2;
	cy = (src->h - ch) / 2;
	/* Bilinear, each channel, alpha made opaque over black (a transparent
	 * window in an overlay is where the game goes, under it here) */
	for (y = 0; y < h; y++) {
		Uint32 *drow = (Uint32 *)((Uint8 *)dst->pixels + (size_t)y * dst->pitch);
		const float fy = cy + ((float)y + 0.5f) * ch / h - 0.5f;
		const int y0 = fy < 0 ? 0 : (int)fy, y1 = y0 + 1 < src->h ? y0 + 1 : src->h - 1;
		const float ty = fy < 0 ? 0 : fy - y0;
		const Uint32 *r0 = (const Uint32 *)((const Uint8 *)src->pixels + (size_t)y0 * src->pitch);
		const Uint32 *r1 = (const Uint32 *)((const Uint8 *)src->pixels + (size_t)y1 * src->pitch);

		for (x = 0; x < w; x++) {
			const float fx = cx + ((float)x + 0.5f) * cw / w - 0.5f;
			const int x0 = fx < 0 ? 0 : (int)fx, x1 = x0 + 1 < src->w ? x0 + 1 : src->w - 1;
			const float tx = fx < 0 ? 0 : fx - x0;
			const Uint32 p[4] = { r0[x0], r0[x1], r1[x0], r1[x1] };
			float c[3] = { 0, 0, 0 };
			int k, sh;

			for (k = 0, sh = 16; k < 3; k++, sh -= 8) {
				/* each texel times its own alpha: straight alpha over black */
				float v[4];
				int q;

				for (q = 0; q < 4; q++)
					v[q] = (float)((p[q] >> sh) & 255) * (float)(p[q] >> 24) / 255.0f;
				c[k] = (v[0] + (v[1] - v[0]) * tx) * (1 - ty) + (v[2] + (v[3] - v[2]) * tx) * ty;
			}
			drow[x] = 0xff000000u | ((Uint32)(c[0] + .5f) << 16) | ((Uint32)(c[1] + .5f) << 8) |
			          (Uint32)(c[2] + .5f);
		}
	}
	SDL_FreeSurface(src);
	return dst;
}

/* A surface as DTOV: "DTOV", width, height (16-bit LE), then BGRA rows */
bool border_write_dtov(SDL_Surface *s, const char *path)
{
	FILE *f = fopen(path, "wb");
	unsigned char hdr[8] = { 'D', 'T', 'O', 'V', (unsigned char)s->w, (unsigned char)(s->w >> 8),
	                         (unsigned char)s->h, (unsigned char)(s->h >> 8) };
	bool ok;
	int y;

	if (!f) return false;
	ok = fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr;
	/* ARGB8888 in memory on a little-endian CPU is B, G, R, A: DTOV's */
	for (y = 0; ok && y < s->h; y++)
		ok = fwrite((const Uint8 *)s->pixels + (size_t)y * s->pitch, 4, (size_t)s->w, f) == (size_t)s->w;
	/* On the card before anyone is told that it is there: a key beside it
	 * (border_own_made_put) says that every row is */
	ok = ok && fflush(f) == 0 && fsync(fileno(f)) == 0;
	return fclose(f) == 0 && ok;
}

void border_own_key(const char *file, int w, int h, char *key, size_t n)
{
	struct stat st;

	/* MADE_AS with it: a made file is of the picture as this code made it */
	if (stat(file, &st) == 0)
		snprintf(key, n, "%s?%lld.%lld.%dx%d.%d", file, (long long)st.st_size, (long long)st.st_mtime, w, h, BORDER_OWN_MADE_AS);
	else snprintf(key, n, "%s", file);
}

/* The made file's key is in "<made>.of", written after the picture and taken
 * away before it: a cut between the two leaves a picture nobody trusts */
static void of_path(const char *made, char *out, size_t n) { snprintf(out, n, "%s.of", made); }

bool border_own_made_is(const char *made, const char *key)
{
	char of[1700], was[1700] = "";
	unsigned char hdr[8];
	struct stat st;
	FILE *f;
	bool ok;

	of_path(made, of, sizeof of);
	if (!(f = fopen(of, "rb"))) return false;
	was[fread(was, 1, sizeof was - 1, f)] = 0;
	fclose(f);
	if (strcmp(was, key) || !(f = fopen(made, "rb"))) return false;
	/* Whole: its head's size is its file's */
	ok = fread(hdr, 1, sizeof hdr, f) == sizeof hdr && !memcmp(hdr, "DTOV", 4) && fstat(fileno(f), &st) == 0 &&
	     (long long)st.st_size == 8 + 4LL * (hdr[4] | hdr[5] << 8) * (hdr[6] | hdr[7] << 8);
	fclose(f);
	return ok;
}

/* The folders of `path`, made */
static void dirs_of(const char *path)
{
	char p[1700];

	snprintf(p, sizeof p, "%s", path);
	for (char *s = p + 1; (s = strchr(s, '/')); s++) {
		*s = 0;
		mkdir(p, 0777);
		*s = '/';
	}
}

static bool put_text(const char *path, const char *text)
{
	FILE *f = fopen(path, "wb");
	bool ok;

	if (!f) return false;
	ok = fputs(text, f) >= 0 && fflush(f) == 0 && fsync(fileno(f)) == 0;
	return fclose(f) == 0 && ok;
}

bool border_own_made_put(SDL_Surface *s, const char *made, const char *key)
{
	char of[1700], part[1700];

	of_path(made, of, sizeof of);
	snprintf(part, sizeof part, "%s.part", made);
	dirs_of(made);
	unlink(of);
	/* One that did not go on leaves nothing: the picture from before has no
	 * key any more, and would only take the card's room */
	if (!border_write_dtov(s, part) || rename(part, made) != 0) {
		unlink(part);
		unlink(made);
		return false;
	}
	snprintf(part, sizeof part, "%s.part", of);
	if (!put_text(part, key) || rename(part, of) != 0) {
		unlink(part);
		unlink(made);
		return false;
	}
	return true;
}

SDL_Surface *border_own_kept(const char *file, int w, int h, char *key, size_t n)
{
	static SDL_Surface *kept;
	static char of[1600];

	border_own_key(file, w, h, key, n);
	if (kept && !strcmp(of, key)) return kept;
	if (kept) SDL_FreeSurface(kept);
	kept = border_own_surface(file, w, h);
	snprintf(of, sizeof of, "%s", kept ? key : "");
	return kept;
}
