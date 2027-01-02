/* SPDX-License-Identifier: GPL-3.0-only */
/* src/sharecable.c: Share Games' USB-C cable, each end finding its own job
 * from its port, on fakes. Two handhelds and one cable are made up here: a
 * port that asks for power or is a USB host from its start, a network
 * gadget, the lease it gives, a plug with a number. Each end's machine is
 * driven through its own sharecable_ops, whose every call is counted, so
 * the checks read back what was done on each port and how often. No SDL, no
 * platform. */
#include <stdio.h>
#include <string.h>

#include "../src/sharecable.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* ---- two handhelds and a cable -------------------------------------------- */

enum { OP_PORT, OP_JOIN_START, OP_JOIN_POLL, OP_JOIN_END, OP_HOST_UP, OP_HOST_ADDR, OP_HOST_DOWN, OP_OUT, OPS };

typedef struct {
	/* what it is */
	bool ends;            /* it has cable ends, and usbrole's state */
	bool host_always;     /* its port is a USB host from its start (an R36S's) */
	bool gadget_can;      /* it has a network gadget to bind (a Pixel 2's) */
	const char *addr, *lease;   /* its own cable address and the one its udhcpd gives */
	/* what was done on it */
	bool host;            /* its port gives power now */
	bool joined;          /* its own cable address is off (join_start) */
	bool gadget;          /* its gadget is bound */
	unsigned bound_at;    /* ...since when */
	int n[OPS];
} hand;

static hand     H[2];
static sharecable M[2];
static unsigned g_clock;
static bool     g_cabled;
static int      g_asked;          /* the end whose port sees a plug that wants power, -1 none */
static bool     g_both_ask;       /* ...or both ends see one (two that would both give) */
static unsigned g_plug;
static unsigned g_addr_ms;        /* how long a bound gadget's address takes to come */
static bool     g_grant_ok = true, g_bind_ok = true;
static bool     g_computer;       /* what feeds the fed end is a computer, as usbrole tells */
static bool     g_phone;          /* what the giving end powers is a phone that shares its network */
static bool     g_stale[2];       /* the next look of this end reads the port as it was a moment ago */
static sharecable_port g_before[2];

#define A_ADDR  "10.42.37.1"
#define A_LEASE "10.42.37.2"
#define B_ADDR  "10.42.141.65"
#define B_LEASE "10.42.141.66"

/* The port as its handheld reads it now */
static void port_now(int i, sharecable_port *out)
{
	hand *me = &H[i], *o = &H[1 - i];
	bool asks = g_cabled && (g_both_ask || g_asked == i);

	memset(out, 0, sizeof *out);
	if (!me->ends) return;
	out->can = true;
	out->plug = g_cabled ? g_plug : 0;
	if (g_cabled && o->host && !me->host && me->gadget_can) {
		/* power comes in with data: fed, whatever its own plug asked */
		out->end = SHARECABLE_END_FED;
		out->handheld = !g_computer;
	} else if (me->host || asks) {
		out->end = SHARECABLE_END_GIVES;
		out->asks = !me->host;
		/* on its bus once it gives power and the other's gadget is bound */
		out->handheld = g_cabled && me->host && o->gadget && !g_phone;
	}
}

static void w_port(int i, sharecable_port *out)
{
	H[i].n[OP_PORT]++;
	if (g_stale[i]) {
		g_stale[i] = false;
		*out = g_before[i];
		return;
	}
	port_now(i, out);
}

static bool w_join_start(int i)
{
	sharecable_port p;

	H[i].n[OP_JOIN_START]++;
	port_now(i, &p);
	/* usbrole never gives power while power comes in, nor to nothing */
	if (!H[i].host && (p.end != SHARECABLE_END_GIVES || H[1 - i].host)) return false;
	if (!g_grant_ok) return false;
	H[i].host = true;
	H[i].joined = true;
	return true;
}

