// SPDX-License-Identifier: GPL-2.0+
/*
 * zyquick: the kernel straight from the card by the quick record (zyquick.h), unpacked while it is read. A TRIAL.
 *
 * Called at the end of the board's late init, before the boot script. It takes the short way only when all of this is so:
 *  - a plain start: not a charger's, not one after the chip's own reset (zy_charge, zy_reset);
 *  - the record is whole (its sum);
 *  - every place the script would have looked at is as it was when the record was written (the guards): the boot
 *    partition's folder, the slot's folder, bootstate.txt, theme.txt, the panel's file and the folder of its parts;
 *  - the tree and the kernel read back with the sums they had.
 * In every other case it returns, and the script starts the handheld as ever. Three sectors of the card are written: the record's first, which
 * gets the word that it was used, so a record is good for one start (q_word); and once, on this loader's first start on a card, the first
 * of copies 2 and 1, which makes today's loader the next one (q_trial).
 * On a chip or a memory that this was not proven with (zyquick_known) nothing of it runs, not even a read, and Linux is not told of it.
 */
#include <blk.h>
#include <bootstage.h>
#include <command.h>
#include <cpu_func.h>
#include <dm.h>
#include <dwmmc.h>
#include <env.h>
#include <malloc.h>
#include <memalign.h>
#include <mmc.h>
#include <time.h>
#include <asm/cache.h>
#include <asm/io.h>
#include <linux/delay.h>
#include <linux/string.h>
#include <u-boot/crc.h>
#include "zyquick.h"

#define ZYQ_KERNEL	0x02200000UL	/* where the script has it too; 2 MiB aligned, so booti leaves it there */
#define ZYQ_ROOM	(28UL << 20)	/* not up to 0x03f00000: U-Boot's first memory (its time marks) stays there without the move */
#define ZYQ_TREE	0x0a200000UL
#define ZYQ_PACKED	0x0c000000UL	/* the packed file as it comes in */
#define ZYQ_MAX		(16UL << 20)
#define ZYQ_STEP	4096		/* one descriptor */

struct zyq_desc { u32 flags, len, addr, next; };
#define D_OWN	BIT(31)
#define D_CH	BIT(4)
#define D_FS	BIT(3)
#define D_LD	BIT(2)
#define D_DIC	BIT(1)
#define INT_BAD	(DWMCI_INTMSK_RE | DWMCI_INTMSK_RCRC | DWMCI_INTMSK_RTO | DWMCI_INTMSK_DCRC | DWMCI_INTMSK_DRTO | \
		 DWMCI_INTMSK_HTO | DWMCI_INTMSK_FRUN | DWMCI_INTMSK_HLE | DWMCI_INTMSK_SBE | DWMCI_INTMSK_EBE)

static struct mmc *q_mmc;
static struct dwmci_host *q_host;
static struct zyq_desc *q_desc;
static const struct zyq_rec *q_rec;
static int q_ext, q_n, q_at;		/* the piece being read, its descriptors, the next one looked at */
static bool q_busy;
static u8 *q_to;			/* where the piece begins */
static u32 q_crc;
static size_t q_left;			/* bytes of the file whose sum is not taken yet */

/* The card's own controller, by its address (never the inside memory's), with its DMA as this file uses it; or none */
static struct mmc *q_card(void)
{
	int i;

	/* 1 is the card's slot on our boards */
	for (i = 1; i >= 0; i--) {
		struct mmc *m = find_mmc_device(i);
		struct dwmci_host *h = m ? m->priv : NULL;

		if (h && h->ioaddr == (void *)0xff370000) return h->fifo_mode || h->dma_64bit_address ? NULL : m;
	}
	return NULL;
}

/* Proven: the plain RK3326 with DDR3, a genuine R36S. Two registers are read, as the start before this one reads them too (px30s_dmc_fsp.c):
 * a PX30S or RK3326S has both of DDR_GRF_CON1's bits 15:14 set; the memory's kind is in PMUGRF_OS_REG2 and 3, 3 is DDR3 */
