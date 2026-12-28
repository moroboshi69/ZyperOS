/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * zyquick-write: the quick record for the next start (zyquick.h), from Linux.
 *
 *   zyquick-write tree IN OUT             the running device tree without what the loader adds at each start
 *   zyquick-write record CARD START SLOT DTB-NAME ARGS
 *                                         CARD the whole card (or a picture of it), START the boot partition's first sector;
 *                                         the partition is not mounted, or was synced; ARGS the kernel's line
 *   zyquick-write clear CARD              no record: the next start goes by the script
 *
 * The record is written only when it differs from the one there, and read back. Exit 0: a right record is on the card; 1: none is
 * (and any old one was cleared); 2: the card did not do what it was asked.
 */
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "zyquick.h"

static int card = -1;

static int rd(uint64_t lba, void *to, size_t n)
{
	return pread(card, to, n * 512, (off_t)(lba * 512)) == (ssize_t)(n * 512) ? 0 : -1;
}

static uint32_t crc(uint32_t c, const uint8_t *p, size_t n)
{
	static uint32_t T[256];

	if (!T[1]) for (uint32_t i = 0; i < 256; i++) {
		uint32_t v = i;
		for (int k = 0; k < 8; k++) v = v & 1 ? v >> 1 ^ 0xEDB88320u : v >> 1;
		T[i] = v;
	}
	for (c = ~c; n; n--) c = c >> 8 ^ T[(c ^ *p++) & 255];
	return ~c;
}