static int w_join_poll(int i, char *self, unsigned sn, char *other, unsigned on)
{
	hand *o = &H[1 - i];

	H[i].n[OP_JOIN_POLL]++;
	if (!H[i].host) return -1;
	if (!g_cabled || !o->gadget || g_clock - o->bound_at < g_addr_ms) return 0;
	snprintf(self, sn, "%s", o->lease);
	snprintf(other, on, "%s", o->addr);
	return 1;
}

static void w_join_end(int i)
{
	H[i].n[OP_JOIN_END]++;
	H[i].joined = false;
}

static bool w_host_up(int i)
{
	H[i].n[OP_HOST_UP]++;
	if (!g_bind_ok) return false;
	H[i].gadget = true;
	H[i].bound_at = g_clock;
	return true;
}

static bool w_host_addr(int i, char *self, unsigned sn, char *other, unsigned on)
{
	H[i].n[OP_HOST_ADDR]++;
	if (!H[i].gadget || g_clock - H[i].bound_at < g_addr_ms) return false;
	snprintf(self, sn, "%s", H[i].addr);
	snprintf(other, on, "%s", H[i].lease);
	return true;
}

static void w_host_down(int i)
{
	H[i].n[OP_HOST_DOWN]++;
	H[i].gadget = false;
}

static bool w_out(int i, bool fed)
{
	H[i].n[OP_OUT]++;
	if (fed) return !g_cabled || !H[1 - i].host;
	return !g_cabled || !H[i].host || !H[1 - i].gadget;
}

static unsigned f_now(void) { return g_clock; }

#define END_OPS(i) \
	static void port##i(sharecable_port *out) { w_port(i, out); } \
	static bool join_start##i(void) { return w_join_start(i); } \
	static int  join_poll##i(char *s, unsigned sn, char *o, unsigned on) { return w_join_poll(i, s, sn, o, on); } \
	static void join_end##i(void) { w_join_end(i); } \
	static bool host_up##i(void) { return w_host_up(i); } \
	static bool host_addr##i(char *s, unsigned sn, char *o, unsigned on) { return w_host_addr(i, s, sn, o, on); } \
	static void host_down##i(void) { w_host_down(i); } \
	static bool out##i(bool fed) { return w_out(i, fed); } \
	static const sharecable_ops OPS##i = { port##i, join_start##i, join_poll##i, join_end##i, host_up##i, \
	                                       host_addr##i, host_down##i, out##i, f_now };
END_OPS(0)
END_OPS(1)

/* Two Pixel 2s, no cable, nothing done; `r36s` makes the first an R36S: a
 * host from its start, with no gadget */
static void world(bool r36s)
{
	memset(H, 0, sizeof H);
	memset(M, 0, sizeof M);
	H[0] = (hand){ .ends = true, .gadget_can = !r36s, .host_always = r36s, .host = r36s, .addr = A_ADDR, .lease = A_LEASE };
	H[1] = (hand){ .ends = true, .gadget_can = true, .addr = B_ADDR, .lease = B_LEASE };
	g_clock = 1000;
	g_cabled = false;
	g_asked = -1;
	g_both_ask = false;
	g_plug = 0;
	g_addr_ms = 0;
	g_grant_ok = g_bind_ok = true;
	g_computer = g_phone = false;
	g_stale[0] = g_stale[1] = false;
	sharecable_use(&M[0], &OPS0);
	sharecable_use(&M[1], &OPS1);
}

/* The cable in: `asked` is the end whose port sees the plug that wants
 * power (the other waits for it, and sees nothing until it is fed) */
static void plug(int asked)
{
	g_cabled = true;
	g_asked = asked;
	g_plug++;
}

/* ...and out: a port that gave power for the plug gives none any more */
static void pull(void)
{
	int i;

	g_cabled = false;
	g_asked = -1;
	for (i = 0; i < 2; i++) if (!H[i].host_always) H[i].host = false;
}

static bool g_want[2];

/* `ms` of both launchers' passes, one every 10 ms */
static void run(unsigned ms)
{
	unsigned i;

	for (i = 0; i < ms; i += 10) {
		g_clock += 10;
		sharecable_tick(&M[0], g_want[0]);
		sharecable_tick(&M[1], g_want[1]);
	}
}