bool zyquick_known(void)
{
	return ((readl(0xff630004UL) >> 14) & 3) != 3 &&
	       (((readl(0xff010208UL) >> 13) & 7) | ((readl(0xff01020cUL) >> 12) & 3) << 3) == 3;
}

static void q_mark(const char *s) { bootstage_mark_name(BOOTSTAGE_ID_ALLOC, s); }

/* The chip's own CRC32 (zlib's polynomial): 8 bytes a time */
static u32 q_crc32(u32 c, const u8 *p, size_t n)
{
	c = ~c;
	for (; n >= 8; n -= 8, p += 8)
		asm volatile(".arch_extension crc\n\tcrc32x %w0, %w0, %x1" : "+r"(c) : "r"(*(const u64 *)p));
	for (; n; n--, p++)
		asm volatile(".arch_extension crc\n\tcrc32b %w0, %w0, %w1" : "+r"(c) : "r"((u32)*p));
	return ~c;
}

static bool q_until(u32 reg, u32 mask, u32 want, ulong us)
{
	ulong t = timer_get_us();

	while ((dwmci_readl(q_host, reg) & mask) != want)
		if (timer_get_us() - t > us) return false;
	return true;
}

/* One long read begun: the card and the controller go on by themselves */
static int q_begin(u32 lba, u32 n, u8 *to)
{
	int i;

	q_n = DIV_ROUND_UP(n * 512, ZYQ_STEP);
	for (i = 0; i < q_n; i++) {
		u32 len = min_t(u32, ZYQ_STEP, n * 512 - i * ZYQ_STEP);

		q_desc[i].flags = D_OWN | D_CH | (i ? 0 : D_FS) | (i == q_n - 1 ? D_LD : D_DIC);
		q_desc[i].len = len;
		q_desc[i].addr = (u32)(ulong)(to + (ulong)i * ZYQ_STEP);
		q_desc[i].next = (u32)(ulong)&q_desc[i == q_n - 1 ? 0 : i + 1];
	}
	flush_dcache_range((ulong)q_desc, ALIGN((ulong)(q_desc + q_n), ARCH_DMA_MINALIGN));
	invalidate_dcache_range((ulong)to, ALIGN((ulong)to + n * 512, ARCH_DMA_MINALIGN));
	if (!q_until(DWMCI_STATUS, DWMCI_BUSY, 0, 500000)) return -1;
	dwmci_writel(q_host, DWMCI_CTRL, dwmci_readl(q_host, DWMCI_CTRL) | DWMCI_CTRL_FIFO_RESET | DWMCI_CTRL_DMA_RESET);
	if (!q_until(DWMCI_CTRL, DWMCI_CTRL_FIFO_RESET | DWMCI_CTRL_DMA_RESET, 0, 10000)) return -2;
	dwmci_writel(q_host, DWMCI_RINTSTS, DWMCI_INTMSK_ALL);
	/* IDINTEN stays as the driver set it once: the script's own reads wait for the flags it lets through */
	dwmci_writel(q_host, DWMCI_IDSTS, 0xffffffff);
	dwmci_writel(q_host, DWMCI_DBADDR, (u32)(ulong)q_desc);
	dwmci_writel(q_host, DWMCI_CTRL, dwmci_readl(q_host, DWMCI_CTRL) | DWMCI_IDMAC_EN | DWMCI_DMA_EN);
	dwmci_writel(q_host, DWMCI_BMOD, dwmci_readl(q_host, DWMCI_BMOD) | DWMCI_BMOD_IDMAC_FB | DWMCI_BMOD_IDMAC_EN);
	dwmci_writel(q_host, DWMCI_BLKSIZ, 512);
	dwmci_writel(q_host, DWMCI_BYTCNT, n * 512);
	dwmci_writel(q_host, DWMCI_CMDARG, lba);
	q_to = to; q_at = 0; q_busy = true;
	dwmci_writel(q_host, DWMCI_CMD, DWMCI_CMD_START | DWMCI_CMD_USE_HOLD_REG | DWMCI_CMD_PRV_DAT_WAIT | DWMCI_CMD_CHECK_CRC |
		     DWMCI_CMD_RESP_EXP | DWMCI_CMD_DATA_EXP | MMC_CMD_READ_MULTIPLE_BLOCK);
	return 0;
}

