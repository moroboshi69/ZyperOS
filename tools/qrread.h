/* SPDX-License-Identifier: GPL-3.0-only */
/* What a QR code of src/qr.c's says, read back from its modules: that file
 * turned round, for a check that sees each module as it is drawn and needs no
 * camera. The text is made into a code again, and is an answer only when every
 * module is the same, so nothing is read wrong, only not at all. */
#ifndef ZYPEROS_QRREAD_H
#define ZYPEROS_QRREAD_H

#include <stdbool.h>

#include "../src/qr.c"

/* `m`: `size` modules a side, row after row, as qr_encode gives them */
static bool qr_read(const unsigned char *m, int size, char *out, size_t n)
{
	static grid g;
	static unsigned char again[QR_SIZE_MAX * QR_SIZE_MAX];
	const int ver = (size - 17) / 4;

	if (ver < 1 || ver > QR_VERSION_MAX || size != 17 + 4 * ver) return false;
	memset(&g, 0, sizeof g);
	g.size = size;
	patterns(&g, ver);
	for (int mask = 0; mask < 8; mask++) {
		const int blocks = ECC_BLOCKS[ver], raw = raw_modules(ver) / 8, shorts = blocks - raw % blocks;
		const int each = raw / blocks - ECC_PER_BLOCK[ver], count = ver < 10 ? 1 : 2;
		uint8_t cw[CODEWORDS_MAX] = { 0 }, data[CODEWORDS_MAX + 1] = { 0 };
		int bit = 0, k = 0, len;

		/* place()'s way through the modules */
		for (int right = size - 1; right >= 1; right -= 2) {
			if (right == 6) right = 5;
			for (int vert = 0; vert < size; vert++)
				for (int j = 0; j < 2; j++) {
					const int x = right - j, y = ((right + 1) & 2) == 0 ? size - 1 - vert : vert;

					if (g.fixed[y * size + x] || bit >= raw * 8) continue;
					if (m[y * size + x] ^ mask_bit(mask, x, y)) cw[bit >> 3] |= (uint8_t)(0x80 >> (bit & 7));
					bit++;
				}
		}
		/* interleave()'s blocks, one after the other */
		for (int b = 0; b < blocks; b++)
			for (int i = 0; i < each + (b >= shorts); i++) data[k++] = cw[i < each ? i * blocks + b : each * blocks + b - shorts];
		if (data[0] >> 4 != 4) continue;
		len = (data[0] & 15) << 4 | data[1] >> 4;
		if (count == 2) len = len << 8 | (data[1] & 15) << 4 | data[2] >> 4;
		if (len > k - count - 1 || (size_t)len >= n) continue;
		for (int i = 0; i < len; i++) out[i] = (char)((data[count + i] & 15) << 4 | data[count + i + 1] >> 4);
		out[len] = '\0';
		if (qr_encode(out, again) == size && !memcmp(m, again, (size_t)(size * size))) return true;
	}
	return false;
}

#endif