static void pages(bool a, bool b)
{
	g_want[0] = a;
	g_want[1] = b;
}

static bool up_as(int i, sharecable_end end, const char *self, const char *other)
{
	char s[SHARECABLE_ADDR_MAX], o[SHARECABLE_ADDR_MAX];

	return sharecable_now(&M[i]) == SHARECABLE_UP && sharecable_end_now(&M[i]) == end &&
	       sharecable_addrs(&M[i], s, sizeof s, o, sizeof o) && !strcmp(s, self) && !strcmp(o, other);
}

static bool no_addrs(int i)
{
	char s[SHARECABLE_ADDR_MAX] = "x", o[SHARECABLE_ADDR_MAX] = "x";

	return !sharecable_addrs(&M[i], s, sizeof s, o, sizeof o) && !s[0] && !o[0];
}

/* Nothing was done on this end's port, nor is anything owed */
static bool untouched(int i)
{
	const int *n = H[i].n;

	return !n[OP_JOIN_START] && !n[OP_JOIN_END] && !n[OP_HOST_UP] && !n[OP_HOST_DOWN] && !n[OP_JOIN_POLL] &&
	       !n[OP_HOST_ADDR] && !n[OP_OUT] && sharecable_owes(&M[i]) == SHARECABLE_OWES_NOTHING;
}

/* ---- the cases -------------------------------------------------------------- */

/* Not wanted: the port is not even looked at */
static void not_wanted(void)
{
	world(false);
	plug(0);
	pages(false, false);
	run(3000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_OFF && sharecable_now(&M[1]) == SHARECABLE_OFF);
	CHECK(!H[0].n[OP_PORT] && !H[1].n[OP_PORT] && untouched(0) && untouched(1));
	CHECK(no_addrs(0) && sharecable_ups(&M[0]) == 0);
}

/* The end that gives power goes from nothing to up and names the other's
 * address, the fed end the same with its own id's other end: the giving
 * end's page first */
static void giver_first(void)
{
	world(false);
	pages(true, false);
	run(1000);
	/* no cable: it waits, and does nothing */
	CHECK(sharecable_now(&M[0]) == SHARECABLE_WAITING && untouched(0));
	plug(0);
	run(1000);
	/* The port made the host for that plug, once; the other's gadget is not
	 * bound (its page is closed), so no handheld is on the bus and no
	 * network is asked for */
	CHECK(sharecable_now(&M[0]) == SHARECABLE_COMING && sharecable_end_now(&M[0]) == SHARECABLE_END_GIVES);
	CHECK(H[0].n[OP_JOIN_START] == 1 && H[0].host && H[0].joined && H[0].n[OP_JOIN_POLL] == 0);
	CHECK(sharecable_owes(&M[0]) == SHARECABLE_OWES_JOIN && no_addrs(0));
	/* the other one, fed, does nothing while its page is closed */
	CHECK(untouched(1) && !H[1].n[OP_PORT]);
	run(5000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_COMING && H[0].n[OP_JOIN_START] == 1);
	/* Its page opens: its gadget bound, once, and both are up */
	pages(true, true);
	run(1000);
	CHECK(H[1].n[OP_HOST_UP] == 1 && H[1].n[OP_JOIN_START] == 0);
	CHECK(up_as(1, SHARECABLE_END_FED, B_ADDR, B_LEASE));
	CHECK(up_as(0, SHARECABLE_END_GIVES, B_LEASE, B_ADDR));
	CHECK(sharecable_owes(&M[1]) == SHARECABLE_OWES_HOST && sharecable_owes(&M[0]) == SHARECABLE_OWES_JOIN);
	CHECK(sharecable_ups(&M[0]) == 1 && sharecable_ups(&M[1]) == 1);
	CHECK(H[0].n[OP_JOIN_START] == 1 && H[0].n[OP_HOST_UP] == 0);
	/* Up, it stays up, and nothing is started again */
	run(5000);
	CHECK(up_as(0, SHARECABLE_END_GIVES, B_LEASE, B_ADDR) && up_as(1, SHARECABLE_END_FED, B_ADDR, B_LEASE));
	CHECK(H[0].n[OP_JOIN_START] == 1 && H[1].n[OP_HOST_UP] == 1 && sharecable_ups(&M[0]) == 1);
	CHECK(!H[0].n[OP_JOIN_END] && !H[1].n[OP_HOST_DOWN]);
}

