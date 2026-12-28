/* SPDX-License-Identifier: MIT */
/* Pictures: a PNG, a JPEG or a BMP, from its bytes to pixels (image.c makes
 * the texture an app draws from them). Nothing here touches SDL, so the
 * check that opens thousands of damaged pictures builds this file alone.
 *
 * The decoder is stb_image (third_party/stb_image.h, Sean Barrett's, public
 * domain or MIT: third_party/stb_image-LICENSE.txt), built here with its
 * PNG, JPEG and BMP readers alone and with no file reading of its own, its
 * names kept inside this file. A JPEG may be baseline or progressive.
 *
 * A picture is somebody else's file, so every size is checked before
 * anything is decoded: the header's width and height are read first, and a
 * picture over ZY_IMAGE_SIDE pixels a side or over ZY_IMAGE_PIXELS in all
 * is refused there, as is one whose bytes are not a picture. A file cut
 * short or changed gives NULL with zy_error set, as any other failure does.
 *
 * A picture larger than the app asked for is made smaller as it is opened,
 * each pixel the mean of the box of pixels it stands for (weighted by how
 * solid each is, so a clear pixel's color does not leak into its
 * neighbors), and only the small one is kept. The box is filled a row of
 * the picture at a time, so the whole picture in color is never in memory
 * where the decoder can give it by rows.
 *
 * What a picture costs while it is opened, beside the small one kept, for a
 * photo of 4000 x 3000:
 *
 *   JPEG, baseline   18 MB: the decoder's own planes (brightness whole, the
 *                    two colors a quarter each, as cameras write them), and
 *                    one row in color at a time, by this file's own loop
 *                    over stb_image's row functions (jpeg_rows)
 *   JPEG, progressive
 *                    54 MB: the same planes and, until they are filled, the
 *                    file's coefficients beside them, 16 bits each, which
 *                    stb_image keeps for the whole picture; it has no way
 *                    to decode one by parts
 *   PNG              about twice its pixels (72 MB in color): stb_image
 *                    inflates the whole of it and then undoes its filters
 *                    into a second copy
 *   BMP              its pixels once (36 MB)
 *
 * A file is read through the decoder as it goes, never whole into memory.
 *
 * And the decoder's memory has a limit a picture, worked out from its
 * header before it is decoded. A header is a few bytes anyone can write: a
 * PNG that says 1 x 1 can carry data that inflates to hundreds of megabytes,
 * and stb_image grows its buffer for as long as data comes. So every block
 * stb_image asks for goes through this file (STBI_MALLOC and its fellows,
 * below, with the header unchanged) and is counted against what a picture of
 * that width, height, channels and depth can need at the most: its
 * compressed bytes held once, twice over as their buffer doubles; its
 * inflated rows with a filter byte each, twice where an interlaced picture's
 * passes make them longer than the first guess; the picture itself and one
 * pass of it; a palette's picture in color; a JPEG's planes and
 * coefficients. A block past that is refused, stb_image takes it for no
 * memory and stops, and the picture is refused in words. A good picture
 * stays under its limit, whatever its kind: the check counts each one's.
 *
 * The count is a thread's own. The library is one thread's (zyper.h), so
 * one picture is decoded at a time; were two threads to decode at once,
 * neither would count the other's blocks. */
#include "internal.h"

#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ZY_IMAGE_SIDE   8192
#define ZY_IMAGE_PIXELS 64000000L

/* ---- The decoder's memory ---- */

/* What the decoder holds now for the picture it is at, the most it held,
 * and the most it may */
static _Thread_local struct {
	size_t most, held, peak;
	bool   refused;        /* a block was asked for past the most */
} room;

/* In front of every block: its size, in a place as wide as any type's
 * alignment, so the block after it is aligned as malloc's own */
union block {
	size_t      size;
	max_align_t align;
};

static void *room_take(size_t n)
{
	union block *b;

	if (n > room.most || room.held > room.most - n) {
		room.refused = true;
		return NULL;
	}
	if (!(b = malloc(sizeof *b + n))) return NULL;
	b->size = n;
	room.held += n;
	if (room.held > room.peak) room.peak = room.held;
	return b + 1;
}

static void room_give(void *p)
{
	union block *b = p;

	if (!p) return;
	b--;
	room.held -= b->size;
	free(b);
}

