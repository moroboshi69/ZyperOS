/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * zylz4.h: an LZ4 frame unpacked WHILE it comes in. zyl_wait(p) returns when all input before p is there (or -1 for a read
 * that failed). Each length is checked against the input's and the output's end. Shared by the loader and its test.
 * The output may be written up to 32 bytes past its end; the input read up to 32 bytes past what is there (never used).
 */
#ifndef ZYLZ4_H
#define ZYLZ4_H
#define zyl_cp(d, s, n)	__builtin_memcpy(d, s, n)
static const uint8_t *zyl_have;		/* input before this is there */
static int zyl_wait(const uint8_t *p);
#define ZYL_NEED(p)	do { if ((p) > zyl_have && zyl_wait(p)) return -2; } while (0)

static inline uint32_t zyl_32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

/* One block, ip to iend; the output so far begins at base. The bytes written, or < 0 */
static long zyl_block(const uint8_t *ip, const uint8_t *iend, uint8_t *const base, uint8_t *const start, uint8_t *const oend)
{
	uint8_t *op = start;

	for (;;) {
		size_t l, m, off;
		unsigned t, c;

		if (ip >= iend) return -1;
		ZYL_NEED(ip + 1);
		t = *ip++;
		l = t >> 4;
		if (l == 15) do {
			if (ip >= iend) return -1;
			ZYL_NEED(ip + 1);
			l += c = *ip++;
		} while (c == 255);
		if (l > (size_t)(iend - ip) || l > (size_t)(oend - op)) return -1;
		ZYL_NEED(ip + l);
		if (l <= 16) {
			uint8_t w[16];
			zyl_cp(w, ip, 16); zyl_cp(op, w, 16);
		} else {
			size_t k;
			for (k = 0; k + 16 <= l; k += 16) { uint8_t w[16]; zyl_cp(w, ip + k, 16); zyl_cp(op + k, w, 16); }
			for (; k < l; k++) op[k] = ip[k];
		}
		ip += l; op += l;
		if (ip == iend) return op - start;	/* a block ends with literals */
		if (iend - ip < 2) return -1;
		ZYL_NEED(ip + 2);
		off = ip[0] | ip[1] << 8; ip += 2;
		if (!off || off > (size_t)(op - base)) return -1;
		m = (t & 15) + 4;
		if (m == 19) do {
			if (ip >= iend) return -1;
			ZYL_NEED(ip + 1);
			m += c = *ip++;
		} while (c == 255);
		if (m > (size_t)(oend - op)) return -1;
		{
			const uint8_t *s = op - off;
			uint8_t *e = op + m;

			if (off >= 16) do { uint8_t w[16]; zyl_cp(w, s, 16); zyl_cp(op, w, 16); s += 16; op += 16; } while (op < e);
			else if (off >= 8) do { uint8_t w[8]; zyl_cp(w, s, 8); zyl_cp(op, w, 8); s += 8; op += 8; } while (op < e);
			else do *op++ = *s++; while (op < e);
			op = e;
		}
	}
}

/* The frame at in, n bytes of input in all. The bytes written, or < 0: nothing in the output is to be used then */
static long zyl_frame(const uint8_t *in, size_t n, uint8_t *out, size_t room)
{
	const uint8_t *ip = in, *end = in + n;
	uint8_t *op = out, *oend = out + room;
	unsigned flg;

	if (n < 11) return -1;
	ZYL_NEED(in + 11);
	if (zyl_32(ip) != 0x184D2204u) return -1;
	flg = ip[4];
	if (flg >> 6 != 1 || (flg & 1)) return -1;	/* version 1, no dictionary */
	ip += 6 + (flg & 8 ? 8 : 0) + 1;
	for (;;) {
		uint32_t z;
		size_t len;

		if (end - ip < 4) return -1;
		ZYL_NEED(ip + 4);
		z = zyl_32(ip); ip += 4;
		if (!z) return op - out;
		len = z & 0x7fffffff;
		if (len > (size_t)(end - ip)) return -1;
		if (z >> 31) {
			if (len > (size_t)(oend - op)) return -1;
			ZYL_NEED(ip + len);
			memcpy(op, ip, len); op += len;
		} else {
			/* blocks that lean on the ones before (bit 5 off) and those that do not are one to this decoder */
			long k = zyl_block(ip, ip + len, out, op, oend);

			if (k < 0) return k;
			op += k;
		}
		ip += len + (flg & 16 ? 4 : 0);
	}
}
#endif