/* The fed end's page first: it sees nothing on its port, and waits, until
 * the other one's page makes its port give power */
static void fed_first(void)
{
	world(false);
	plug(0);
	pages(false, true);
	run(3000);
	CHECK(sharecable_now(&M[1]) == SHARECABLE_WAITING && untouched(1));
	pages(true, true);
	run(1000);
	CHECK(up_as(0, SHARECABLE_END_GIVES, B_LEASE, B_ADDR) && up_as(1, SHARECABLE_END_FED, B_ADDR, B_LEASE));
	CHECK(H[0].n[OP_JOIN_START] == 1 && H[1].n[OP_HOST_UP] == 1);
	/* The plug the other way round: the same, each with the other's job */
	world(false);
	plug(1);
	pages(true, true);
	run(1000);
	CHECK(up_as(1, SHARECABLE_END_GIVES, A_LEASE, A_ADDR) && up_as(0, SHARECABLE_END_FED, A_ADDR, A_LEASE));
	CHECK(H[1].n[OP_JOIN_START] == 1 && H[0].n[OP_HOST_UP] == 1 && !H[0].n[OP_JOIN_START] && !H[1].n[OP_HOST_UP]);
}

/* The fed end's own address comes on its gadget late: nothing fails before
 * it is there, and it is asked for at the look's pace, never in a loop */
static void late_address(void)
{
	world(false);
	g_addr_ms = 3000;
	plug(0);
	pages(true, true);
	run(2900);
	CHECK(sharecable_now(&M[1]) == SHARECABLE_COMING && sharecable_end_now(&M[1]) == SHARECABLE_END_FED);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_COMING && no_addrs(1) && no_addrs(0));
	CHECK(H[1].n[OP_HOST_UP] == 1 && !H[1].n[OP_HOST_DOWN]);
	CHECK(H[1].n[OP_HOST_ADDR] >= 5 && H[1].n[OP_HOST_ADDR] <= 2900 / (int)SHARECABLE_LOOK_MS + 1);
	CHECK(H[0].n[OP_JOIN_POLL] <= 2900 / (int)SHARECABLE_LOOK_MS + 1);
	CHECK(H[1].n[OP_PORT] <= 2900 / (int)SHARECABLE_LOOK_MS + 1 && H[0].n[OP_PORT] <= 2900 / (int)SHARECABLE_LOOK_MS + 1);
	run(600);
	CHECK(up_as(1, SHARECABLE_END_FED, B_ADDR, B_LEASE) && up_as(0, SHARECABLE_END_GIVES, B_LEASE, B_ADDR));
	CHECK(H[1].n[OP_HOST_UP] == 1 && H[0].n[OP_JOIN_START] == 1);
}

/* The cable pulled while up: gone, what was done undone, then up again when
 * it is back, the address there again (and another, when the plug makes the
 * other end the one that gives) */