static void *room_grow(void *p, size_t n)
{
	union block *b = p, *to;

	if (!p) return room_take(n);
	b--;
	if (n > b->size && (n - b->size > room.most || room.held > room.most - (n - b->size))) {
		/* The block stays as it was: its owner frees it as it stops */
		room.refused = true;
		return NULL;
	}
	if (!(to = realloc(b, sizeof *to + n))) return NULL;
	room.held = room.held - to->size + n;
	to->size = n;
	if (room.held > room.peak) room.peak = room.held;
	return to + 1;
}

/* A new picture, or a look at one's header: nothing held, `most` allowed */
static void room_set(size_t most)
{
	room.most = most;
	room.held = room.peak = 0;
	room.refused = false;
}

void zy__image_memory(size_t *most, size_t *peak, size_t *held)
{
	if (most) *most = room.most;
	if (peak) *peak = room.peak;
	if (held) *held = room.held;
}

#define STBI_MALLOC(n)               room_take(n)
#define STBI_REALLOC_SIZED(p, was, n) room_grow(p, n)
#define STBI_FREE(p)                 room_give(p)

/* stb_image, as this library uses it. Its functions are static, so an app
 * that carries its own copy links beside this one, and the ones this file
 * does not call are left out by the compiler; that it says so for another
 * project's file is no news here. */
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
/* Said here too: its GIF call is declared before it works out from the
 * lines above that there is none */
#define STBI_NO_GIF
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS ZY_IMAGE_SIDE
/* Its own checks of itself end the program where they fail: a damaged
 * picture is an answer here, never an end */
#define STBI_ASSERT(x) ((void)0)
/* Its arithmetic. A JPEG's inverse transform adds and multiplies numbers
 * the file chooses, and a damaged file chooses ones whose sums do not fit
 * their type: in its vector code (NEON here, SSE2 on a PC) 16 bits wrap, as
 * those instructions are made to, and in its plain C an int overflows, which
 * the language leaves undefined (stbi__idct_block's second pass; what it
 * makes is held to 0..255 as it is stored, and is no index of anything).
 * So this library is built with -fwrapv, on a computer and on a handheld
 * (its Makefile, mk/cross.mk): signed arithmetic wraps by definition, the
 * same in both codes, and a damaged picture's wrong pixels are only that.
 *
 * ZY_DECODE_PLAIN builds the plain C alone, as a machine with neither kind
 * of vector has it. The check opens its damaged pictures both ways, so the
 * code no handheld runs is held too. */
#ifdef ZY_DECODE_PLAIN
#define STBI_NO_SIMD
#elif defined(__ARM_NEON) || defined(__ARM_NEON__)
#define STBI_NEON
#endif
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "third_party/stb_image.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

/* ---- Where the bytes come from ---- */

/* A picture's bytes: in memory, or a file read as the decoder asks */
struct source {
	const unsigned char *bytes;
	size_t               n;
	FILE                *file;
};

static int file_read(void *user, char *data, int size)
{
	return (int)fread(data, 1, (size_t)size, user);
}

static void file_skip(void *user, int n)
{
	fseek(user, n, SEEK_CUR);
}

static int file_eof(void *user)
{
	return feof((FILE *)user) || ferror((FILE *)user);
}

/* The decoder at the picture's first byte */
static bool start(const struct source *from, stbi__context *s)
{
	static stbi_io_callbacks reader = { file_read, file_skip, file_eof };

	if (from->file) {
		if (fseek(from->file, 0, SEEK_SET) != 0) return false;
		stbi__start_callbacks(s, &reader, from->file);
	} else {
		stbi__start_mem(s, from->bytes, (int)from->n);
	}
	return true;
}

/* ---- Smaller, a row at a time ---- */

struct box {
	int sw, sh, tw, th;
	int sy, ty;                /* the next row in, and the row it is for */
	unsigned long long *sum;   /* tw places of red, green, blue and solid */
	unsigned char *out;        /* tw x th pixels of RGBA */
	bool opaque;
};