/* The piece is in: the controller's DMA off again, the card told to stop */
static int q_stop(bool good)
{
	struct mmc_cmd c = { .cmdidx = MMC_CMD_STOP_TRANSMISSION, .resp_type = MMC_RSP_R1b };

	q_busy = false;
	if (good && !q_until(DWMCI_RINTSTS, DWMCI_INTMSK_DTO, DWMCI_INTMSK_DTO, 500000)) good = false;
	if (dwmci_readl(q_host, DWMCI_RINTSTS) & INT_BAD) good = false;
	dwmci_writel(q_host, DWMCI_BMOD, dwmci_readl(q_host, DWMCI_BMOD) & ~DWMCI_BMOD_IDMAC_EN);
	dwmci_writel(q_host, DWMCI_CTRL, dwmci_readl(q_host, DWMCI_CTRL) & ~(DWMCI_IDMAC_EN | DWMCI_DMA_EN));
	if (!good) {
		/* what is left of the read is thrown away, so the next command finds the controller free */
		dwmci_writel(q_host, DWMCI_CTRL, dwmci_readl(q_host, DWMCI_CTRL) | DWMCI_CTRL_FIFO_RESET | DWMCI_CTRL_DMA_RESET);
		q_until(DWMCI_CTRL, DWMCI_CTRL_FIFO_RESET | DWMCI_CTRL_DMA_RESET, 0, 10000);
	}
	dwmci_writel(q_host, DWMCI_RINTSTS, DWMCI_INTMSK_ALL);
	if (mmc_send_cmd(q_mmc, &c, NULL)) good = false;
	return good ? 0 : -1;
}

#include "zylz4.h"
/* The unpacker needs input up to p: look which descriptors the controller has given back, take their sum, say so */
static int zyl_wait(const u8 *p)
{
	ulong t = timer_get_us();

	while (zyl_have < p) {
		int from = q_at;
		const u8 *b = q_to + (ulong)from * ZYQ_STEP;

		if (!q_busy) return -1;
		while (q_at < q_n) {
			volatile struct zyq_desc *d = &q_desc[q_at];
			ulong line = (ulong)d & ~(ulong)(ARCH_DMA_MINALIGN - 1);

			invalidate_dcache_range(line, line + ARCH_DMA_MINALIGN);
			if (d->flags & D_OWN) break;
			q_at++;
		}
		if (q_at == from) {
			if ((dwmci_readl(q_host, DWMCI_RINTSTS) & INT_BAD) || timer_get_us() - t > 1000000) {
				q_stop(false);
				return -1;
			}
			continue;
		}
		t = timer_get_us();
		{
			/* a piece's last descriptor may be a short one */
			const u8 *end = q_to + (ulong)q_rec->k[q_ext].n * 512;
			size_t n = min_t(size_t, (size_t)(q_at - from) * ZYQ_STEP, end - b);

			/* lines the processor took ahead by itself are old */
			invalidate_dcache_range((ulong)b, (ulong)b + n);
			n = min(n, q_left);
			q_crc = q_crc32(q_crc, b, n);
			q_left -= n;
			zyl_have = b + n;
		}
		if (q_at == q_n) {
			const struct zyq_ext *e = &q_rec->k[++q_ext];
			u8 *next = q_to + (ulong)q_rec->k[q_ext - 1].n * 512;

			if (q_stop(true)) return -1;
			if (q_left && (q_ext >= ZYQ_KEXT || !e->n || q_begin(e->lba, e->n, next))) return -1;
		}
	}
	return 0;
}