static void pulled(void)
{
	world(false);
	plug(0);
	pages(true, true);
	run(1000);
	CHECK(up_as(0, SHARECABLE_END_GIVES, B_LEASE, B_ADDR) && up_as(1, SHARECABLE_END_FED, B_ADDR, B_LEASE));
	pull();
	run(1000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_GONE && sharecable_now(&M[1]) == SHARECABLE_GONE);
	CHECK(no_addrs(0) && no_addrs(1));
	CHECK(H[0].n[OP_JOIN_END] == 1 && H[1].n[OP_HOST_DOWN] == 1 && !H[0].joined && !H[1].gadget);
	CHECK(sharecable_owes(&M[0]) == SHARECABLE_OWES_NOTHING && sharecable_owes(&M[1]) == SHARECABLE_OWES_NOTHING);
	/* out, it waits: nothing more is done on either port */
	run(5000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_GONE && sharecable_now(&M[1]) == SHARECABLE_GONE);
	CHECK(H[0].n[OP_JOIN_START] == 1 && H[1].n[OP_HOST_UP] == 1 && H[0].n[OP_JOIN_END] == 1 && H[1].n[OP_HOST_DOWN] == 1);
	plug(0);
	run(1000);
	CHECK(up_as(0, SHARECABLE_END_GIVES, B_LEASE, B_ADDR) && up_as(1, SHARECABLE_END_FED, B_ADDR, B_LEASE));
	CHECK(sharecable_ups(&M[0]) == 2 && sharecable_ups(&M[1]) == 2);
	CHECK(H[0].n[OP_JOIN_START] == 2 && H[1].n[OP_HOST_UP] == 2);
	/* out and in again, the other end the one that gives this time */
	pull();
	run(1000);
	plug(1);
	run(1000);
	CHECK(up_as(1, SHARECABLE_END_GIVES, A_LEASE, A_ADDR) && up_as(0, SHARECABLE_END_FED, A_ADDR, A_LEASE));
	CHECK(sharecable_ups(&M[0]) == 3 && sharecable_ups(&M[1]) == 3);
	CHECK(H[0].n[OP_JOIN_END] == 2 && H[1].n[OP_HOST_DOWN] == 2);

	/* An R36S gives: its port stays a host with nothing on it, so the cable
	 * out is the other's network gone; what it did is undone and it waits,
	 * nothing more done on its port, and is up when the cable is back */
	world(true);
	pages(true, true);
	run(2000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_WAITING && untouched(0));
	plug(-1);
	run(1000);
	CHECK(up_as(0, SHARECABLE_END_GIVES, B_LEASE, B_ADDR) && up_as(1, SHARECABLE_END_FED, B_ADDR, B_LEASE));
	CHECK(H[0].n[OP_JOIN_START] == 1);
	pull();
	run(1000);
	CHECK(sharecable_now(&M[1]) == SHARECABLE_GONE && H[1].n[OP_HOST_DOWN] == 1);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_GONE && H[0].n[OP_JOIN_END] == 1 && !H[0].joined);
	CHECK(no_addrs(0));
	run(5000);
	CHECK(H[0].n[OP_JOIN_START] == 1 && H[0].n[OP_JOIN_END] == 1);
	plug(-1);
	run(1000);
	CHECK(up_as(0, SHARECABLE_END_GIVES, B_LEASE, B_ADDR) && up_as(1, SHARECABLE_END_FED, B_ADDR, B_LEASE));
	CHECK(sharecable_ups(&M[0]) == 2 && sharecable_ups(&M[1]) == 2 && H[0].n[OP_JOIN_START] == 2);
	/* The fed one's page closed: its gadget goes, and the giving end waits
	 * for it, on an R36S and on a Pixel 2 whose port stays the host for the
	 * plug; its page open again, both are up */
	pages(true, false);
	run(1000);
	CHECK(sharecable_now(&M[1]) == SHARECABLE_OFF && H[1].n[OP_HOST_DOWN] == 2);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_GONE && no_addrs(0) && H[0].n[OP_JOIN_END] == 2);
	run(5000);
	CHECK(H[0].n[OP_JOIN_START] == 2);
	world(false);
	plug(0);
	pages(true, true);
	run(1000);
	pages(true, false);
	run(5000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_GONE && H[0].host && H[0].n[OP_JOIN_START] == 1 &&
	      H[0].n[OP_JOIN_END] == 1);
	pages(true, true);
	run(1000);
	CHECK(up_as(0, SHARECABLE_END_GIVES, B_LEASE, B_ADDR) && up_as(1, SHARECABLE_END_FED, B_ADDR, B_LEASE));
	CHECK(H[0].n[OP_JOIN_START] == 2 && sharecable_ups(&M[0]) == 2);

	/* The cable out before the other one was ever on it: the port made the
	 * host for that plug gives no power any more, and what was begun for it
	 * is undone, though no network was asked for yet */
	world(false);
	plug(0);
	pages(true, false);
	run(1000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_COMING && H[0].n[OP_JOIN_START] == 1);
	pull();
	run(1000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_WAITING && H[0].n[OP_JOIN_END] == 1 && !H[0].joined);
	CHECK(sharecable_owes(&M[0]) == SHARECABLE_OWES_NOTHING && H[0].n[OP_JOIN_POLL] == 0);
	run(5000);
	CHECK(H[0].n[OP_JOIN_START] == 1 && H[0].n[OP_JOIN_END] == 1);
}