/* A picture of sw x sh to come, kept with no side over `most` */
static bool box_open(struct box *b, int sw, int sh, int most)
{
	memset(b, 0, sizeof *b);
	b->sw = b->tw = sw;
	b->sh = b->th = sh;
	b->opaque = true;
	if (most > 0 && (sw > most || sh > most)) {
		if (sw >= sh) {
			b->tw = most;
			b->th = (int)(((long long)sh * most + sw / 2) / sw);
		} else {
			b->th = most;
			b->tw = (int)(((long long)sw * most + sh / 2) / sh);
		}
		if (b->tw < 1) b->tw = 1;
		if (b->th < 1) b->th = 1;
	}
	b->sum = calloc((size_t)b->tw * 4, sizeof *b->sum);
	b->out = malloc((size_t)b->tw * (size_t)b->th * 4);
	if (b->sum && b->out) return true;
	free(b->sum);
	free(b->out);
	b->sum = NULL;
	b->out = NULL;
	zy__fail("no memory for a picture of %d x %d pixels", b->tw, b->th);
	return false;
}

/* The picture's next row, `c` bytes a pixel: grey, grey and alpha, RGB or
 * RGBA. Each of its pixels goes into the one box it is in; the row that
 * ends a box writes that row of the small picture. */
static void box_row(struct box *b, const unsigned char *row, int c)
{
	const int y1 = (int)((long long)(b->ty + 1) * b->sh / b->th);
	int tx, x = 0;

	if (b->sy >= b->sh || b->ty >= b->th) return;
	for (tx = 0; tx < b->tw; tx++) {
		const int x1 = (int)((long long)(tx + 1) * b->sw / b->tw);
		unsigned long long *sum = b->sum + (size_t)tx * 4;

		for (; x < x1; x++, row += c) {
			const unsigned solid = c == 4 ? row[3] : c == 2 ? row[1] : 255;

			if (c >= 3) {
				sum[0] += (unsigned long long)row[0] * solid;
				sum[1] += (unsigned long long)row[1] * solid;
				sum[2] += (unsigned long long)row[2] * solid;
			} else {
				sum[0] += (unsigned long long)row[0] * solid;
				sum[1] += (unsigned long long)row[0] * solid;
				sum[2] += (unsigned long long)row[0] * solid;
			}
			sum[3] += solid;
		}
	}
	if (++b->sy < y1) return;
	{
		const int y0 = (int)((long long)b->ty * b->sh / b->th);
		unsigned char *out = b->out + (size_t)b->ty * (size_t)b->tw * 4;

		for (tx = 0, x = 0; tx < b->tw; tx++, out += 4) {
			const int x1 = (int)((long long)(tx + 1) * b->sw / b->tw);
			unsigned long long *sum = b->sum + (size_t)tx * 4;
			const unsigned long long n = (unsigned long long)(x1 - x) * (unsigned long long)(b->sy - y0);
			const unsigned long long solid = sum[3];

			out[0] = solid ? (unsigned char)((sum[0] + solid / 2) / solid) : 0;
			out[1] = solid ? (unsigned char)((sum[1] + solid / 2) / solid) : 0;
			out[2] = solid ? (unsigned char)((sum[2] + solid / 2) / solid) : 0;
			out[3] = n ? (unsigned char)((solid + n / 2) / n) : 0;
			if (out[3] != 255) b->opaque = false;
			sum[0] = sum[1] = sum[2] = sum[3] = 0;
			x = x1;
		}
		b->ty++;
	}
}

/* ---- A JPEG by rows ----
 *
 * stb_image decodes a JPEG into a plane a component and then, in its
 * load_jpeg_image, writes the whole picture in color from them. This is
 * that loop with its rows given to the box as they are made: the same
 * upsampling and the same color conversion, by stb_image's own functions,
 * and one row in color in memory. It reads the decoder's own state, which
 * is why the header is one fixed copy in this folder. */