static unsigned u16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t u32(const uint8_t *p) { return u16(p) | (uint32_t)u16(p + 2) << 16; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* The boot partition, FAT16 as our cards have it; anything else has no record */
static struct { uint32_t start, fat, root, rootn, data, spc, clusters; uint8_t *table; } F;

static int fat_open(uint32_t start)
{
	uint8_t b[512];
	uint32_t fatsz, total;

	if (rd(start, b, 1) || u16(b + 510) != 0xAA55 || u16(b + 11) != 512 || !b[13] || !b[16]) return -1;
	fatsz = u16(b + 22);
	total = u16(b + 19) ? u16(b + 19) : u32(b + 32);
	if (!fatsz || !u16(b + 17)) return -1;		/* FAT32 */
	F.start = start; F.spc = b[13];
	F.fat = start + u16(b + 14);
	F.root = F.fat + b[16] * fatsz;
	F.rootn = (u16(b + 17) * 32u + 511) / 512;
	F.data = F.root + F.rootn;
	F.clusters = (total - (F.data - start)) / F.spc;
	if (F.clusters < 4085 || F.clusters >= 65525 || (F.clusters + 2) * 2 > fatsz * 512) return -1;
	return (F.table = malloc((size_t)fatsz * 512)) && !rd(F.fat, F.table, fatsz) ? 0 : -1;
}

/* A chain of clusters as pieces of the card, sectors in all at most `want` (0: the whole chain). How many pieces, or -1 */
static int chain(unsigned c, uint32_t want, struct zyq_ext *e, int max)
{
	uint32_t got = 0, steps = 0;
	int n = 0;

	for (; c >= 2 && c < F.clusters + 2; c = u16(F.table + 2 * c)) {
		uint32_t lba = F.data + (c - 2) * F.spc, k = F.spc;

		if (++steps > F.clusters) return -1;		/* a ring */
		if (want && got + k > want) k = want - got;
		if (n && e[n - 1].lba + e[n - 1].n == lba) e[n - 1].n += k;
		else {
			if (n == max) return -1;
			e[n].lba = lba; e[n++].n = k;
		}
		got += k;
		if (want && got == want) return n;
	}
	return want || c < 0xfff8 ? -1 : n;
}

struct ent { unsigned cluster; uint32_t size; int dir; };

/* A name in a folder's sectors (long names by their ASCII letters, and 8.3) */
static int look(const uint8_t *d, size_t bytes, const char *name, struct ent *out)
{
	char lfn[261] = "";

	for (size_t i = 0; i + 32 <= bytes; i += 32) {
		const uint8_t *p = d + i;

		if (!p[0]) break;
		if (p[0] == 0xE5) { lfn[0] = 0; continue; }
		if (p[11] == 0x0F) {
			static const uint8_t at[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
			int o = ((p[0] & 0x1f) - 1) * 13;

			if (o < 0 || o > 247) { lfn[0] = 0; continue; }
			if (p[0] & 0x40) memset(lfn, 0, sizeof lfn);
			for (int k = 0; k < 13; k++) {
				unsigned u = u16(p + at[k]);
				lfn[o + k] = u == 0xffff ? 0 : u < 128 ? (char)u : '?';
			}
			continue;
		}
		if (!(p[11] & 8)) {
			char s[13]; int n = 0;

			for (int k = 0; k < 8 && p[k] != ' '; k++) s[n++] = (char)p[k];
			if (p[8] != ' ') { s[n++] = '.'; for (int k = 8; k < 11 && p[k] != ' '; k++) s[n++] = (char)p[k]; }
			s[n] = 0;
			if (!strcasecmp(lfn[0] ? lfn : s, name)) {
				out->cluster = u16(p + 26); out->size = u32(p + 28); out->dir = !!(p[11] & 16);
				return 0;
			}
		}
		lfn[0] = 0;
	}
	return -1;
}

static struct zyq_rec R;
/* The places the loader looks at, gathered first; guards_fit makes the record's few of them */
static struct zyq_ext G[256];
static int guards;

static int guard(uint32_t lba, uint32_t n)
{
	if (guards == 256 || !n || n > 256) return -1;
	G[guards++] = (struct zyq_ext){ lba, n };
	return 0;
}

static int by_lba(const void *a, const void *b) { uint32_t x = ((const struct zyq_ext *)a)->lba, y = ((const struct zyq_ext *)b)->lba; return (x > y) - (x < y); }

/*
 * Neighbours become one place, the sectors between them too: one read is
 * quicker than two, and the record has room for ZYQ_GUARDS. Always over a gap
 * of up to 16 sectors, and over the smallest gap there is while they are too
 * many. What lies in a gap is another file or nothing, and nobody writes there
 * between the record and the next start; if somebody does, the script runs.
 */
static int guards_fit(void)
{
	qsort(G, guards, sizeof *G, by_lba);
	for (;;) {
		int at = -1;
		uint32_t least = 0;

		for (int i = 0; i + 1 < guards; i++) {
			uint32_t end = G[i].lba + G[i].n, to = G[i + 1].lba + G[i + 1].n, gap = G[i + 1].lba > end ? G[i + 1].lba - end : 0;

			if ((to > end ? to : end) - G[i].lba <= 256 && (at < 0 || gap < least)) { at = i; least = gap; }
		}
		if (at < 0 || (least > 16 && guards <= ZYQ_GUARDS)) break;
		if (G[at + 1].lba + G[at + 1].n > G[at].lba + G[at].n) G[at].n = G[at + 1].lba + G[at + 1].n - G[at].lba;
		memmove(G + at + 1, G + at + 2, (size_t)(guards - at - 2) * sizeof *G);
		guards--;
	}
	if (guards > ZYQ_GUARDS) return -1;
	for (int i = 0; i < guards; i++) {
		uint8_t b[256 * 512];

		if (rd(G[i].lba, b, G[i].n)) return -1;
		R.g[i] = (struct zyq_guard){ G[i].lba, G[i].n, crc(0, b, G[i].n * 512) };
	}
	return 0;
}

/*
 * Where the FAT says which cluster comes after which for this file, to its end
 * mark. A card pulled out in the middle of a copy can have that new and the
 * folder and the bytes old: the file is cut short then, and the script would
 * not lay it as it was laid.
 */
static int guard_links(const struct ent *f)
{
	uint32_t left = f->dir ? F.clusters : (f->size + F.spc * 512 - 1) / (F.spc * 512), last = 0;

	for (unsigned c = f->cluster; left && c >= 2 && c < F.clusters + 2; c = u16(F.table + 2 * c), left--) {
		uint32_t lba = F.fat + c / 256;

		if (lba == last) continue;
		if (guard(last = lba, 1)) return -1;
	}
	return 0;
}

/* A file's or folder's own sectors as guards, and its links */
static int guard_chain(const struct ent *f)
{
	struct zyq_ext e[6];
	int n = chain(f->cluster, f->dir ? 0 : (f->size + 511) / 512, e, 6);

	if (n < 1) return -1;
	for (int i = 0; i < n; i++) if (guard(e[i].lba, e[i].n)) return -1;
	return guard_links(f);
}

/* A file's pieces, its size and its sum */
static int file(const struct ent *f, struct zyq_ext *e, int max, uint32_t *size, uint32_t *sum)
{
	uint8_t *b;
	uint32_t left = f->size, c = 0;
	int n = chain(f->cluster, (f->size + 511) / 512, e, max);

	if (n < 1 || f->dir || !f->size || f->size > 16u << 20) return -1;
	for (int i = 0; i < n; i++) {
		uint32_t k = e[i].n * 512 < left ? e[i].n * 512 : left;

		if (!(b = malloc((size_t)e[i].n * 512))) return -1;
		if (rd(e[i].lba, b, e[i].n)) { free(b); return -1; }
		c = crc(c, b, k); left -= k;
		free(b);
	}
	*size = f->size; *sum = c;
	return left ? -1 : 0;
}

static uint8_t *folder(const struct ent *f, size_t *bytes)
{
	struct zyq_ext e[6];
	int n = f->dir ? chain(f->cluster, 0, e, 6) : -1;
	uint8_t *b;
	size_t at = 0, all = 0;

	for (int i = 0; i < n; i++) all += e[i].n * 512u;
	if (n < 1 || !(b = malloc(all))) return NULL;
	for (int i = 0; i < n; i++) { if (rd(e[i].lba, b + at, e[i].n)) { free(b); return NULL; } at += e[i].n * 512u; }
	*bytes = all;
	return b;
}

/*
 * The parts that the boot script may have laid on the tree, by their own
 * sectors: a card pulled out of a computer while one is copied can have the
 * new data and still the old folder. The ones the script takes on its own,
 * and each one that a line of r36s-boot.txt names (boot-prelude.cmd: zy_panel,
 * zy_board, zy_board_id, zy_light, zy_clone, zy_overlay). One more than the
 * script took does no harm. A part outside of overlays/ is not known here: no
 * record. And the slot's own tree under them, the genuine board's or, with
 * zy_clone, the clones' two, or the one that zy_dtb names.
 */
static int guard_parts(const struct ent *ov, const struct ent *pick, const uint8_t *sd, size_t sn)
{
	static const char *const own[] = { "mipi-panel.dtbo", "panel-4.dtbo" }, *const kind[] = { "panel", "board", "light", "clone" },
		*const tree[] = { "rk3326-gameconsole-r36s-zyperos.dtb", "rk3326-gameconsole-r36s-clone-zyperos.dtb", "rk3326-gameconsole-r36s-y3506-zyperos.dtb" };
	size_t n = 0, tn = 0;
	uint8_t *d = ov ? folder(ov, &n) : NULL;
	char *t = NULL;
	struct ent e;
	int bad = ov && !d, clone = 0;

	for (int i = 0; !bad && d && i < 2; i++) bad = !look(d, n, own[i], &e) && guard_chain(&e);
	if (!bad && pick && pick->size) {
		uint8_t *b;
		struct zyq_ext x[6];
		int k = chain(pick->cluster, (pick->size + 511) / 512, x, 6);

		if (k < 1 || pick->size > 65536 || !(t = calloc(1, pick->size + 512))) bad = 1;
		for (b = (uint8_t *)t; !bad && k > 0; k--, tn++) { bad = rd(x[tn].lba, b, x[tn].n); b += x[tn].n * 512; }
		if (!bad) t[pick->size] = 0;
	}
	for (char *p = !bad && t ? strtok(t, "\r\n") : NULL; p && !bad; p = strtok(NULL, "\r\n")) {
		char *v = strchr(p, '='), name[96];

		if (strncmp(p, "zy_", 3) || !v || !v[1]) continue;
		*v++ = 0;
		if (!strcmp(p, "zy_clone")) clone = 1;
		if (!strcmp(p, "zy_dtb") && !look(sd, sn, v, &e)) bad = guard_chain(&e);
		if (!d) continue;
		if (!strcmp(p, "zy_overlay")) {
			if (strncmp(v, "overlays/", 9)) bad = 1;
			else if (!look(d, n, v + 9, &e)) bad = guard_chain(&e);
			continue;
		}
		for (int i = 0; !bad && i < 4; i++) {
			if ((size_t)snprintf(name, sizeof name, "%s-%s.dtbo", kind[i], v) >= sizeof name) break;
			if (!look(d, n, name, &e)) bad = guard_chain(&e);
		}
	}
	for (int i = clone; !bad && i < 1 + 2 * clone; i++) bad = !look(sd, sn, tree[i], &e) && guard_chain(&e);
	free(d); free(t);
	return bad ? -1 : 0;
}

/* "key=value" in bootstate.txt */
static int state_is(const struct ent *f, const char *key, const char *want)
{
	struct zyq_ext e[1];
	char b[513] = "", line[80];

	if (!f->size || f->size > 512 || chain(f->cluster, 1, e, 1) != 1 || rd(e[0].lba, b, 1)) return 0;
	b[f->size] = 0;
	snprintf(line, sizeof line, "%s=%s", key, want);
	for (char *p = strtok(b, "\r\n"); p; p = strtok(NULL, "\r\n")) if (!strcmp(p, line)) return 1;
	return 0;
}

static int build(uint32_t start, const char *slot, const char *dtb, const char *args)
{
	struct ent st, th, pn, sl, im, dt, zt, ov, sc;
	uint8_t *root, *sd;
	size_t sbytes;

	if (fat_open(start) || !(root = malloc(F.rootn * 512u)) || rd(F.root, root, F.rootn)) return fprintf(stderr, "zyquick: no FAT16 boot partition\n"), -1;
#define ROOT(n, e) look(root, F.rootn * 512u, n, e)
	/* Only a slot that starts plainly: a trial start is counted by the script, a test word is taken out by it */
	if (ROOT("bootstate.txt", &st) || !state_is(&st, "slot", slot) || !state_is(&st, "trial", "0")) return fprintf(stderr, "zyquick: slot %s does not start plainly\n", slot), -1;
	if (!ROOT("zytest.txt", &zt)) return fprintf(stderr, "zyquick: a test word waits\n"), -1;
	if (ROOT(slot, &sl) || !(sd = folder(&sl, &sbytes))) return -1;
	if (look(sd, sbytes, "Image", &im) || file(&im, R.k, ZYQ_KEXT, &R.ksize, &R.kcrc)) return fprintf(stderr, "zyquick: the kernel has no place that fits\n"), -1;
	if (ROOT(dtb, &dt) || file(&dt, R.d, ZYQ_DEXT, &R.dsize, &R.dcrc)) return fprintf(stderr, "zyquick: no %s\n", dtb), -1;
	{
		uint8_t m[512];

		if (rd(R.k[0].lba, m, 1) || u32(m) != 0x184D2204u) return fprintf(stderr, "zyquick: the kernel is not LZ4\n"), -1;
	}
	if (guard(F.root, F.rootn) || guard_chain(&sl) || guard_chain(&st) || guard_links(&im)) return -1;
	/* The panel's part, laid on the tree at the start this one is from */
	{
		int o = !ROOT("overlays", &ov), p = !ROOT("r36s-boot.txt", &pn);

		if ((o && guard_chain(&ov)) || guard_parts(o ? &ov : NULL, p ? &pn : NULL, sd, sbytes)) return fprintf(stderr, "zyquick: the tree's parts have no place that fits\n"), -1;
	}
	/* And the script that lays them */
	if (ROOT("boot.scr", &sc) || guard_chain(&sc)) return -1;
	if (!ROOT("theme.txt", &th) && guard_chain(&th)) return -1;
	if (!ROOT("r36s-boot.txt", &pn) && guard_chain(&pn)) return -1;
#undef ROOT
	if (guards_fit()) return fprintf(stderr, "zyquick: the files lie in too many places\n"), -1;
	if (strlen(args) >= sizeof R.args || !strstr(args, "root=")) return fprintf(stderr, "zyquick: a kernel line that does not fit\n"), -1;
	strcpy(R.args, args);
	return 0;
}

/* The quick starts that did not arrive, from what is in the first sector now. kcrc: of the kernel to count for, or NULL: the one it is about */
static uint32_t missed(const uint8_t *b, int arrived, uint32_t *kcrc)
{
	uint32_t n = 0, k = 0;

	if (!memcmp(b, ZYQ_MAGIC, 8)) { n = u32(b + offsetof(struct zyq_rec, bad)); k = u32(b + offsetof(struct zyq_rec, kcrc)); }
	else {
		n = u32(b + offsetof(struct zyq_word, bad)); k = u32(b + offsetof(struct zyq_word, kcrc));
		if (!memcmp(b, ZYQ_USED, 8)) n = arrived ? 0 : n + 1;
	}
	if (*kcrc && *kcrc != k) return 0;
	*kcrc = k;
	return n;
}

/* The record good for one start (zyquick.h). The second sector first and forced onto the card, then the first with the magic and the sum: a cut at
 * any point leaves the old record, none, or one whose sum is wrong, and the script starts. rec 0, or a kernel that did not arrive too often: the word
 * "none" with the count in the first sector, the second as it was. 0: a record is there, 1: none, 2: something went wrong */
static int put(int rec, int arrived)
{
	uint8_t *b, *n;
	uint32_t k = rec ? R.kcrc : 0;
	int ok, i, two;

	if (posix_memalign((void **)&b, 4096, 1024) || posix_memalign((void **)&n, 4096, 1024) || rd(ZYQ_LBA, b, 2)) return 2;
	/* The first sector is ours or empty; behind an empty one the second may be left of a record that was used */
	if (memcmp(b, ZYQ_MAGIC, 8) && memcmp(b, ZYQ_USED, 8) && memcmp(b, ZYQ_NONE, 8))
		for (i = 0; i < 512; i++) if (b[i]) { fprintf(stderr, "zyquick: something else is in its place\n"); return 2; }
	R.bad = missed(b, arrived, &k);
	if (rec && R.bad >= ZYQ_TRIES) { fprintf(stderr, "zyquick: %u quick starts of this kernel did not arrive: no more\n", R.bad); rec = 0; }
	memset(n, 0, 1024);
	if (rec) {
		memcpy(R.magic, ZYQ_MAGIC, 8);
		R.crc = crc(0, (uint8_t *)&R + 12, sizeof R - 12);
		memcpy(n, &R, 1024);
	} else {
		struct zyq_word w = { .bad = R.bad, .kcrc = k };

		memcpy(w.magic, ZYQ_NONE, 8); memcpy(n, &w, sizeof w);
	}
	two = rec ? 1024 : 512;
	if (memcmp(b, n, (size_t)two)) {
		ok = !rec || (pwrite(card, n + 512, 512, (ZYQ_LBA + 1) * 512) == 512 && !fsync(card));
		ok = ok && pwrite(card, n, 512, ZYQ_LBA * 512) == 512 && !fsync(card);
#ifdef POSIX_FADV_DONTNEED
		posix_fadvise(card, 0, 0, POSIX_FADV_DONTNEED);
#endif
		memset(b, 0xff, 1024);
		ok = ok && !rd(ZYQ_LBA, b, 2) && !memcmp(b, n, (size_t)two);
		fprintf(stderr, ok ? "zyquick: written\n" : "zyquick: NOT written: %s\n", strerror(errno));
		if (!ok) return 2;
	}
	free(b); free(n);
	return !rec;
}

static void w32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

/* What the loader puts into /chosen anew at each start, and the seeds, which are good once */
static int anew(const char *k)
{
	static const char *const w[] = { "bootargs", "u-boot,version", "zyperos,quick", "zyperos,fast-lz4", "kaslr-seed", "rng-seed" };

	for (size_t i = 0; i < sizeof w / sizeof *w; i++) if (!strcmp(k, w[i])) return 1;
	return 0;
}

/*
 * The tree the kernel got, less what the loader puts in anew: /bootstage, and in /chosen its own words. Written close together,
 * with no holes: the tree of the start that used this one gives the same bytes again, so the file does not grow or change.
 */
static int tree(const char *in, const char *out)
{
	static uint8_t b[1 << 20], o[1 << 20];
	FILE *f = fopen(in, "rb");
	size_t n = f ? fread(b, 1, sizeof b - 8, f) : 0, at, end, w = 40, sat, slen, r;
	int depth = 0, chosen = 0, cut = 0, done = 0;

	if (f) fclose(f);
	if (n < 40 || be32(b) != 0xd00dfeed || be32(b + 4) > n || (n = be32(b + 4)) < 40) return 1;
	sat = be32(b + 12); slen = be32(b + 32);
	at = be32(b + 8); end = at + be32(b + 36);
	if (sat > n || slen > n - sat || !slen || b[sat + slen - 1] || at < 40 || (at & 3) || end > n || end < at) return 1;
	for (r = be32(b + 16);; r += 16) {			/* the kept places of the memory */
		if (r < 40 || r + 16 > n) return 1;
		memcpy(o + w, b + r, 16); w += 16;
		if (!be32(b + r + 8) && !be32(b + r + 12)) break;
	}
	w32(o + 16, 40); w32(o + 8, (uint32_t)w);
	while (!done) {
		size_t from = at, len = 4;
		uint32_t t;
		int keep = 1;

		if (at + 4 > end) return 1;
		t = be32(b + at);
		if (t == 1) {
			const char *name = (const char *)b + at + 4;
			size_t k = strnlen(name, end - at - 4);

			if (k == end - at - 4) return 1;
			len += (k + 4) & ~(size_t)3;
			if (++depth == 2) { chosen = !strcmp(name, "chosen"); if (!strcmp(name, "bootstage")) cut = 1; }
			keep = !cut;
		} else if (t == 2) {
			if (!depth) return 1;
			keep = !cut;
			if (depth-- == 2) cut = chosen = 0;
		} else if (t == 3) {
			uint32_t pl, pn;

			if (at + 12 > end || (pl = be32(b + at + 4)) > end - at || (pn = be32(b + at + 8)) >= slen) return 1;
			len += 8 + ((pl + 3) & ~3u);
			keep = !cut && !(chosen && depth == 2 && anew((const char *)b + sat + pn));
		} else if (t == 4) keep = 0;
		else if (t == 9) done = 1;
		else return 1;
		if (len > end - from) return 1;
		if (keep) { memcpy(o + w, b + from, len); w += len; }
		at = from + len;
	}
	if (depth) return 1;
	w32(o + 36, (uint32_t)w - be32(o + 8)); w32(o + 12, (uint32_t)w); w32(o + 32, (uint32_t)slen);
	if (w + slen > sizeof o) return 1;
	memcpy(o + w, b + sat, slen); w += slen;
	w = (w + 7) & ~(size_t)7;
	w32(o, 0xd00dfeed); w32(o + 4, (uint32_t)w); memcpy(o + 20, b + 20, 12);	/* the versions, the first processor */
	if (!(f = fopen(out, "wb"))) return 1;
	r = fwrite(o, 1, w, f) == w;
	return fclose(f) || !r;
}

int main(int c, char **v)
{
	if (c == 4 && !strcmp(v[1], "tree")) return tree(v[2], v[3]);
	if (c < 3 || (card = open(v[2], O_RDWR | O_CLOEXEC)) < 0) return 2;
	/* clear CARD [arrived]: no record; the count stays. record CARD START SLOT DTB LINE [arrived] */
	if (!strcmp(v[1], "clear")) return put(0, c == 4) == 1 ? 0 : 2;
	if ((c != 7 && c != 8) || strcmp(v[1], "record") || sizeof R != 1024) return 2;
	if (build((uint32_t)strtoul(v[3], NULL, 10), v[4], v[5], v[6])) return put(0, c == 8);
	return put(1, c == 8);
}
