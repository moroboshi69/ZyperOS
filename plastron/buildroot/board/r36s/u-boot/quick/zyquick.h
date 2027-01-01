/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * zyquick.h: the quick record, two sectors in the gap before the first loader. Linux writes it (zyquick-write.c) when the
 * running slot is the one that starts next; the loader (zyquick.c) reads the kernel by it, with no script and no file search.
 * GOOD FOR ONE START: before it uses the record, the loader puts a zyq_word in place of its first sector. A start that hangs, crashes
 * or loses its power has no record behind it, so the next one goes by the script; Linux writes a new record at each clean power-off.
 * NOT FOR EVER ON A BOARD WHERE IT NEVER ARRIVES: the word says "used" and keeps the count. A quick start that arrives has
 * ZYQ_ARRIVED on its kernel line. Linux finds "used" and no such word on its line: one more that did not arrive. At ZYQ_TRIES
 * there is no record any more for this kernel; another kernel begins at 0.
 * All numbers little-endian, all places absolute sectors of the card.
 */
#ifndef ZYQUICK_H
#define ZYQUICK_H
#define ZYQ_LBA		8192		/* sectors 409 to 16383 are empty on our cards; 8192 begins a 4 MiB block of its own, so a
					 * write that a cut spoils is not beside the one first loader (64 to 408) nor U-Boot (16384) */
#define ZYQ_MAGIC	"ZYQUICK1"
#define ZYQ_USED	"ZYQUSED1"	/* a zyq_word: the loader took the record and tried */
#define ZYQ_NONE	"ZYQNONE1"	/* a zyq_word: no record, or one that did not fit the card any more */
#define ZYQ_ARRIVED	"zyperos.quick=1"
#define ZYQ_TRIES	2
#define ZYQ_KEXT	24		/* a FAT partition of ours gives a kernel up to 18 pieces */
#define ZYQ_DEXT	4
#define ZYQ_GUARDS	16
struct zyq_ext { uint32_t lba, n; };
/* What the script would have read or searched: any other bytes there, and the script runs as ever */
struct zyq_guard { uint32_t lba, n, crc; };
struct zyq_rec {
	char magic[8];
	uint32_t crc;				/* of all that follows, to the end of the two sectors */
	uint32_t ksize, kcrc;			/* the kernel's file, LZ4 */
	uint32_t dsize, dcrc;			/* its device tree, overlays laid on it */
	struct zyq_ext k[ZYQ_KEXT], d[ZYQ_DEXT];
	struct zyq_guard g[ZYQ_GUARDS];
	char args[1024 - 28 - 8 * (ZYQ_KEXT + ZYQ_DEXT) - 12 * ZYQ_GUARDS - 4];
	uint32_t bad;				/* quick starts of this kernel, one after the other, that did not arrive */
};
/* In the first sector when there is no record; the rest of it is 0 */
struct zyq_word { char magic[8]; uint32_t bad, kcrc; };
#endif
