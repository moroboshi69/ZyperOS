/* SPDX-License-Identifier: GPL-3.0-only */
/* See castfind.h. */
#include <stdlib.h>
#include <string.h>

#include "../mdns.h"
#include "castfind.h"

#define SERVICE "_googlecast._tcp.local"
#define T_A   1
#define T_PTR 12
#define T_TXT 16
#define T_SRV 33

static unsigned rd16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

size_t castfind_ask(uint8_t *out, size_t room)
{
	static const uint8_t q[] = {
		0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
		11, '_', 'g', 'o', 'o', 'g', 'l', 'e', 'c', 'a', 's', 't', 4, '_', 't', 'c', 'p', 5, 'l', 'o', 'c', 'a', 'l', 0,
		0, T_PTR, 0x80, 1,           /* PTR, class IN, the answer to us alone */
	};

	if (room < sizeof q) return 0;
	memcpy(out, q, sizeof q);
	return sizeof q;
}

/* A value for the screen: printable, well-formed UTF-8, cut to fit at a
 * character's end */
static void text(char *out, size_t room, const uint8_t *d, size_t n)
{
	size_t used = 0, i = 0;

	while (i < n) {
		const uint8_t c = d[i];
		const size_t len = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0;
		static const uint32_t least[5] = { 0, 0, 0x80, 0x800, 0x10000 };
		uint32_t u = len == 1 ? c : len ? c & (0xffu >> (len + 1)) : 0;
		bool ok = len && i + len <= n;

		for (size_t k = 1; ok && k < len; k++) {
			ok = (d[i + k] & 0xc0) == 0x80;
			u = u << 6 | (d[i + k] & 0x3f);
		}
		/* Its shortest form, a character there is, and one that is drawn:
		 * no control (C0, DEL, C1), no half of a pair, and none of the
		 * marks that turn the direction of the text around it, with which
		 * a name could show as another name */
		ok = ok && u >= least[len] && u <= 0x10ffff && u >= 0x20 && !(u >= 0x7f && u <= 0x9f) && !(u >= 0xd800 && u <= 0xdfff) &&
		     u != 0x200e && u != 0x200f && u != 0x061c && !(u >= 0x202a && u <= 0x202e) && !(u >= 0x2066 && u <= 0x2069) && u != 0xfeff;
		if (!ok) { i++; continue; }
		if (used + len >= room) break;
		memcpy(out + used, d + i, len);
		used += len;
		i += len;
	}
	out[used] = 0;
}

/* A TXT record's pieces: "key=value", each after its length */
static void txt(const uint8_t *d, size_t n, cast_tv *tv)
{
	size_t at = 0;

	while (at < n) {
		const size_t len = d[at];
		const uint8_t *s = d + at + 1;

		if (len > n - at - 1) return;
		if (len > 3 && s[2] == '=') {
			if (s[0] == 'f' && s[1] == 'n') text(tv->name, sizeof tv->name, s + 3, len - 3);
			else if (s[0] == 'm' && s[1] == 'd') text(tv->model, sizeof tv->model, s + 3, len - 3);
			else if (s[0] == 'i' && s[1] == 'd') text(tv->id, sizeof tv->id, s + 3, len - 3);
			else if (s[0] == 'c' && s[1] == 'a') {
				char num[12];

				text(num, sizeof num, s + 3, len - 3);
				tv->can = (unsigned)strtoul(num, NULL, 10);
			}
		}
		at += 1 + len;
	}
}

bool castfind_read(const uint8_t *p, size_t n, cast_tv *tv)
{
	char who[256] = "", host[256] = "", name[256];
	bool has_srv = false, has_a = false;
	size_t off = 12;
	unsigned records;

	memset(tv, 0, sizeof *tv);
	if (n < 12 || !(p[2] & 0x80)) return false;            /* an answer */
	for (unsigned i = rd16(p + 4); i; i--) {
		if (!mdns_read_name(p, n, &off, name, sizeof name) || n - off < 4) return false;
		off += 4;
	}
	/* The records in the order receivers send them: the PTR names one
	 * receiver, and its SRV, TXT and A follow. One packet, one receiver:
	 * records about another name are passed over. */
	records = rd16(p + 6) + rd16(p + 8) + rd16(p + 10);
	for (; records; records--) {
		unsigned type, len;
		const uint8_t *d;
		size_t at;

		if (!mdns_read_name(p, n, &off, name, sizeof name) || n - off < 10) return false;
		type = rd16(p + off);
		len = rd16(p + off + 8);
		off += 10;
		if (len > n - off) return false;
		d = p + off;
		at = off;
		off += len;
		if (type == T_PTR && !strcmp(name, SERVICE) && !who[0]) {
			if (!mdns_read_name(p, at + len, &at, who, sizeof who)) return false;
		} else if (type == T_SRV && who[0] && !strcmp(name, who) && len > 6) {
			tv->port = (uint16_t)rd16(d + 4);
			at += 6;
			if (!mdns_read_name(p, at - 6 + len, &at, host, sizeof host)) return false;
			has_srv = tv->port != 0;
		} else if (type == T_TXT && who[0] && !strcmp(name, who)) {
			txt(d, len, tv);
		} else if (type == T_A && len == 4 && host[0] && !strcmp(name, host)) {
			memcpy(tv->addr, d, 4);
			has_a = true;
		}
	}
	return has_srv && has_a && tv->name[0];
}