/* A handheld with no cable ends, or whose port's state cannot be read, does
 * nothing, pages open or not */
static void no_ends(void)
{
	world(false);
	H[0].ends = false;
	plug(0);
	pages(true, true);
	run(5000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_OFF && untouched(0) && no_addrs(0));
	CHECK(H[0].n[OP_PORT] <= 5000 / (int)SHARECABLE_LOOK_MS + 1);
	/* ...and the other one, with a port that sees nothing, waits */
	CHECK(sharecable_now(&M[1]) == SHARECABLE_WAITING && untouched(1));
	pages(false, false);
	run(100);
	CHECK(untouched(0) && untouched(1));
}

/* Leaving undoes exactly what was done on each end, at once, and nothing
 * when nothing was done */
static void leaving(void)
{
	/* up, each end */
	world(false);
	plug(0);
	pages(true, true);
	run(1000);
	pages(false, false);
	run(10);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_OFF && sharecable_now(&M[1]) == SHARECABLE_OFF);
	CHECK(H[0].n[OP_JOIN_END] == 1 && !H[0].n[OP_HOST_DOWN] && !H[0].joined);
	CHECK(H[1].n[OP_HOST_DOWN] == 1 && !H[1].n[OP_JOIN_END] && !H[1].gadget);
	CHECK(sharecable_owes(&M[0]) == SHARECABLE_OWES_NOTHING && sharecable_owes(&M[1]) == SHARECABLE_OWES_NOTHING);
	CHECK(no_addrs(0) && no_addrs(1) && sharecable_end_now(&M[0]) == SHARECABLE_END_NONE);
	/* ...once */
	run(3000);
	CHECK(H[0].n[OP_JOIN_END] == 1 && H[1].n[OP_HOST_DOWN] == 1);
	/* and wanted again, it comes up again */
	pages(true, true);
	run(1000);
	CHECK(up_as(0, SHARECABLE_END_GIVES, B_LEASE, B_ADDR) && up_as(1, SHARECABLE_END_FED, B_ADDR, B_LEASE));

	/* nothing done: nothing undone */
	world(false);
	pages(true, true);
	run(2000);
	pages(false, false);
	run(100);
	CHECK(untouched(0) && untouched(1) && sharecable_now(&M[0]) == SHARECABLE_OFF);

	/* the giving end left while its network was still on its way */
	world(false);
	plug(0);
	pages(true, false);
	run(2000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_COMING);
	pages(false, false);
	run(10);
	CHECK(H[0].n[OP_JOIN_END] == 1 && !H[0].n[OP_HOST_DOWN] && sharecable_now(&M[0]) == SHARECABLE_OFF);

	/* the fed end left before its address came */
	world(false);
	g_addr_ms = 60000;
	plug(0);
	pages(true, true);
	run(2000);
	CHECK(sharecable_now(&M[1]) == SHARECABLE_COMING);
	pages(true, false);
	run(10);
	CHECK(H[1].n[OP_HOST_DOWN] == 1 && !H[1].n[OP_JOIN_END] && sharecable_now(&M[1]) == SHARECABLE_OFF);

	/* gone, with the cable still out: the pull undid it, leaving undoes nothing more */
	world(false);
	plug(0);
	pages(true, true);
	run(1000);
	pull();
	run(1000);
	pages(false, false);
	run(100);
	CHECK(H[0].n[OP_JOIN_END] == 1 && H[1].n[OP_HOST_DOWN] == 1);
}

/* The port gives power to something that is no handheld: no network ever
 * comes, and it waits, never up; a phone that shares its network is never
 * asked for an address from here */