static bool q_read(struct blk_desc *b, u32 lba, u32 n, void *to)
{
	return n && lba + n > lba && lba + n <= b->lba && blk_dread(b, lba, n, to) == n;
}

/* A record's pieces hold size bytes, each inside the card */
static bool q_pieces(struct blk_desc *b, const struct zyq_ext *e, int max, u32 size)
{
	u64 sum = 0;
	int i;

	for (i = 0; i < max && e[i].n; i++) {
		if (e[i].n > ZYQ_MAX / 512 || e[i].lba >= b->lba || e[i].n > b->lba - e[i].lba) return false;
		sum += (u64)e[i].n * 512;
	}
	return size && sum >= size && sum - size < 65536 && sum <= ZYQ_MAX;
}

/* The record is good for one start: a word takes the place of its first sector, and is read back from the card. Nothing new runs before that */
static bool q_word(struct blk_desc *b, const struct zyq_rec *r, const char *magic)
{
	ALLOC_CACHE_ALIGN_BUFFER(u8, z, 512);
	struct zyq_word w = { .bad = r->bad, .kcrc = r->kcrc };
	int i;

	memcpy(w.magic, magic, 8);
	memset(z, 0, 512);
	memcpy(z, &w, sizeof(w));
	if (blk_dwrite(b, ZYQ_LBA, 1, z) != 1) return false;
	blkcache_invalidate(b->uclass_id, b->devnum);
	memset(z, 0xff, 512);
	if (blk_dread(b, ZYQ_LBA, 1, z) != 1 || memcmp(z, &w, sizeof(w))) return false;
	for (i = sizeof(w); i < 512; i++) if (z[i]) return false;
	return true;
}

/* A record that does not fit the card any more is no start that failed: the word says so, for Linux's count. If it does not get there, it counts as one */
static int q_refuse(struct blk_desc *b, const struct zyq_rec *r, int n) { q_word(b, r, ZYQ_NONE); return n; }

