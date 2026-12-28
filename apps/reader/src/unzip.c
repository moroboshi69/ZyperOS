/* SPDX-License-Identifier: MIT */
/* unzip.c: a zip archive's list and its files (unzip.h).
 *
 * Deflate is RFC 1951 and the archive is PKWARE's APPNOTE; both are read
 * here from the documents, with nothing taken on trust: every length is
 * held to the bytes that are there before it is used. */
#include "unzip.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *bk_err_text(bk_err e)
{
	switch (e) {
	case BK_OK:         return "no error";
	case BK_NO_FILE:    return "there is no such file";
	case BK_READ:       return "the card did not give the file";
	case BK_NOT_A_BOOK: return "not a book the reader opens";
	case BK_DAMAGED:    return "the file is damaged";
	case BK_TOO_LARGE:  return "a part of the file is too large";
	case BK_LOCKED:     return "the book is locked";
	case BK_SCRIPT:     return "the book's script is not set yet";
	case BK_NO_MEMORY:  return "no memory";
	}
	return "unknown";
}

/* ---- CRC-32 ---- */

/* Four bytes a step: table k is the CRC of a byte followed by k zero bytes,
 * so the four bytes of a step are looked up side by side and not one after
 * the other. Every file read is checked against its CRC, a picture's
 * quarter of a megabyte too, so this is a part of every page's reading. */
static uint32_t crc_table[4][256];
static int crc_ready;

static void crc_make(void)
{
	for (uint32_t n = 0; n < 256; n++) {
		uint32_t c = n;

		for (int k = 0; k < 8; k++)
			c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
		crc_table[0][n] = c;
	}
	for (uint32_t n = 0; n < 256; n++)
		for (int k = 1; k < 4; k++)
			crc_table[k][n] = crc_table[0][crc_table[k - 1][n] & 0xFF] ^ (crc_table[k - 1][n] >> 8);
	crc_ready = 1;
}

