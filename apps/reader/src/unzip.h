/* SPDX-License-Identifier: MIT */
/* unzip.h: read the files of a zip archive, which is what an EPUB is.
 *
 * The reader's own, with no library under it: the archive's list (its
 * central directory), stored and deflated files, each checked against its
 * CRC-32. It never writes a file and never trusts a number the archive
 * gives: a file comes out at exactly the size the list says or not at all,
 * and the caller says the most it will take, so an archive made to fill the
 * memory fills nothing.
 *
 * Not read: archives over 4 GB or with more than 65535 files (zip64), files
 * split over disks, and methods other than stored and deflate. An encrypted
 * file is listed and not read (BK_LOCKED). */
#ifndef BOOKS_UNZIP_H
#define BOOKS_UNZIP_H

#include <stddef.h>

#include "err.h"

typedef struct bk_zip bk_zip;

/* Open the archive at `path` and read its list. NULL where it cannot, with
 * the reason in *why (which may be NULL). */
bk_zip *bk_zip_open(const char *path, bk_err *why);

/* The two tables this file makes at their first use, made now. Nothing else
 * here is shared between two files that are open, so a program that reads
 * files on a second thread calls this once before that thread starts. */
void bk_zip_tables(void);

/* The same for an archive that is `n` bytes in memory (from malloc), which
 * are the archive's own from this call on: freed as it closes, and here
 * where it does not open. */
bk_zip *bk_zip_open_bytes(void *bytes, size_t n, bk_err *why);

/* Close it. NULL does nothing. */
void bk_zip_close(bk_zip *zip);

/* How many files it lists */
int bk_zip_count(const bk_zip *zip);

/* The name of file `i` as the archive writes it ("OEBPS/content.opf"), for
 * as long as the archive is open; NULL for an `i` it does not have. */
const char *bk_zip_name(const bk_zip *zip, int i);

/* The size of file `i` once read, in bytes; 0 for an `i` it does not have */
size_t bk_zip_size(const bk_zip *zip, int i);

/* The file named `name`: by the same bytes first, then with no regard to
 * the case of ASCII letters, as books name their own files carelessly.
 * -1 where there is none. */
int bk_zip_find(const bk_zip *zip, const char *name);

/* Read file `i` whole: its bytes in memory from malloc, a 0 after the last
 * that is not counted, and their count in *n. NULL where it cannot, with
 * the reason in *why: larger than `most` bytes (BK_TOO_LARGE), the card
 * (BK_READ), anything that does not add up (BK_DAMAGED), a lock
 * (BK_LOCKED). `n` and `why` may be NULL. */
void *bk_zip_read(bk_zip *zip, int i, size_t most, size_t *n, bk_err *why);

/* The start of file `i`: its first `most` bytes, or all of it where it is
 * shorter, in memory from malloc with a 0 after the last and their count in
 * *n. For what stands at a file's start (a picture's size), with no need
 * to read the file: of a packed file only as much is read and unpacked as
 * gives those bytes. A part has no CRC-32 to be held to, so these bytes are
 * not checked; a stream that breaks off gives the bytes before the break.
 * NULL where no byte can be had. */
void *bk_zip_read_head(bk_zip *zip, int i, size_t most, size_t *n);

/* The CRC-32 of `n` bytes, carried on from `crc` (0 to start) */
unsigned long bk_crc32(unsigned long crc, const void *bytes, size_t n);

/* Inflate a raw deflate stream of `in_n` bytes into exactly `out_n` bytes.
 * True only when the stream ends as `out` is full: a stream that gives
 * more or fewer bytes, or breaks any rule of the format, is false. */
int bk_inflate(const unsigned char *in, size_t in_n, unsigned char *out, size_t out_n);

#endif
