/* A state file's sum: whether the card has it as it was written.
 *
 * A state is written as <state>.tmp and renamed once it is on the card
 * (src/save.c). With the power gone before the rename, the .tmp has every
 * byte or it does not, and its length does not say which: the card can have
 * the length and not yet all the bytes. So a state ends with a sum of itself
 * (src/statefile.h, the 16 bytes before the save mark), and ZyperOS's launcher
 * takes a .tmp only when the sum is right (its src/statetake.h).
 *
 * Diatom writes it and the launcher reads it, so the sum is here, once. It
 * tells one file's bytes from others the card had there before; it is no
 * cipher. Each eight bytes are mixed in by steps that can be undone, so one
 * changed word always changes the sum. An 18 MB state takes a Cortex-A35 a few
 * hundredths of a second. */
#ifndef DIATOM_STATESUM_H
#define DIATOM_STATESUM_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define DIATOM_STATESUM_MAGIC "DSUM"
#define DIATOM_STATESUM       16u     /* the magic, four zero bytes, the sum as a little-endian u64 */
#define DIATOM_STATESUM_TAIL  24u     /* what the file has after it: the save mark */

static inline uint64_t diatom_statesum_mix(uint64_t h, uint64_t w)
{
	h = (h ^ w) * 0x9e3779b97f4a7c15ull;
	return h ^ h >> 32;
}

/* `n` more bytes into `h` (0 to begin with). In parts, each but the last a
 * multiple of eight bytes. */
static inline uint64_t diatom_statesum_add(uint64_t h, const void *p, size_t n)
{
	const uint8_t *b = p;
	uint64_t w;

	for (; n >= 8; b += 8, n -= 8) {
		memcpy(&w, b, 8);
		h = diatom_statesum_mix(h, w);
	}
	if (n) {
		w = 0;
		memcpy(&w, b, n);
		h = diatom_statesum_mix(h, w);
	}
	return h;
}

/* The file's sum: `h` of all before the sum's block, then what is after it
 * and the file's length */
static inline uint64_t diatom_statesum_end(uint64_t h, const uint8_t tail[DIATOM_STATESUM_TAIL], uint64_t len)
{
	return diatom_statesum_mix(diatom_statesum_add(h, tail, DIATOM_STATESUM_TAIL), len);
}

static inline uint64_t diatom_statesum_read(const uint8_t *block)
{
	uint64_t v = 0;
	int i;

	for (i = 7; i >= 0; i--) v = v << 8 | block[8 + i];
	return v;
}

#endif
