// SPDX-License-Identifier: GPL-3.0-only
/* make check-n64-dynarec-searches: pass 4 of ParallelN64's aarch64 dynarec,
 * before and after mk/patches/parallel-n64-dynarec-searches.patch, on the
 * same states. tools/n64-dynarec-searches-check.sh cuts these out of the two
 * sources:
 *
 *   defs.h      the file's own numbers (instruction types, register names)
 *   regstat.h   struct regstat
 *   get_reg.h   get_reg and reg_set
 *   before.h    pass 4 as the pin has it
 *   after.h     pass 4 with the patch
 *
 * The states are random, not a real game's: more of them, and stranger ones,
 * than code gives. Every table that pass 4 writes must come out equal. The
 * passes after it read only these tables, so equal tables are equal code.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned int u_int;
typedef unsigned char u_char;
#include "defs.h"
#include "regstat.h"
#include "get_reg.h"

#define N 64 /* the longest block here, in instructions */

/* What pass 4 reads */
static u_char itype[N + 2], opcode[N + 2], bt[N + 2];
static u_char rs1[N + 2], rs2[N + 2], rt1[N + 2], rt2[N + 2], us1[N + 2], us2[N + 2], dep1[N + 2], dep2[N + 2];
static char likely[N + 2], is_ds[N + 2];
static uint64_t unneeded_reg[N + 2], unneeded_reg_upper[N + 2];
static u_int start = 0x80001000u, ba[N + 2], source[N + 2], using_tlb;
static int slen;

/* What it writes */
struct tables {
	struct regstat regs[N + 2], branch_regs[N + 2];
	signed char regmap_pre[N + 2][HOST_REGS];
	u_int needed_reg[N + 2];
};
static struct tables now, first, was;
#define regs now.regs
#define branch_regs now.branch_regs
#define regmap_pre now.regmap_pre
#define needed_reg now.needed_reg

/* The pass says and stops on a state that the passes before it never leave.
 * Here it goes on, before and after alike. */
#define assert(x) ((void)0)
#define DebugMessage(...) ((void)0)

static void pass4_before(void)
{
	int i;
#include "before.h"
}

static void pass4_after(void)
{
	int i;
#include "after.h"
}

#undef regs
#undef branch_regs
#undef regmap_pre
#undef needed_reg

static uint64_t seed;
static u_int rnd(u_int n)
{
	seed ^= seed << 13;
	seed ^= seed >> 7;
	seed ^= seed << 17;
	return (u_int)((seed >> 20) % n);
}

/* A register's name: few of them, so that the searches find something */
static int name(int upper)
{
	static const u_char special[] = { CCREG, INVCP, FTEMP, PTEMP, TLREG, RHASH, RHTBL, RTEMP };
	int r = rnd(8) ? (int)rnd(10) : rnd(2) ? special[rnd(sizeof special)] : (int)rnd(64);
	return upper && rnd(3) == 0 ? r | 64 : r;
}

static void fill(void)
{
	static const u_char types[] = { LOAD, STORE, LOADLR, STORELR, MOV, ALU, SHIFTIMM, IMM16, COP0, C1LS,
	                                UJUMP, CJUMP, SJUMP, RJUMP, FJUMP, SPAN, SYSCALL, NOP };
	int i, hr;
	memset(&now, 0, sizeof now);
	slen = 1 + (int)rnd(N);
	using_tlb = rnd(4) == 0;
	for (i = 0; i < slen; i++) {
		itype[i] = types[rnd(sizeof types)];
		opcode[i] = (u_char)rnd(64);
		bt[i] = rnd(5) == 0;
		likely[i] = rnd(3) == 0;
		is_ds[i] = rnd(4) == 0;
		rs1[i] = rnd(3) ? name(0) : 0;
		rs2[i] = rnd(3) ? name(0) : 0;
		rt1[i] = rnd(4) ? name(0) : 0;
		rt2[i] = rnd(4) ? 0 : name(0);
		us1[i] = rnd(3) ? 0 : name(0);
		us2[i] = rnd(3) ? 0 : name(0);
		dep1[i] = rnd(2) ? 0 : name(0);
		dep2[i] = rnd(2) ? 0 : name(0);
		unneeded_reg[i] = ((uint64_t)rnd(1u << 31) << 32) ^ rnd(1u << 31);
		unneeded_reg_upper[i] = ((uint64_t)rnd(1u << 31) << 32) ^ rnd(1u << 31);
		ba[i] = start + 4 * rnd(rnd(3) ? (u_int)slen : 4 * N);
		source[i] = rnd(4) ? rnd(1u << 31) : 0x10000000u | rnd(0x10000);
		now.regs[i].was32 = ((uint64_t)rnd(1u << 31) << 32) ^ rnd(1u << 31);
		now.regs[i].wasdirty = rnd(1u << 29);
		now.regs[i].wasconst = rnd(1u << 29);
		now.regs[i].isconst = rnd(1u << 29);
		for (hr = 0; hr < HOST_REGS; hr++) {
			now.regs[i].regmap[hr] = rnd(3) ? (signed char)name(1) : -1;
			now.branch_regs[i].regmap[hr] = rnd(3) ? now.regs[i].regmap[hr] : (signed char)name(1);
			now.branch_regs[i].regmap_entry[hr] = now.regs[i].regmap[hr];
		}
	}
	/* Mostly each map follows the one before it, as in real code */
	for (i = 0; i < slen; i++)
		for (hr = 0; hr < HOST_REGS; hr++) {
			now.regmap_pre[i][hr] = i && rnd(6) ? now.regs[i - 1].regmap[hr] : rnd(3) ? (signed char)name(1) : -1;
			now.regs[i].regmap_entry[hr] = rnd(6) ? now.regmap_pre[i][hr] : rnd(3) ? (signed char)name(1) : -1;
		}
}

int main(int argc, char **argv)
{
	int blocks = argc > 1 ? atoi(argv[1]) : 40000, b;
	unsigned long insns = 0, taken = 0;
	for (b = 0; b < blocks; b++) {
		seed = 0x9E3779B97F4A7C15ull * (uint64_t)(b + 1);
		fill();
		was = now;
		pass4_before();
		first = now;
		now = was;
		pass4_after();
		if (memcmp(&first, &now, sizeof now)) {
			printf("block %d (%d instructions): pass 4 leaves another state with the patch\n", b, slen);
			return 1;
		}
		insns += (unsigned long)slen;
		for (int i = 0; i < slen; i++)
			for (int hr = 0; hr < HOST_REGS; hr++) taken += was.regs[i].regmap[hr] != now.regs[i].regmap[hr];
	}
	if (!taken) {
		printf("no register was taken out: the states prove nothing\n");
		return 1;
	}
	printf("%d blocks, %lu instructions, %lu registers taken out: every table equal\n", blocks, insns, taken);
	return 0;
}