static void no_handheld(void)
{
	world(false);
	H[1].ends = false;          /* a DAC, an adapter: it takes the power and that is all */
	plug(0);
	pages(true, false);
	run(20000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_COMING && no_addrs(0) && sharecable_ups(&M[0]) == 0);
	CHECK(H[0].n[OP_JOIN_START] == 1 && H[0].n[OP_JOIN_POLL] == 0);
	/* a phone: a network is there, and it is not a handheld's */
	world(false);
	H[1].ends = false;
	H[1].gadget = true;
	g_phone = true;
	plug(0);
	pages(true, false);
	run(20000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_COMING && no_addrs(0) && H[0].n[OP_JOIN_POLL] == 0);
	pages(false, false);
	run(10);
	CHECK(H[0].n[OP_JOIN_END] == 1);

	/* A port that is a host already, with a Wi-Fi adapter or a phone in it:
	 * it is not this cable's, and nothing at all is done on it */
	world(true);
	H[1].ends = false;
	H[1].gadget = true;
	g_phone = true;
	plug(-1);
	pages(true, false);
	run(20000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_WAITING && untouched(0));
	pages(false, false);
	run(10);
	CHECK(untouched(0));

	/* The fed end, fed by a computer (where usbrole tells one from a
	 * handheld): its gadget is bound, as it cannot know before, and it is
	 * never said to be up */
	world(false);
	H[0].ends = false;
	H[0].host = true;           /* a computer's port gives the power */
	g_computer = true;
	plug(-1);
	pages(false, true);
	run(20000);
	CHECK(sharecable_now(&M[1]) == SHARECABLE_COMING && no_addrs(1) && sharecable_ups(&M[1]) == 0);
	CHECK(H[1].n[OP_HOST_UP] == 1 && H[1].n[OP_HOST_ADDR] == 0);
	pages(false, false);
	run(10);
	CHECK(H[1].n[OP_HOST_DOWN] == 1);
}

/* Two ends that would both give: usbrole never gives power while power
 * comes in, so one is refused. Neither page is stuck: the refused one is
 * fed and takes the fed end's job; and two that can only give (two R36Ses)
 * both wait, for as long as their pages are open, with nothing done on
 * either port. */
static void both_give(void)
{
	/* Both ports see a plug that asks; the second end's look is from the
	 * moment before the first one's port gave power */
	world(false);
	g_both_ask = true;
	plug(-1);
	port_now(1, &g_before[1]);
	g_stale[1] = true;
	pages(true, true);
	run(10);
	CHECK(H[0].n[OP_JOIN_START] == 1 && H[0].host);
	CHECK(H[1].n[OP_JOIN_START] == 1 && !H[1].host && !H[1].joined);
	CHECK(sharecable_owes(&M[1]) == SHARECABLE_OWES_NOTHING && H[1].n[OP_JOIN_END] == 0);
	run(1000);
	CHECK(H[1].n[OP_JOIN_START] == 1 && H[1].n[OP_HOST_UP] == 1);
	CHECK(up_as(0, SHARECABLE_END_GIVES, B_LEASE, B_ADDR) && up_as(1, SHARECABLE_END_FED, B_ADDR, B_LEASE));

	/* A port that was to be the host and is fed instead, its join begun:
	 * the join is undone before the fed end's job begins */
	world(false);
	plug(1);
	pages(false, true);
	run(1000);
	CHECK(sharecable_now(&M[1]) == SHARECABLE_COMING && sharecable_end_now(&M[1]) == SHARECABLE_END_GIVES);
	H[1].host = false;          /* usbrole took the power back: power comes in */
	H[0].host = true;
	g_asked = 0;
	run(1000);
	CHECK(H[1].n[OP_JOIN_END] == 1 && H[1].n[OP_HOST_UP] == 1);
	CHECK(up_as(1, SHARECABLE_END_FED, B_ADDR, B_LEASE));

	/* A start the port refuses is not made again for that plug */
	world(false);
	g_grant_ok = false;
	plug(0);
	pages(true, false);
	run(10000);
	CHECK(H[0].n[OP_JOIN_START] == 1 && sharecable_now(&M[0]) == SHARECABLE_WAITING);
	CHECK(sharecable_owes(&M[0]) == SHARECABLE_OWES_NOTHING && !H[0].n[OP_JOIN_END]);
	/* ...a new plug is a new try */
	pull();
	run(1000);
	g_grant_ok = true;
	plug(0);
	run(1000);
	CHECK(H[0].n[OP_JOIN_START] == 2 && sharecable_now(&M[0]) == SHARECABLE_COMING);
	/* The fed end's gadget that will not bind: what its try did is undone,
	 * and it is not tried again for that plug */
	world(false);
	g_bind_ok = false;
	plug(0);
	pages(true, true);
	run(10000);
	CHECK(H[1].n[OP_HOST_UP] == 1 && H[1].n[OP_HOST_DOWN] == 1 && sharecable_now(&M[1]) == SHARECABLE_WAITING);
	CHECK(sharecable_owes(&M[1]) == SHARECABLE_OWES_NOTHING);

	/* Two R36Ses: each port a host, neither with a gadget */
	world(true);
	H[1] = H[0];
	plug(-1);
	pages(true, true);
	run(30000);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_WAITING && sharecable_now(&M[1]) == SHARECABLE_WAITING);
	CHECK(untouched(0) && untouched(1) && no_addrs(0) && no_addrs(1));
	CHECK(H[0].n[OP_PORT] <= 30000 / (int)SHARECABLE_LOOK_MS + 1);
	/* B leaves either page, with nothing to undo */
	pages(false, false);
	run(10);
	CHECK(untouched(0) && untouched(1));
}