static bool jpeg_rows(stbi__context *s, struct box *b)
{
	stbi__jpeg *z = stbi__malloc(sizeof *z);
	stbi__resample comp[4];
	stbi_uc *line[4] = { NULL, NULL, NULL, NULL }, *row = NULL;
	unsigned i, y;
	bool ok = false, rgb;
	int k, parts;

	if (!z) {
		stbi__err("outofmem", "Out of memory");
		return false;
	}
	memset(z, 0, sizeof *z);
	z->s = s;
	stbi__setup_jpeg(z);
	s->img_n = 0;
	if (!stbi__decode_jpeg_image(z)) goto out;
	parts = s->img_n;
	if ((parts != 1 && parts != 3 && parts != 4) || (int)s->img_x != b->sw || (int)s->img_y != b->sh) {
		stbi__err("bad jpeg", "Corrupt JPEG");
		goto out;
	}
	/* A progressive file's coefficients have been turned into its planes:
	 * they are not needed for the rows */
	for (k = 0; k < parts; k++) {
		if (!z->img_comp[k].raw_coeff) continue;
		STBI_FREE(z->img_comp[k].raw_coeff);
		z->img_comp[k].raw_coeff = NULL;
		z->img_comp[k].coeff = NULL;
	}
	rgb = parts == 3 && (z->rgb == 3 || (z->app14_color_transform == 0 && !z->jfif));
	for (k = 0; k < parts; k++) {
		stbi__resample *r = &comp[k];

		/* Room to upsample off the row's ends, as stb_image leaves it */
		z->img_comp[k].linebuf = stbi__malloc(s->img_x + 3);
		if (!z->img_comp[k].linebuf) {
			stbi__err("outofmem", "Out of memory");
			goto out;
		}
		r->hs = z->img_h_max / z->img_comp[k].h;
		r->vs = z->img_v_max / z->img_comp[k].v;
		r->ystep = r->vs >> 1;
		r->w_lores = (int)((s->img_x + (unsigned)r->hs - 1) / (unsigned)r->hs);
		r->ypos = 0;
		r->line0 = r->line1 = z->img_comp[k].data;
		if (r->hs == 1 && r->vs == 1) r->resample = resample_row_1;
		else if (r->hs == 1 && r->vs == 2) r->resample = stbi__resample_row_v_2;
		else if (r->hs == 2 && r->vs == 1) r->resample = stbi__resample_row_h_2;
		else if (r->hs == 2 && r->vs == 2) r->resample = z->resample_row_hv_2_kernel;
		else r->resample = stbi__resample_row_generic;
	}
	/* One byte more than its pixels: stb_image's color conversion writes a
	 * fourth byte after each pixel's three, the last one's too */
	if (!(row = stbi__malloc_mad2((int)s->img_x, 3, 1))) {
		stbi__err("outofmem", "Out of memory");
		goto out;
	}
	for (y = 0; y < s->img_y; y++) {
		for (k = 0; k < parts; k++) {
			stbi__resample *r = &comp[k];
			const int low = r->ystep >= (r->vs >> 1);

			line[k] = r->resample(z->img_comp[k].linebuf, low ? r->line1 : r->line0, low ? r->line0 : r->line1,
			                      r->w_lores, r->hs);
			if (++r->ystep >= r->vs) {
				r->ystep = 0;
				r->line0 = r->line1;
				if (++r->ypos < z->img_comp[k].y) r->line1 += z->img_comp[k].w2;
			}
		}
		if (parts == 1) {
			box_row(b, line[0], 1);
			continue;
		}
		if (rgb) {
			for (i = 0; i < s->img_x; i++) {
				row[3 * i] = line[0][i];
				row[3 * i + 1] = line[1][i];
				row[3 * i + 2] = line[2][i];
			}
		} else if (parts == 4 && z->app14_color_transform == 0) {
			/* CMYK: each color under its black */
			for (i = 0; i < s->img_x; i++) {
				row[3 * i] = stbi__blinn_8x8(line[0][i], line[3][i]);
				row[3 * i + 1] = stbi__blinn_8x8(line[1][i], line[3][i]);
				row[3 * i + 2] = stbi__blinn_8x8(line[2][i], line[3][i]);
			}
		} else {
			z->YCbCr_to_RGB_kernel(row, line[0], line[1], line[2], (int)s->img_x, 3);
			/* YCCK: the same, turned over, under its black */
			if (parts == 4 && z->app14_color_transform == 2)
				for (i = 0; i < s->img_x; i++) {
					row[3 * i] = stbi__blinn_8x8((stbi_uc)(255 - row[3 * i]), line[3][i]);
					row[3 * i + 1] = stbi__blinn_8x8((stbi_uc)(255 - row[3 * i + 1]), line[3][i]);
					row[3 * i + 2] = stbi__blinn_8x8((stbi_uc)(255 - row[3 * i + 2]), line[3][i]);
				}
		}
		box_row(b, row, 3);
	}
	ok = true;
out:
	STBI_FREE(row);
	stbi__cleanup_jpeg(z);
	STBI_FREE(z);
	return ok;
}

