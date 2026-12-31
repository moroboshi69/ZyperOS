/* SPDX-License-Identifier: GPL-3.0-only */
/* Cast's control channel and its discovery with no socket (src/zycast/): a
 * message against bytes written out by hand from the wire format's rules,
 * what a sender says and hears, a receiver's answer to the question on the
 * network, and then a receiver that is hostile: every reader is fed cut,
 * changed and random bytes, which must be refused and never read past their
 * end (the sanitizers of this build say so), and no name of a receiver's
 * making gets into what we say or show unless it is plain. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/zycast/castctl.h"
#include "../src/zycast/castfind.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static uint32_t rnd_state = 0x1234abcdu;
static uint32_t rnd(void)
{
	rnd_state ^= rnd_state << 13;
	rnd_state ^= rnd_state >> 17;
	rnd_state ^= rnd_state << 5;
	return rnd_state;
}

/* {"type":"PING"} from sender-0 to receiver-0 on the heartbeat: field by
 * field, each a key byte (field << 3 | kind), a length, the bytes */
static const uint8_t PING[] = {
	0, 0, 0, 84,
	0x08, 0,
	0x12, 8, 's', 'e', 'n', 'd', 'e', 'r', '-', '0',
	0x1a, 10, 'r', 'e', 'c', 'e', 'i', 'v', 'e', 'r', '-', '0',
	0x22, 39, 'u', 'r', 'n', ':', 'x', '-', 'c', 'a', 's', 't', ':', 'c', 'o', 'm', '.', 'g', 'o', 'o', 'g', 'l', 'e', '.',
	          'c', 'a', 's', 't', '.', 't', 'p', '.', 'h', 'e', 'a', 'r', 't', 'b', 'e', 'a', 't',
	0x28, 0,
	0x32, 15, '{', '"', 't', 'y', 'p', 'e', '"', ':', '"', 'P', 'I', 'N', 'G', '"', '}',
};

static size_t frame(uint8_t *out, size_t room, const char *ns, const char *json)
{
	return cast_write(out, room, CAST_RECEIVER, CAST_SENDER, ns, json);
}

static void messages(void)
{
	uint8_t b[70000];
	static char big[70000];
	cast_msg m;
	cast_news news;
	size_t n;

	n = cast_say_ping(b, sizeof b);
	CHECK(n == sizeof PING && !memcmp(b, PING, n));
	CHECK(cast_whole(b, n) == (long)n && cast_whole(b, n - 1) == 0 && cast_whole(b, 3) == 0 && cast_whole(b, n + 9) == (long)n);
	CHECK(cast_read(b + 4, n - 4, &m) && !strcmp(m.source, "sender-0") && !strcmp(m.dest, "receiver-0") && !strcmp(m.ns, CAST_NS_HEARTBEAT));
	CHECK(!m.binary && m.len == 15 && !memcmp(m.data, "{\"type\":\"PING\"}", 15));
	cast_heard(&m, "0F5096E8", &news);
	CHECK(news.kind == CAST_PING);
	/* no room, and too long */
	CHECK(cast_say_ping(b, sizeof PING - 1) == 0 && cast_say_ping(b, 3) == 0);
	memset(big, 'a', sizeof big - 1);
	CHECK(cast_write(b, sizeof b, "a", "b", "c", big) == 0);
	{ const uint8_t zero[4] = { 0, 0, 0, 0 }, huge[4] = { 0, 1, 0, 1 }; CHECK(cast_whole(zero, 4) == -1 && cast_whole(huge, 4) == -1); }
	/* what a sender says: only with plain names */
	CHECK(cast_say_launch(b, sizeof b, "0F5096E8", 1) > 0);
	CHECK(cast_say_launch(b, sizeof b, "0f5096e8", 1) == 0 && cast_say_launch(b, sizeof b, "0F5096E", 1) == 0 && cast_say_launch(b, sizeof b, "0F5096E8", 0) == 0);
	CHECK(cast_say_launch(b, sizeof b, "\",\"x\":\"", 1) == 0);
	CHECK(cast_say_stop(b, sizeof b, "a\"b", 2) == 0 && cast_say_stop(b, sizeof b, "", 2) == 0 && cast_say_stop(b, sizeof b, "3f2a-91", 2) > 0);
	CHECK(cast_say_connect(b, sizeof b, "web-5") > 0 && cast_say_connect(b, sizeof b, "web 5") == 0);
	n = cast_say_stop(b, sizeof b, "3f2a-91", 7);
	CHECK(cast_read(b + 4, n - 4, &m) && m.len == 51 && !memcmp(m.data, "{\"type\":\"STOP\",\"sessionId\":\"3f2a-91\",\"requestId\":7}", 51));
}