static int q_run(void)
{
	ALLOC_CACHE_ALIGN_BUFFER(u8, sec, 1024);
	struct blk_desc *b;
	struct zyq_rec *r;
	u8 *buf = (u8 *)ZYQ_PACKED, *to;
	char cmd[64];
	long n;
	int i;

	if (env_get("zy_charge") || env_get("zy_reset")) return -1;
	q_mmc = q_card();
	if (!q_mmc || mmc_init(q_mmc) || !IS_SD(q_mmc) || !q_mmc->high_capacity) return -2;
	q_mark("zyq:card");
	q_host = q_mmc->priv;
	b = mmc_get_blk_desc(q_mmc);
	if (!b || !q_read(b, ZYQ_LBA, 2, sec)) return -3;
	r = malloc(sizeof(*r));
	if (!r) return -4;
	memcpy(r, sec, sizeof(*r));
	BUILD_BUG_ON(sizeof(*r) != 1024);
	if (memcmp(r->magic, ZYQ_MAGIC, 8) || crc32(0, (u8 *)r + 12, 1024 - 12) != r->crc || r->args[sizeof(r->args) - 1]) return -5;
	/* The restart chip armed as the script does it (zypmicrst says why), before anything new: the watchdog's restart after a hang takes the
	 * card's power away too. A board without the line says so and goes on. The script arms it again */
	run_command("zypmicrst", 0);
	if (!q_word(b, r, ZYQ_USED)) return -16;
	q_mark("zyq:used");
	if (!q_pieces(b, r->k, ZYQ_KEXT, r->ksize) || !q_pieces(b, r->d, ZYQ_DEXT, r->dsize)) return q_refuse(b, r, -6);
	for (i = 0; i < ZYQ_GUARDS && r->g[i].n; i++)
		if (r->g[i].n > 256 || !q_read(b, r->g[i].lba, r->g[i].n, buf) || q_crc32(0, buf, r->g[i].n * 512) != r->g[i].crc) {
			printf("zyquick: place %d is another one\n", i);
			return q_refuse(b, r, -7);
		}
	for (i = 0, to = (u8 *)ZYQ_TREE; i < ZYQ_DEXT && r->d[i].n; to += r->d[i].n * 512, i++)
		if (!q_read(b, r->d[i].lba, r->d[i].n, to)) return q_refuse(b, r, -8);
	if (q_crc32(0, (u8 *)ZYQ_TREE, r->dsize) != r->dcrc) return q_refuse(b, r, -9);
	q_mark("zyq:checked");
#if ZYQ_DISARM == 3
	/* a TEST: the hang on purpose of a loader for people, which has only the word to come back by */
	q_mark("zyq:hang");
	for (;;) asm volatile("nop");
#endif

	q_desc = memalign(ARCH_DMA_MINALIGN, ALIGN((ZYQ_MAX / ZYQ_STEP) * sizeof(*q_desc), ARCH_DMA_MINALIGN));
	if (!q_desc) return -10;
	q_rec = r; q_left = r->ksize; q_crc = 0; q_ext = 0; zyl_have = buf;
	if (q_begin(r->k[0].lba, r->k[0].n, buf)) { q_stop(false); n = -11; goto bad; }
	n = zyl_frame(buf, r->ksize, (u8 *)ZYQ_KERNEL, ZYQ_ROOM);
	/* The last bytes too: the sum is of the whole file */
	if (n > 0 && zyl_wait(buf + r->ksize)) n = -12;
	if (q_busy) q_stop(n > 0);
	if (n < 0 || q_crc != r->kcrc || memcmp((u8 *)ZYQ_KERNEL + 56, "ARM\x64", 4)) { if (n >= 0) n = -13; goto bad; }
	q_mark("zyq:kernel");
	env_set("bootargs", r->args);
	snprintf(cmd, sizeof(cmd), "booti %lx - %lx", ZYQ_KERNEL, ZYQ_TREE);
	run_command(cmd, 0);
	n = -14;
bad:
	/* The card from its beginning again for the script */
	q_mmc->has_init = 0;
	if (mmc_init(q_mmc)) {
		/* no card, no script: U-Boot would wait at its prompt for ever, with the watchdog kept quiet. A restart takes the card's power away */
		q_mark("zyq:card gone");
		do_reset(NULL, 0, 0, NULL);
	}
	return n;
}

#if ZYQ_DISARM == 1 || ZYQ_DISARM == 2
/* Where this loader itself lies: 16384, copy 1, or 26624, the place that the first loader tries when copies 1 and 2 have no LOADER */
#ifndef ZYQ_SELF
#define ZYQ_SELF	16384
#endif
/* 1 and 2: a TEST loader (2 hangs on purpose after it). It takes itself away before it does anything new: a hang from here on ends with the watchdog, and the first
 * loader finds no LOADER there and takes copy 2, today's. Linux writes the sector back after a good start. */
static bool q_disarm(void)
{
	ALLOC_CACHE_ALIGN_BUFFER(u8, sec, 512);
	struct mmc *m = q_card();
	struct blk_desc *b;
	int i;

	if (!m || mmc_init(m) || !(b = mmc_get_blk_desc(m))) return false;
	if (blk_dread(b, 18432, 1, sec) != 1 || memcmp(sec, "LOADER", 6)) { q_mark("zyq:no copy 2"); return false; }
	memset(sec, 0, 512);
	if (blk_dwrite(b, ZYQ_SELF, 1, sec) != 1) { q_mark("zyq:self NOT off"); return false; }
	/* from the card, not from what U-Boot remembers of it */
	blkcache_invalidate(b->uclass_id, b->devnum);
	memset(sec, 0xff, 512);
	if (blk_dread(b, ZYQ_SELF, 1, sec) != 1) { q_mark("zyq:self not read"); return false; }
	for (i = 0; i < 512; i++) if (sec[i]) { q_mark("zyq:self NOT off"); return false; }
	q_mark("zyq:self off");
	/* the watchdog's restart is the power chip's from here on, so the card begins from no power too */
	run_command("zypmicrst", 0);
	return true;
}
#endif