/* ---- Decoding ---- */

/* The decoder's reason for its last refusal, in its own few words */
static const char *why(void)
{
	const char *reason = stbi_failure_reason();

	return reason && *reason ? reason : "its bytes are not what its header says";
}

/* ---- How much a picture may take ---- */

/* Beside what the pixels need: the decoder's own state (a JPEG's tables
 * are about 18 KB), a row or two, and the first step of a buffer that
 * starts at 4 KB whatever the file's size */
#define ROOM_SLACK ((size_t)64 * 1024)

/* A look at a header takes the decoder's state and nothing of the picture */
static void room_for_header(void)
{
	room_set(sizeof(stbi__jpeg) + 4096);
}

/* The bytes the source has in all; 0 where a file does not say */
static size_t source_size(const struct source *from)
{
	long size;

	if (!from->file) return from->n;
	if (fseek(from->file, 0, SEEK_END) != 0 || (size = ftell(from->file)) < 0) return 0;
	return (size_t)size;
}

/* The most the decoder may hold for the picture at `from`, whose header
 * says w x h: by its kind, from the sizes stb_image itself works out of the
 * same header. Each term is a block, or blocks held together, named for
 * what stb_image calls it. */
static size_t room_for(const struct source *from, int w, int h)
{
	const size_t pixels = (size_t)w * (size_t)h, bytes = source_size(from);
	unsigned char head[32];
	stbi__context s;
	size_t got = 0;

	memset(head, 0, sizeof head);
	if (from->file) {
		if (fseek(from->file, 0, SEEK_SET) == 0) got = fread(head, 1, sizeof head, from->file);
	} else {
		got = from->n < sizeof head ? from->n : sizeof head;
		memcpy(head, from->bytes, got);
	}
	room_for_header();
	if (start(from, &s) && stbi__png_test(&s) && got >= 29) {
		/* The header's own bytes, as stb_image reads them: the bits a
		 * sample and the kind of color */
		const int depth = head[24], color = head[25];
		const bool palette = color == 3, deep = depth == 16;
		const size_t parts = palette || color == 0 ? 1 : color == 4 ? 2 : color == 2 ? 3 : 4;
		const size_t line = ((size_t)w * (size_t)(depth >= 1 && depth <= 16 ? depth : 16) + 7) / 8;
		/* `expanded`: each row's bytes and its filter byte, as the first
		 * guess is; twice that once, where the passes of an interlaced
		 * picture, or a few bytes after the last row, pass the guess */
		const size_t rows = line * (size_t)h * parts + (size_t)h;
		/* `out`: with a place for transparency where the file has none
		 * of its own, two bytes a part where it is deep */
		const size_t out = pixels * (parts < 4 ? parts + 1 : 4) * (deep ? 2 : 1);

		/* `idata`, doubling to hold the file's compressed bytes; then
		 * `expanded`; then the picture and one pass of it, or the deep
		 * picture and its 8-bit copy; and a palette's picture in color */
		return 2 * bytes + 2 * rows + 2 * out + (palette ? 4 * pixels : 0) + 16 * (size_t)w + ROOM_SLACK;
	}
	if (start(from, &s) && stbi__jpeg_test(&s)) {
		/* A plane a component, each side rounded up to whole blocks of
		 * the coarsest component (32 pixels at the most), four
		 * components at the most; and for a progressive file its
		 * coefficients beside them, 16 bits each. Then the rows: a line
		 * a component and one in color. */
		return 4 * 3 * ((size_t)w + 32) * ((size_t)h + 32) + 8 * (size_t)w + sizeof(stbi__jpeg) + ROOM_SLACK;
	}
	/* A BMP: the picture once, four bytes a pixel at the most */
	return 4 * pixels + ROOM_SLACK;
}

/* Why a picture that did not open did not */
static void damaged(int w, int h)
{
	if (room.refused)
		zy__refuse("the picture is damaged: its data asks for more memory than a picture of %d x %d pixels needs", w, h);
	else
		zy__refuse("the picture is damaged: %s", why());
}