static void heard(void)
{
	uint8_t b[4096];
	cast_msg m;
	cast_news news;
	size_t n;

	n = frame(b, sizeof b, CAST_NS_RECEIVER, "{\"requestId\":4,\"type\":\"RECEIVER_STATUS\",\"status\":{\"applications\":["
		"{\"appId\":\"CC1AD845\",\"sessionId\":\"other\",\"transportId\":\"other\"},"
		"{\"appId\":\"0F5096E8\",\"displayName\":\"Mirroring\",\"sessionId\":\"7a1c-22\",\"transportId\":\"web-9\"}],\"volume\":{\"level\":1}}}");
	CHECK(cast_read(b + 4, n - 4, &m));
	cast_heard(&m, "0F5096E8", &news);
	CHECK(news.kind == CAST_STATUS && news.request == 4 && news.runs && !strcmp(news.session, "7a1c-22") && !strcmp(news.transport, "web-9"));
	cast_heard(&m, "85CDB22F", &news);
	CHECK(news.kind == CAST_STATUS && !news.runs && !news.session[0]);
	/* a receiver's names that are not plain are not taken */
	n = frame(b, sizeof b, CAST_NS_RECEIVER, "{\"type\":\"RECEIVER_STATUS\",\"status\":{\"applications\":["
		"{\"appId\":\"0F5096E8\",\"sessionId\":\"a\\\",\\\"type\\\":\\\"x\",\"transportId\":\"web-9\"}]}}");
	CHECK(cast_read(b + 4, n - 4, &m));
	cast_heard(&m, "0F5096E8", &news);
	CHECK(news.kind == CAST_STATUS && !news.runs && !news.session[0]);
	n = frame(b, sizeof b, CAST_NS_RECEIVER, "{\"type\":\"LAUNCH_ERROR\",\"reason\":\"NOT_FOUND\",\"requestId\":3}");
	CHECK(cast_read(b + 4, n - 4, &m));
	cast_heard(&m, "0F5096E8", &news);
	CHECK(news.kind == CAST_LAUNCH_ERROR && news.request == 3);
	n = frame(b, sizeof b, CAST_NS_CONNECTION, "{\"type\":\"CLOSE\"}");
	CHECK(cast_read(b + 4, n - 4, &m));
	cast_heard(&m, "0F5096E8", &news);
	CHECK(news.kind == CAST_CLOSE);
	/* the same words in another conversation are nothing */
	n = frame(b, sizeof b, "urn:x-cast:com.example", "{\"type\":\"CLOSE\"}");
	CHECK(cast_read(b + 4, n - 4, &m));
	cast_heard(&m, "0F5096E8", &news);
	CHECK(news.kind == CAST_OTHER);
	n = frame(b, sizeof b, CAST_NS_RECEIVER, "not json at all");
	CHECK(cast_read(b + 4, n - 4, &m));
	cast_heard(&m, "0F5096E8", &news);
	CHECK(news.kind == CAST_OTHER);
}

/* ---- the network's answer, built here ------------------------------------ */

static size_t label(uint8_t *p, size_t at, const char *dotted)
{
	while (*dotted) {
		const char *dot = strchr(dotted, '.');
		const size_t n = dot ? (size_t)(dot - dotted) : strlen(dotted);

		p[at++] = (uint8_t)n;
		memcpy(p + at, dotted, n);
		at += n;
		dotted += n + (dot ? 1 : 0);
	}
	p[at++] = 0;
	return at;
}