unsigned long bk_crc32(unsigned long crc, const void *bytes, size_t n)
{
	const unsigned char *p = bytes;
	uint32_t c = (uint32_t)crc ^ 0xFFFFFFFFu;

	if (!crc_ready)
		crc_make();
	for (; n >= 4; n -= 4, p += 4) {
		c ^= (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
		c = crc_table[3][c & 0xFF] ^ crc_table[2][(c >> 8) & 0xFF] ^ crc_table[1][(c >> 16) & 0xFF] ^ crc_table[0][c >> 24];
	}
	while (n--)
		c = crc_table[0][(c ^ *p++) & 0xFF] ^ (c >> 8);
	return c ^ 0xFFFFFFFFu;
}

/* ---- Inflate ---- */

typedef struct {
	const unsigned char *in;
	size_t in_n, in_at;
	unsigned char *out;
	size_t out_n, out_at;
	uint32_t hold;      /* bits read and not used yet, the next one lowest */
	int held;
	int bad;            /* the stream broke a rule, or ran out */
	int part;           /* only the start is wanted: what fits of a stored block is taken */
} inflater;

/* The next `n` bits (0 to 16) as a number, the first read its lowest bit */
static unsigned take(inflater *s, int n)
{
	unsigned v;

	while (s->held < n) {
		if (s->in_at >= s->in_n) {
			s->bad = 1;
			return 0;
		}
		s->hold |= (uint32_t)s->in[s->in_at++] << s->held;
		s->held += 8;
	}
	v = s->hold & ((1u << n) - 1);
	s->hold >>= n;
	s->held -= n;
	return v;
}

/* A canonical Huffman code: how many codes each length has, and the symbols
 * in the order of their codes */
#define MAX_BITS 15
#define MAX_LITERALS 288
#define MAX_DISTANCES 30

/* The codes of FAST_BITS bits or fewer are also in a table that the next
 * bits of the stream are the index of: most symbols are read in one step,
 * and only a longer code a bit at a time. An entry is the symbol times 16
 * and its code's length; 0 where the bits start a longer code, or none. */
#define FAST_BITS 9

typedef struct {
	unsigned short count[MAX_BITS + 1];
	unsigned short symbol[MAX_LITERALS];
	unsigned short fast[1 << FAST_BITS];
} huffman;

/* Make the code from each symbol's length (0: not used). 0 for a complete
 * code, more for one with codes left over, less for one that cannot be. */
static int huffman_make(huffman *h, const unsigned char *length, int n)
{
	unsigned short first[MAX_BITS + 1];
	unsigned next[MAX_BITS + 1], code = 0;
	int left = 1;

	memset(h->fast, 0, sizeof(h->fast));
	memset(h->count, 0, sizeof(h->count));
	for (int i = 0; i < n; i++)
		h->count[length[i]]++;
	if (h->count[0] == n)
		return 0;       /* no codes at all: complete, and never decoded */
	for (int len = 1; len <= MAX_BITS; len++) {
		left <<= 1;
		left -= h->count[len];
		if (left < 0)
			return -1;
	}
	first[1] = 0;
	for (int len = 1; len < MAX_BITS; len++)
		first[len + 1] = (unsigned short)(first[len] + h->count[len]);
	for (int i = 0; i < n; i++)
		if (length[i])
			h->symbol[first[length[i]]++] = (unsigned short)i;
	/* The table: a code is written first bit first and read from the
	 * stream last bit first, so its index is the code turned round, with
	 * every value of the bits after it */
	next[0] = 0;
	for (int len = 1; len <= MAX_BITS; len++) {
		code = (code + (len > 1 ? h->count[len - 1] : 0)) << 1;
		next[len] = code;
	}
	for (int i = 0; i < n; i++) {
		int len = length[i];
		unsigned c, turned = 0;

		if (!len)
			continue;
		c = next[len]++;
		if (len > FAST_BITS)
			continue;
		for (int b = 0; b < len; b++)
			turned |= ((c >> b) & 1u) << (len - 1 - b);
		for (unsigned k = turned; k < (1u << FAST_BITS); k += 1u << len)
			h->fast[k] = (unsigned short)(i << 4 | len);
	}
	return left;
}

/* The next symbol of code `h`, a bit at a time; -1 where the bits are no
 * code of it */
static int huffman_take(inflater *s, const huffman *h)
{
	int code = 0, first = 0, index = 0;
	unsigned entry;

	/* From the table where the code is short: the bits held are filled
	 * up from what is left of the stream, and a code that is longer than
	 * the bits there are is left to the loop under it, which says where
	 * the stream ran out */
	while (s->held < FAST_BITS && s->in_at < s->in_n) {
		s->hold |= (uint32_t)s->in[s->in_at++] << s->held;
		s->held += 8;
	}
	entry = h->fast[s->hold & ((1u << FAST_BITS) - 1)];
	if (entry && (int)(entry & 15) <= s->held) {
		s->hold >>= entry & 15;
		s->held -= (int)(entry & 15);
		return (int)(entry >> 4);
	}
	for (int len = 1; len <= MAX_BITS; len++) {
		int count = h->count[len];

		code |= (int)take(s, 1);
		if (s->bad)
			return -1;
		if (code - count < first)
			return h->symbol[index + (code - first)];
		index += count;
		first += count;
		first <<= 1;
		code <<= 1;
	}
	s->bad = 1;
	return -1;
}

/* A block of literals and copies, in the two codes given */
static void block_coded(inflater *s, const huffman *lit, const huffman *dist)
{
	static const unsigned short len_base[29] = {
		3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
		35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
	static const unsigned char len_more[29] = {
		0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
		3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
	static const unsigned short dist_base[30] = {
		1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
		257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
		8193, 12289, 16385, 24577 };
	static const unsigned char dist_more[30] = {
		0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
		7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

	for (;;) {
		int sym = huffman_take(s, lit);
		size_t len, back;

		if (sym < 0)
			return;
		if (sym < 256) {
			if (s->out_at >= s->out_n) {
				s->bad = 1;
				return;
			}
			s->out[s->out_at++] = (unsigned char)sym;
			continue;
		}
		if (sym == 256)
			return;
		sym -= 257;
		if (sym >= 29) {
			s->bad = 1;
			return;
		}
		len = len_base[sym] + take(s, len_more[sym]);
		sym = huffman_take(s, dist);
		if (sym < 0)
			return;
		if (sym >= MAX_DISTANCES) {
			s->bad = 1;
			return;
		}
		back = dist_base[sym] + take(s, dist_more[sym]);
		if (s->part && !s->bad && back <= s->out_at && len > s->out_n - s->out_at) {
			/* Only the start is wanted: as much of the copy as there is room for */
			for (; s->out_at < s->out_n; s->out_at++)
				s->out[s->out_at] = s->out[s->out_at - back];
			s->bad = 1;
			return;
		}
		if (s->bad || back > s->out_at || len > s->out_n - s->out_at) {
			s->bad = 1;
			return;
		}
		/* A copy may run into what it writes, and is then a byte at a
		 * time; one that does not is moved whole */
		if (back >= len) {
			memcpy(s->out + s->out_at, s->out + s->out_at - back, len);
			s->out_at += len;
		} else {
			for (size_t i = 0; i < len; i++, s->out_at++)
				s->out[s->out_at] = s->out[s->out_at - back];
		}
	}
}

static void block_stored(inflater *s)
{
	unsigned len, not_len;

	/* A stored block starts on a byte: the whole bytes held, which a code
	 * was looked up with, go back to the stream, and what is held of the
	 * byte before them is thrown away */
	s->in_at -= (size_t)s->held / 8;
	s->hold = 0;
	s->held = 0;
	if (s->in_n - s->in_at < 4) {
		s->bad = 1;
		return;
	}
	len = s->in[s->in_at] | (unsigned)s->in[s->in_at + 1] << 8;
	not_len = s->in[s->in_at + 2] | (unsigned)s->in[s->in_at + 3] << 8;
	s->in_at += 4;
	if (s->part && len == (~not_len & 0xFFFFu)) {
		/* As much of it as there is, and as there is room for */
		if (len > s->in_n - s->in_at)
			len = (unsigned)(s->in_n - s->in_at);
		if (len > s->out_n - s->out_at) {
			len = (unsigned)(s->out_n - s->out_at);
			s->bad = 1;
		}
		memcpy(s->out + s->out_at, s->in + s->in_at, len);
		s->in_at += len;
		s->out_at += len;
		if (s->in_at >= s->in_n)
			s->bad = 1;
		return;
	}
	if (len != (~not_len & 0xFFFFu) || len > s->in_n - s->in_at || len > s->out_n - s->out_at) {
		s->bad = 1;
		return;
	}
	memcpy(s->out + s->out_at, s->in + s->in_at, len);
	s->in_at += len;
	s->out_at += len;
}

static huffman fixed_lit, fixed_dist;
static int fixed_made;

static void fixed_make(void)
{
	unsigned char length[MAX_LITERALS];
	int i = 0;

	for (; i < 144; i++) length[i] = 8;
	for (; i < 256; i++) length[i] = 9;
	for (; i < 280; i++) length[i] = 7;
	for (; i < MAX_LITERALS; i++) length[i] = 8;
	huffman_make(&fixed_lit, length, MAX_LITERALS);
	for (i = 0; i < MAX_DISTANCES; i++) length[i] = 5;
	huffman_make(&fixed_dist, length, MAX_DISTANCES);
	fixed_made = 1;
}

static void block_fixed(inflater *s)
{
	if (!fixed_made)
		fixed_make();
	block_coded(s, &fixed_lit, &fixed_dist);
}

void bk_zip_tables(void)
{
	if (!crc_ready)
		crc_make();
	if (!fixed_made)
		fixed_make();
}

static void block_dynamic(inflater *s)
{
	static const unsigned char order[19] = {
		16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
	unsigned char length[MAX_LITERALS + MAX_DISTANCES];
	huffman lit, dist;
	int n_lit = (int)take(s, 5) + 257;
	int n_dist = (int)take(s, 5) + 1;
	int n_code = (int)take(s, 4) + 4;
	int at = 0, made;

	if (s->bad || n_lit > 286 || n_dist > MAX_DISTANCES) {
		s->bad = 1;
		return;
	}
	memset(length, 0, 19);
	for (int i = 0; i < n_code; i++)
		length[order[i]] = (unsigned char)take(s, 3);
	if (s->bad || huffman_make(&lit, length, 19) != 0) {
		s->bad = 1;     /* the code of the lengths must be complete */
		return;
	}
	while (at < n_lit + n_dist) {
		int sym = huffman_take(s, &lit), again;
		unsigned char value = 0;

		if (sym < 0)
			return;
		if (sym < 16) {
			length[at++] = (unsigned char)sym;
			continue;
		}
		if (sym == 16) {
			if (at == 0) {
				s->bad = 1;
				return;
			}
			value = length[at - 1];
			again = 3 + (int)take(s, 2);
		} else if (sym == 17) {
			again = 3 + (int)take(s, 3);
		} else {
			again = 11 + (int)take(s, 7);
		}
		if (s->bad || at + again > n_lit + n_dist) {
			s->bad = 1;
			return;
		}
		while (again--)
			length[at++] = value;
	}
	if (length[256] == 0) {
		s->bad = 1;     /* a block with no end */
		return;
	}
	/* A code with codes left over is allowed only where it has one code */
	made = huffman_make(&lit, length, n_lit);
	if (made < 0 || (made > 0 && n_lit - lit.count[0] != 1)) {
		s->bad = 1;
		return;
	}
	made = huffman_make(&dist, length + n_lit, n_dist);
	if (made < 0 || (made > 0 && n_dist - dist.count[0] != 1)) {
		s->bad = 1;
		return;
	}
	block_coded(s, &lit, &dist);
}

/* Inflate until the stream ends, breaks a rule, or has no more room or no
 * more bytes: how many bytes of `out` were written, and into *whole
 * whether the stream ended as `out` was full */
static size_t inflate_run(const unsigned char *in, size_t in_n, unsigned char *out, size_t out_n, int part, int *whole)
{
	inflater s = { .in = in, .in_n = in_n, .out = out, .out_n = out_n, .part = part };
	unsigned last;

	*whole = 0;
	do {
		unsigned type;

		last = take(&s, 1);
		type = take(&s, 2);
		if (s.bad)
			return s.out_at;
		if (type == 0)
			block_stored(&s);
		else if (type == 1)
			block_fixed(&s);
		else if (type == 2)
			block_dynamic(&s);
		else
			s.bad = 1;
		if (s.bad)
			return s.out_at;
	} while (!last);
	*whole = s.out_at == s.out_n;
	return s.out_at;
}

int bk_inflate(const unsigned char *in, size_t in_n, unsigned char *out, size_t out_n)
{
	int whole;

	inflate_run(in, in_n, out, out_n, 0, &whole);
	return whole;
}

/* ---- The archive ---- */

typedef struct {
	char *name;
	uint32_t crc, packed, size, at;   /* at: its local header in the file */
	uint16_t method;
	uint16_t locked;
} entry;

struct bk_zip {
	FILE *file;
	void *own;      /* an archive in memory: its bytes */
	long length;
	entry *entries;
	int count;
};

static unsigned rd16(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8; }
static uint32_t rd32(const unsigned char *p)
{
	return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* `n` bytes of the file from `at`, all of them or false */
static int read_at(FILE *f, long at, void *bytes, size_t n)
{
	if (fseek(f, at, SEEK_SET) != 0)
		return 0;
	return fread(bytes, 1, n, f) == n;
}

/* The end record: the last thing in the file but for a comment of at most
 * 65535 bytes, so it is looked for from the end backwards */
#define END_SIZE 22
#define END_SEARCH (END_SIZE + 65535)

static bk_err find_end(bk_zip *z, unsigned char end[END_SIZE])
{
	size_t span = z->length < END_SEARCH ? (size_t)z->length : END_SEARCH;
	unsigned char *tail;
	bk_err e = BK_NOT_A_BOOK;

	if (span < END_SIZE)
		return BK_NOT_A_BOOK;
	tail = malloc(span);
	if (!tail)
		return BK_NO_MEMORY;
	if (!read_at(z->file, z->length - (long)span, tail, span)) {
		free(tail);
		return BK_READ;
	}
	for (size_t i = span - END_SIZE + 1; i-- > 0;) {
		if (rd32(tail + i) != 0x06054b50u)
			continue;
		/* Its comment must end where the file ends */
		if (rd16(tail + i + 20) != span - i - END_SIZE)
			continue;
		memcpy(end, tail + i, END_SIZE);
		e = BK_OK;
		break;
	}
	free(tail);
	return e;
}

#define CENTRAL_SIZE 46
#define LOCAL_SIZE 30
#define NAME_MOST 1024

static bk_err read_list(bk_zip *z)
{
	unsigned char end[END_SIZE], *list;
	uint32_t size, at;
	unsigned count;
	size_t p = 0;
	bk_err e = find_end(z, end);

	if (e != BK_OK)
		return e;
	count = rd16(end + 10);
	size = rd32(end + 12);
	at = rd32(end + 16);
	/* One disk only, and none of zip64's marks */
	if (rd16(end + 4) != 0 || rd16(end + 6) != 0 || rd16(end + 8) != count)
		return BK_DAMAGED;
	if (count == 0xFFFF || size == 0xFFFFFFFFu || at == 0xFFFFFFFFu)
		return BK_TOO_LARGE;
	if ((uint64_t)at + size > (uint64_t)z->length || (uint64_t)count * CENTRAL_SIZE > size)
		return BK_DAMAGED;
	if (count == 0)
		return BK_OK;
	list = malloc(size);
	z->entries = calloc(count, sizeof(*z->entries));
	if (!list || !z->entries) {
		free(list);
		return BK_NO_MEMORY;
	}
	if (!read_at(z->file, (long)at, list, size)) {
		free(list);
		return BK_READ;
	}
	for (unsigned i = 0; i < count; i++) {
		const unsigned char *h = list + p;
		entry *en = &z->entries[z->count];
		size_t n_name, n_rest;

		if (size - p < CENTRAL_SIZE || rd32(h) != 0x02014b50u) {
			e = BK_DAMAGED;
			break;
		}
		n_name = rd16(h + 28);
		n_rest = (size_t)rd16(h + 30) + rd16(h + 32);
		if (n_name == 0 || n_name > NAME_MOST || size - p - CENTRAL_SIZE < n_name + n_rest
		    || memchr(h + CENTRAL_SIZE, 0, n_name)) {
			e = BK_DAMAGED;
			break;
		}
		en->locked = rd16(h + 8) & 1;
		en->method = (uint16_t)rd16(h + 10);
		en->crc = rd32(h + 16);
		en->packed = rd32(h + 20);
		en->size = rd32(h + 24);
		en->at = rd32(h + 42);
		if (en->packed == 0xFFFFFFFFu || en->size == 0xFFFFFFFFu || en->at == 0xFFFFFFFFu) {
			e = BK_TOO_LARGE;
			break;
		}
		en->name = malloc(n_name + 1);
		if (!en->name) {
			e = BK_NO_MEMORY;
			break;
		}
		memcpy(en->name, h + CENTRAL_SIZE, n_name);
		en->name[n_name] = 0;
		z->count++;
		p += CENTRAL_SIZE + n_name + n_rest;
	}
	free(list);
	return e;
}

/* The archive that is `bytes` (NULL: the file at `path`) */
static bk_zip *zip_open(const char *path, void *bytes, size_t n, bk_err *why)
{
	bk_zip *z = calloc(1, sizeof(*z));
	bk_err e = BK_OK;

	if (!z) {
		free(bytes);
		e = BK_NO_MEMORY;
	} else if ((z->own = bytes) != NULL && !n) {
		e = BK_NOT_A_BOOK;
	} else if (!(z->file = bytes ? fmemopen(bytes, n, "rb") : fopen(path, "rb"))) {
		e = bytes ? BK_NO_MEMORY : BK_NO_FILE;
	} else if (fseek(z->file, 0, SEEK_END) != 0 || (z->length = ftell(z->file)) < 0) {
		e = BK_READ;
	} else {
		e = read_list(z);
		/* A file that starts as an archive and has no end record is one
		 * that was cut: a copy that did not finish */
		if (e == BK_NOT_A_BOOK) {
			unsigned char head[4];

			if (z->length >= 4 && read_at(z->file, 0, head, 4) && rd32(head) == 0x04034b50u)
				e = BK_DAMAGED;
		}
	}
	if (why)
		*why = e;
	if (e != BK_OK) {
		bk_zip_close(z);
		return NULL;
	}
	return z;
}

void bk_zip_close(bk_zip *z)
{
	if (!z)
		return;
	for (int i = 0; i < z->count; i++)
		free(z->entries[i].name);
	free(z->entries);
	if (z->file)
		fclose(z->file);
	free(z->own);
	free(z);
}

bk_zip *bk_zip_open(const char *path, bk_err *why)
{
	return zip_open(path, NULL, 0, why);
}

bk_zip *bk_zip_open_bytes(void *bytes, size_t n, bk_err *why)
{
	if (!bytes) {
		if (why)
			*why = BK_NO_MEMORY;
		return NULL;
	}
	return zip_open(NULL, bytes, n, why);
}

int bk_zip_count(const bk_zip *z)
{
	return z ? z->count : 0;
}

const char *bk_zip_name(const bk_zip *z, int i)
{
	return z && i >= 0 && i < z->count ? z->entries[i].name : NULL;
}

size_t bk_zip_size(const bk_zip *z, int i)
{
	return z && i >= 0 && i < z->count ? z->entries[i].size : 0;
}

static int same_but_case(const char *a, const char *b)
{
	for (;; a++, b++) {
		unsigned char x = (unsigned char)*a, y = (unsigned char)*b;

		if (x >= 'A' && x <= 'Z') x += 'a' - 'A';
		if (y >= 'A' && y <= 'Z') y += 'a' - 'A';
		if (x != y)
			return 0;
		if (!x)
			return 1;
	}
}

int bk_zip_find(const bk_zip *z, const char *name)
{
	if (!z || !name)
		return -1;
	for (int i = 0; i < z->count; i++)
		if (strcmp(z->entries[i].name, name) == 0)
			return i;
	for (int i = 0; i < z->count; i++)
		if (same_but_case(z->entries[i].name, name))
			return i;
	return -1;
}

/* The most packed bytes that a deflated file of `size` bytes is read from.
 * Deflate's worst is a literal at 9 bits, an eighth more than the byte
 * (stored blocks are 5 bytes more in 65535), and a little for the blocks'
 * heads. A file with more than that is stuffed, not packed. */
static uint64_t packed_most(size_t size)
{
	return (uint64_t)size + size / 8 + 4096;
}

/* File `i` whole, or with `head` its first `most` bytes at the most, which
 * no CRC-32 can be held to */
static void *read_file(bk_zip *z, int i, size_t most, int head, size_t *n, bk_err *why)
{
	unsigned char local[LOCAL_SIZE], *out = NULL, *packed = NULL;
	const entry *en;
	uint64_t data;
	bk_err e = BK_OK;
	size_t want, have;

	if (n)
		*n = 0;
	if (!z || i < 0 || i >= z->count) {
		e = BK_NO_FILE;
		goto done;
	}
	en = &z->entries[i];
	if (en->locked) {
		e = BK_LOCKED;
		goto done;
	}
	if (en->method != 0 && en->method != 8) {
		e = BK_NOT_A_BOOK;
		goto done;
	}
	/* The packed bytes are held in memory too, so the limit is theirs as well */
	if (!head && (en->size > most || (en->method == 8 && en->packed > packed_most(most)))) {
		e = BK_TOO_LARGE;
		goto done;
	}
	want = en->size > most ? most : en->size;
	if ((uint64_t)en->at + LOCAL_SIZE > (uint64_t)z->length) {
		e = BK_DAMAGED;
		goto done;
	}
	if (!read_at(z->file, (long)en->at, local, LOCAL_SIZE)) {
		e = BK_READ;
		goto done;
	}
	if (rd32(local) != 0x04034b50u) {
		e = BK_DAMAGED;
		goto done;
	}
	/* The list's sizes are the ones held to: a local header may leave its
	 * own at 0, with the true ones after the data */
	data = (uint64_t)en->at + LOCAL_SIZE + rd16(local + 26) + rd16(local + 28);
	if (data + en->packed > (uint64_t)z->length || (en->method == 0 && en->packed != en->size)) {
		e = BK_DAMAGED;
		goto done;
	}
	out = malloc(want + 1);
	if (!out) {
		e = BK_NO_MEMORY;
		goto done;
	}
	have = want;
	if (en->method == 0) {
		if (!read_at(z->file, (long)data, out, want))
			e = BK_READ;
	} else {
		/* A part of a file is in no more packed bytes than twice its own
		 * and a little (a stream that packs worse gives fewer bytes, which
		 * a head may be) */
		size_t in = !head || en->packed < want * 2 + 4096 ? en->packed : want * 2 + 4096;
		int whole = 0;

		packed = malloc(in ? in : 1);
		if (!packed) {
			e = BK_NO_MEMORY;
		} else if (!read_at(z->file, (long)data, packed, in)) {
			e = BK_READ;
		} else {
			have = inflate_run(packed, in, out, want, head, &whole);
			if (!head && !whole)
				e = BK_DAMAGED;
			else if (head && !have && want)
				e = BK_DAMAGED;
		}
		free(packed);
	}
	if (e == BK_OK && !head && (uint32_t)bk_crc32(0, out, en->size) != en->crc)
		e = BK_DAMAGED;
	if (e == BK_OK) {
		out[have] = 0;
		if (n)
			*n = have;
	}
done:
	if (why)
		*why = e;
	if (e != BK_OK) {
		free(out);
		return NULL;
	}
	return out;
}

void *bk_zip_read(bk_zip *z, int i, size_t most, size_t *n, bk_err *why)
{
	return read_file(z, i, most, 0, n, why);
}

void *bk_zip_read_head(bk_zip *z, int i, size_t most, size_t *n)
{
	return read_file(z, i, most, 1, n, NULL);
}
