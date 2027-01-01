/* gl32: OpenGL ES 2.0 for 32-bit programs on a handheld whose GPU driver is
 * 64-bit only. The 32-bit libGLESv2/libEGL write each call into a ring in
 * shared memory; a 64-bit server reads it and makes the call on the driver.
 *
 * This file is what both sides agree on. Every field is a 32-bit word, so
 * a 32-bit and a 64-bit program read the same bytes. */
#ifndef GL32_PROTO_H
#define GL32_PROTO_H

#include <stdint.h>
#include <stdatomic.h>
#include <string.h>

#define GL32_MAGIC    0x32334c47u   /* "GL32" */
#define GL32_VERSION  1u
#define GL32_HEAD     4096u         /* the ring starts here; the answers follow the ring */
#define GL32_RING_MB  32u
#define GL32_RESP_MB  16u
/* A wait ends after this long to look whether the other side still lives */
#define GL32_LOOK_MS  100
/* The descriptors the server finds: the memory, the client's life, its own */
#define GL32_FD_MEM   200
#define GL32_FD_ALIVE 201
#define GL32_FD_DEAD  202

struct gl32_shared {
	uint32_t magic, version;
	uint32_t ring_bytes;            /* a power of two */
	uint32_t resp_bytes;
	_Atomic uint32_t head;          /* bytes ever written; the client's */
	_Atomic uint32_t tail;          /* bytes ever read; the server's */
	_Atomic uint32_t answered;      /* waiting calls ever answered; the server's */
	_Atomic uint32_t server_sleeps; /* the server waits on `head` */
	_Atomic uint32_t client_sleeps; /* the client waits on `answered` */
	_Atomic uint32_t client_room;   /* the client waits on `tail`, for room */
};

/* A record: its size (a multiple of 8, the header in it), the call and
 * flags; then one word for each plain argument, then each block of bytes
 * as a length word and the bytes, filled to 4. A record never goes over
 * the ring's end: GL32_OP_PAD fills what is left there. */
struct gl32_rec { uint32_t size; uint16_t op, flags; };
#define GL32_WAIT    1u             /* the client waits for the answer */
#define GL32_OP_PAD  0xffffu
#define GL32_NIL     0xffffffffu    /* the length of a pointer that was NULL */
#define GL32_PAD4(n) (((uint32_t)(n) + 3u) & ~3u)
#define GL32_PAD8(n) (((uint32_t)(n) + 7u) & ~7u)

static inline uint32_t gl32_f(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline float gl32_uf(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

/* ---- sizes that both sides must find alike ---------------------------- */

static inline int gl32_type_size(uint32_t type)
{
	switch (type) {
	case 0x1400: case 0x1401: return 1;            /* BYTE, UNSIGNED_BYTE */
	case 0x1402: case 0x1403: case 0x8D61: return 2; /* SHORT, UNSIGNED_SHORT, HALF_FLOAT_OES */
	case 0x1406: case 0x140C: return 4;            /* FLOAT, FIXED */
	}
	return -1;
}

static inline int gl32_index_size(uint32_t type)
{
	return type == 0x1401 ? 1 : type == 0x1403 ? 2 : type == 0x1405 ? 4 : -1;
}

#define GL32_SIDE_MAX 16384

/* The bytes GL reads or writes for an image; -1 for a format or type that
 * is not known here, and such a call is not made */
static inline int64_t gl32_image(int32_t w, int32_t h, uint32_t format, uint32_t type, uint32_t align)
{
	int64_t comps, px, row;

	switch (format) {
	case 0x1906: case 0x1909: case 0x1902: case 0x84F9: case 0x1903: comps = 1; break; /* ALPHA, LUMINANCE, DEPTH, DEPTH_STENCIL, RED_EXT */
	case 0x190A: case 0x8227: comps = 2; break;                           /* LUMINANCE_ALPHA, RG_EXT */
	case 0x1907: comps = 3; break;                                        /* RGB */
	case 0x1908: case 0x80E1: comps = 4; break;                           /* RGBA, BGRA */
	default: return -1;
	}
	switch (type) {
	case 0x1401: px = comps; break;                          /* UNSIGNED_BYTE */
	case 0x8363: case 0x8033: case 0x8034: px = 2; break;    /* 5_6_5, 4_4_4_4, 5_5_5_1 */
	case 0x1403: case 0x8D61: px = 2 * comps; break;         /* UNSIGNED_SHORT, HALF_FLOAT_OES */
	case 0x1405: case 0x1406: px = 4 * comps; break;         /* UNSIGNED_INT, FLOAT */
	case 0x84FA: px = 4; break;                              /* UNSIGNED_INT_24_8 */
	default: return -1;
	}
	/* No side is longer than this on these GPUs, and with it no product
	 * below can pass 64 bits or come out small after it wrapped */
	if (w < 0 || h < 0 || w > GL32_SIDE_MAX || h > GL32_SIDE_MAX) return -1;
	if (!w || !h) return 0;
	if (align != 1 && align != 2 && align != 4 && align != 8) align = 4;
	row = (w * px + align - 1) / align * align;
	return row * (h - 1) + w * px;
}

/* How many values a glGet of `pname` gives */
static inline int gl32_get_n(uint32_t pname)
{
	switch (pname) {
	case 0x0BA2: case 0x0C10: case 0x0C22: case 0x0C23: case 0x8005: return 4; /* VIEWPORT, SCISSOR_BOX, COLOR_CLEAR_VALUE, COLOR_WRITEMASK, BLEND_COLOR */
	case 0x0B70: case 0x846D: case 0x846E: case 0x0D3A: return 2;              /* DEPTH_RANGE, the two size ranges, MAX_VIEWPORT_DIMS */
	}
	return 1;
}
#define GL32_GET_MAX 64

static inline int gl32_vattrib_n(uint32_t pname) { return pname == 0x8626 ? 4 : 1; } /* CURRENT_VERTEX_ATTRIB */

#endif