static size_t rec(uint8_t *p, size_t at, const char *name, int type, const uint8_t *d, size_t n)
{
	at = label(p, at, name);
	p[at++] = 0; p[at++] = (uint8_t)type; p[at++] = 0x80; p[at++] = 1;
	p[at++] = 0; p[at++] = 0; p[at++] = 0; p[at++] = 120;
	p[at++] = (uint8_t)(n >> 8); p[at++] = (uint8_t)n;
	memcpy(p + at, d, n);
	return at + n;
}

static size_t answer(uint8_t *p, const char *fn)
{
	uint8_t d[512];
	size_t at = 12, n;
	const char *who = "Chromecast-abc._googlecast._tcp.local", *host = "abc.local";
	const uint8_t addr[4] = { 192, 168, 1, 50 };

	memset(p, 0, 12);
	p[2] = 0x84;
	p[7] = 1; p[11] = 3;
	n = label(d, 0, who);
	at = rec(p, at, "_googlecast._tcp.local", 12, d, n);
	d[0] = 0; d[1] = 0; d[2] = 0; d[3] = 0; d[4] = 8009 >> 8; d[5] = 8009 & 255;
	n = label(d, 6, host);
	at = rec(p, at, who, 33, d, n);
	n = 0;
	{
		const char *parts[] = { "id=0123456789abcdef", "md=Chromecast Ultra", fn, "ca=201221", "rs=" };

		for (int i = 0; i < 5; i++) {
			d[n++] = (uint8_t)strlen(parts[i]);
			memcpy(d + n, parts[i], strlen(parts[i]));
			n += strlen(parts[i]);
		}
	}
	at = rec(p, at, who, 16, d, n);
	return rec(p, at, host, 1, addr, 4);
}

static void found(void)
{
	uint8_t p[2048], q[64];
	cast_tv tv;
	size_t n;

	n = castfind_ask(q, sizeof q);
	CHECK(n == 40 && q[5] == 1 && q[12] == 11 && !memcmp(q + 13, "_googlecast", 11) && q[n - 4] == 0 && q[n - 3] == 12);
	CHECK(castfind_ask(q, 39) == 0);
	CHECK(!castfind_read(q, n, &tv));                        /* a question is no answer */
	n = answer(p, "fn=Living Room TV");
	CHECK(castfind_read(p, n, &tv));
	CHECK(!strcmp(tv.name, "Living Room TV") && !strcmp(tv.model, "Chromecast Ultra") && !strcmp(tv.id, "0123456789abcdef"));
	CHECK(tv.port == 8009 && tv.addr[0] == 192 && tv.addr[3] == 50 && tv.can == 201221 && (tv.can & CAST_CAN_VIDEO) && (tv.can & CAST_CAN_SOUND));
	/* a name with bytes that are no text: only its text is shown */
	n = answer(p, "fn=TV\x1b[2J\xff\xc0\x80 caf\xc3\xa9");
	CHECK(castfind_read(p, n, &tv) && !strcmp(tv.name, "TV[2J caf\xc3\xa9"));
	/* marks that turn text around, a control above 0x7f, half a pair, a long form of "/": none is shown */
	n = answer(p, "fn=TV\xe2\x80\xae" "gnp.exe\xc2\x85\xed\xa0\x80\xe0\x80\xaf\xe2\x81\xa6!");
	CHECK(castfind_read(p, n, &tv) && !strcmp(tv.name, "TVgnp.exe!"));
	/* no name: no receiver to show */
	n = answer(p, "xx=nothing");
	CHECK(!castfind_read(p, n, &tv));
	/* cut anywhere, it is refused or read whole, and never past its end */
	n = answer(p, "fn=Living Room TV");
	for (size_t cut = 0; cut < n; cut++) {
		uint8_t *copy = malloc(cut ? cut : 1);

		memcpy(copy, p, cut);
		CHECK(!castfind_read(copy, cut, &tv));
		free(copy);
	}
}