/* The port is looked at five times a second at most, whatever the pass's pace */
static void pace(void)
{
	int i;

	world(false);
	plug(0);
	pages(true, true);
	for (i = 0; i < 10000; i++) {
		g_clock += 1;
		sharecable_tick(&M[0], true);
		sharecable_tick(&M[1], true);
	}
	CHECK(H[0].n[OP_PORT] <= 10000 / (int)SHARECABLE_LOOK_MS + 1 && H[0].n[OP_PORT] >= 40);
	CHECK(H[0].n[OP_OUT] <= 10000 / (int)SHARECABLE_LOOK_MS + 1 && H[1].n[OP_OUT] <= 10000 / (int)SHARECABLE_LOOK_MS + 1);
	CHECK(up_as(0, SHARECABLE_END_GIVES, B_LEASE, B_ADDR));
	/* A clock that wraps: still looked at */
	world(false);
	g_clock = 0xffffff00u;
	plug(0);
	pages(true, true);
	run(2000);
	CHECK(up_as(0, SHARECABLE_END_GIVES, B_LEASE, B_ADDR) && up_as(1, SHARECABLE_END_FED, B_ADDR, B_LEASE));
	/* With no ops, nothing */
	memset(&M[0], 0, sizeof M[0]);
	sharecable_tick(&M[0], true);
	CHECK(sharecable_now(&M[0]) == SHARECABLE_OFF && no_addrs(0));
}

/* Which end a port is: the one that wants to give power, or gives it, whatever
 * else it reads; the one fed with data; or neither yet (two that both wait for
 * power see nothing) */
static void which_end(void)
{
	CHECK(sharecable_end_of(true, false, false) == SHARECABLE_END_GIVES);
	CHECK(sharecable_end_of(false, true, false) == SHARECABLE_END_GIVES);
	CHECK(sharecable_end_of(true, true, true) == SHARECABLE_END_GIVES);
	CHECK(sharecable_end_of(false, false, true) == SHARECABLE_END_FED);
	CHECK(sharecable_end_of(false, false, false) == SHARECABLE_END_NONE);
}

int main(void)
{
	which_end();
	not_wanted();
	giver_first();
	fed_first();
	late_address();
	pulled();
	no_ends();
	leaving();
	no_handheld();
	both_give();
	pace();
	if (fails) { printf("sharecable: %d failed\n", fails); return 1; }
	printf("sharecable: ok\n");
	return 0;
}