#define ZYQ_COPY1	16384
#define ZYQ_COPY2	18432
#define ZYQ_TRIAL	"ZYQTRIAL"	/* quickload.sh puts it where copy 1 has LOADER */

/* One copy of today's loader gets its first sector back, read back from the card */
static bool q_back(struct blk_desc *b, u32 to, const u8 *sec)
{
	ALLOC_CACHE_ALIGN_BUFFER(u8, got, 512);

	if (blk_dwrite(b, to, 1, sec) != 1) return false;
	/* from the card, not from what U-Boot remembers of it */
	blkcache_invalidate(b->uclass_id, b->devnum);
	memset(got, 0, 512);
	return blk_dread(b, to, 1, got) == 1 && !memcmp(sec, got, 512);
}

/* This loader's first start on a card is good for ONE start. Before anything new runs, copies 2 and 1 of today's loader get their first sector
 * back, from copy 3 or 4, so after a hang from here on the first loader takes copy 1. Linux takes both away for good when this start has come home.
 * Copy 2 goes first, while the word still stands at copy 1: a power cut in that write is followed by one more trial, and one in the write at copy 1
 * by copy 2. False: the word is there and could not be taken away. Then nothing new runs, and the script starts the handheld */
static bool q_trial(void)
{
	ALLOC_CACHE_ALIGN_BUFFER(u8, sec, 512);
	struct mmc *m = q_card();
	struct blk_desc *b;
	u32 from;
	int i;

	/* The charging screen is no start: the trial waits for one */
	if (env_get("zy_charge")) return true;
	if (!m || mmc_init(m) || !(b = mmc_get_blk_desc(m)) || blk_dread(b, ZYQ_COPY1, 1, sec) != 1) return true;
	if (memcmp(sec, ZYQ_TRIAL, 8)) return true;
	for (i = 8; i < 512; i++) if (sec[i]) return true;
	for (from = 20480; from <= 22528; from += 2048)
		if (blk_dread(b, from, 1, sec) == 1 && !memcmp(sec, "LOADER", 6)) break;
	if (from > 22528) { q_mark("zyq:trial, no copy"); return false; }
	if (!q_back(b, ZYQ_COPY2, sec) || !q_back(b, ZYQ_COPY1, sec)) { q_mark("zyq:trial NOT back"); return false; }
	q_mark("zyq:trial");
	/* the watchdog's restart is the power chip's from here on, so the card begins from no power too */
	run_command("zypmicrst", 0);
	return true;
}

void zyquick_boot(void)
{
	char s[24];
	int n;

	if (!zyquick_known()) { q_mark("zyq:not this board"); return; }

#if ZYQ_DISARM == 1 || ZYQ_DISARM == 2
	/* no way back, no trial: nothing new runs, the script starts the handheld */
	if (!q_disarm()) { printf("zyquick: not taken away, so not tried\n"); return; }
#endif
#if ZYQ_DISARM == 2
	/* the hang on purpose: nothing keeps the watchdog quiet in here */
	q_mark("zyq:hang");
	for (;;) asm volatile("nop");
#endif
	if (!q_trial()) { printf("zyquick: copy 1 is not back, so not tried\n"); return; }
#if ZYQ_DISARM == 4
	/* a TEST: the hang on purpose right behind the trial's write */
	q_mark("zyq:hang");
	for (;;) asm volatile("nop");
#endif
	n = q_run();

	snprintf(s, sizeof(s), "zyq:no %d", n);
	q_mark(strdup(s));
	printf("zyquick: %d, the script goes on\n", n);
}