/* ---- a receiver that says PING and does not read --------------------------- */

static void pings(void)
{
	uint8_t b[512];
	bool asked = false;
	size_t waiting = 0, most = 0, one;
	int pongs = 0;

	CHECK(cast_pong_due(b, sizeof b, &asked, 0) == 0);                      /* nobody asked */
	asked = true;
	CHECK(cast_pong_due(b, 8, &asked, 0) == 0 && asked);                    /* no room: still due */
	one = cast_pong_due(b, sizeof b, &asked, 0);
	CHECK(one > 0 && !asked && cast_pong_due(b, sizeof b, &asked, 0) == 0);
	/* 10000 turns with PINGs in each, and it reads nothing: one PONG waits, not all of them */
	for (int i = 0; i < 10000; i++) {
		asked = true;
		const size_t n = cast_pong_due(b, sizeof b, &asked, waiting);

		waiting += n;
		if (waiting > most) most = waiting;
	}
	CHECK(most == one && asked);
	/* it reads again: the next turn answers, and each turn after that */
	for (int i = 0; i < 5; i++) {
		asked = true;
		pongs += cast_pong_due(b, sizeof b, &asked, 0) > 0;
	}
	CHECK(pongs == 5 && !asked);
}

/* ---- hostile bytes -------------------------------------------------------- */

static void hostile(void)
{
	uint8_t base[2048], good[4096];
	cast_msg m;
	cast_news news;
	cast_tv tv;
	const size_t an = answer(base, "fn=Living Room TV");
	const size_t gn = frame(good, sizeof good, CAST_NS_RECEIVER, "{\"type\":\"RECEIVER_STATUS\",\"requestId\":2,\"status\":{\"applications\":["
		"{\"appId\":\"0F5096E8\",\"sessionId\":\"7a1c-22\",\"transportId\":\"web-9\"}]}}");

	for (int i = 0; i < 200000; i++) {
		const size_t n = rnd() % 600;
		uint8_t *d = malloc(n ? n : 1);

		if (i % 3 == 0) {
			for (size_t k = 0; k < n; k++) d[k] = (uint8_t)rnd();
		} else if (i % 3 == 1) {
			/* a right message, some bytes changed, cut */
			const size_t take = n < gn - 4 ? n : gn - 4;

			memcpy(d, good + 4, take);
			for (int k = rnd() % 4; k > 0 && take; k--) d[rnd() % take] ^= (uint8_t)(1u << (rnd() & 7));
			if (cast_read(d, take, &m)) {
				cast_heard(&m, "0F5096E8", &news);
				CHECK(strlen(news.session) < sizeof news.session && strlen(news.transport) < sizeof news.transport);
				CHECK(strlen(m.source) < sizeof m.source && strlen(m.ns) < sizeof m.ns);
			}
		} else {
			const size_t take = n < an ? n : an;

			memcpy(d, base, take);
			for (int k = rnd() % 4; k > 0 && take; k--) d[rnd() % take] ^= (uint8_t)(1u << (rnd() & 7));
			if (castfind_read(d, take, &tv)) CHECK(strlen(tv.name) < sizeof tv.name && tv.port);
		}
		if (i % 3 == 0) {
			if (cast_read(d, n, &m)) cast_heard(&m, "0F5096E8", &news);
			castfind_read(d, n, &tv);
			cast_whole(d, n);
		}
		free(d);
	}
	/* a length of bytes that says more than there is */
	{
		const uint8_t lie[] = { 0x12, 0xff, 0xff, 0xff, 0xff, 0x0f, 'a' }, endless[] = { 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80 };

		CHECK(!cast_read(lie, sizeof lie, &m) && !cast_read(endless, sizeof endless, &m) && !cast_read(lie, 0, &m));
	}
}

int main(void)
{
	messages();
	heard();
	found();
	pings();
	hostile();
	if (fails) { printf("zycast-check: %d failed\n", fails); return 1; }
	printf("zycast-check: ok\n");
	return 0;
}