/* What the header says, checked against what is opened at all */
static bool sizes(const struct source *from, int *w, int *h)
{
	stbi__context s;
	int c = 0;

	*w = *h = 0;
	room_for_header();
	if (!start(from, &s) || !stbi__info_main(&s, w, h, &c)) {
		/* The decoder's own limit of a side is this file's, and it
		 * refuses a larger one as it refuses bytes that are no picture */
		zy__refuse("not a PNG, a JPEG or a BMP picture that can be read, or one over %d pixels a side: %s", ZY_IMAGE_SIDE,
		         why());
		return false;
	}
	if (*w < 1 || *h < 1 || *w > ZY_IMAGE_SIDE || *h > ZY_IMAGE_SIDE) {
		zy__refuse("a picture of %d x %d pixels: none is opened over %d a side", *w, *h, ZY_IMAGE_SIDE);
		return false;
	}
	if ((long)*w * (long)*h > ZY_IMAGE_PIXELS) {
		zy__refuse("a picture of %d x %d pixels: none is opened over %ld megapixels", *w, *h, ZY_IMAGE_PIXELS / 1000000);
		return false;
	}
	return true;
}

static unsigned char *pixels(const struct source *from, int most, int *w, int *h, bool *opaque)
{
	stbi__context s;
	struct box b;
	int sw, sh, c = 0, y;

	*w = *h = 0;
	if (opaque) *opaque = true;
	if (!sizes(from, &sw, &sh) || !box_open(&b, sw, sh, most)) return NULL;
	/* From here the decoder holds no more than this picture's header
	 * lets it */
	room_set(room_for(from, sw, sh));
	if (!start(from, &s)) {
		zy__fail("the picture could not be read from its start");
	} else if (stbi__jpeg_test(&s)) {
		if (!jpeg_rows(&s, &b)) damaged(sw, sh);
	} else {
		/* As the file has it, grey or color, with or without alpha: no
		 * second copy made only to widen it */
		unsigned char *raw = stbi__load_and_postprocess_8bit(&s, &sw, &sh, &c, 0);

		if (!raw) {
			damaged(b.sw, b.sh);
		} else if (sw != b.sw || sh != b.sh || c < 1 || c > 4) {
			zy__refuse("the picture is damaged: %d x %d pixels of %d parts", sw, sh, c);
		} else {
			for (y = 0; y < sh; y++) box_row(&b, raw + (size_t)y * (size_t)sw * (size_t)c, c);
		}
		stbi_image_free(raw);
	}
	free(b.sum);
	if (b.ty != b.th) {
		free(b.out);
		return NULL;
	}
	*w = b.tw;
	*h = b.th;
	if (opaque) *opaque = b.opaque;
	return b.out;
}

unsigned char *zy__image_pixels(const void *bytes, size_t n, int most, int *w, int *h, bool *opaque)
{
	const struct source from = { bytes, n, NULL };

	*w = *h = 0;
	if (!bytes || !n) {
		zy__refuse("a picture of no bytes");
		return NULL;
	}
	if (n > INT_MAX) {
		zy__refuse("a picture of %zu bytes is too large to open from memory", n);
		return NULL;
	}
	return pixels(&from, most, w, h, opaque);
}

unsigned char *zy__image_file_pixels(FILE *file, int most, int *w, int *h, bool *opaque)
{
	const struct source from = { NULL, 0, file };

	return pixels(&from, most, w, h, opaque);
}

bool zy__image_bytes_size(const void *bytes, size_t n, int *w, int *h)
{
	const struct source from = { bytes, n, NULL };
	stbi__context s;
	int c = 0;

	*w = *h = 0;
	if (!bytes || !n || n > INT_MAX) return false;
	room_for_header();
	return start(&from, &s) && stbi__info_main(&s, w, h, &c) && *w > 0 && *h > 0;
}

bool zy__image_file_size(FILE *file, int *w, int *h)
{
	const struct source from = { NULL, 0, file };
	stbi__context s;
	int c = 0;

	*w = *h = 0;
	room_for_header();
	return start(&from, &s) && stbi__info_main(&s, w, h, &c) && *w > 0 && *h > 0;
}
