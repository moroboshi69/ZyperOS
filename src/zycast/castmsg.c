/* SPDX-License-Identifier: GPL-3.0-only */
/* See castmsg.h. */
#include <string.h>

#include "castmsg.h"

/* ---- writing -------------------------------------------------------------- */

typedef struct {
	uint8_t *d;
	size_t   at, room;
	bool     full;
} wr;

static void w8(wr *w, unsigned v)
{
	if (w->at < w->room) w->d[w->at++] = (uint8_t)v;
	else w->full = true;
}

/* A number in pieces of seven bits, the least first (a "varint") */
static void wnum(wr *w, uint64_t v)
{
	while (v >= 0x80) { w8(w, (unsigned)(v & 0x7f) | 0x80); v >>= 7; }
	w8(w, (unsigned)v);
}

static void wtext(wr *w, int field, const char *s)
{
	const size_t n = strlen(s);

	w8(w, (unsigned)(field << 3 | 2));
	wnum(w, n);
	if (n > w->room - w->at) { w->full = true; return; }
	memcpy(w->d + w->at, s, n);
	w->at += n;
}

size_t cast_write(uint8_t *out, size_t room, const char *source, const char *dest, const char *ns, const char *json)
{
	wr w = { out, 4, room, false };
	size_t n;

	if (room < 4) return 0;
	w8(&w, 1 << 3); wnum(&w, 0);
	wtext(&w, 2, source);
	wtext(&w, 3, dest);
	wtext(&w, 4, ns);
	w8(&w, 5 << 3); wnum(&w, 0);
	wtext(&w, 6, json);
	n = w.at - 4;
	if (w.full || n > CAST_MSG_MAX) return 0;
	out[0] = (uint8_t)(n >> 24); out[1] = (uint8_t)(n >> 16); out[2] = (uint8_t)(n >> 8); out[3] = (uint8_t)n;
	return w.at;
}

/* ---- reading -------------------------------------------------------------- */

long cast_whole(const uint8_t *in, size_t have)
{
	uint32_t n;

	if (have < 4) return 0;
	n = (uint32_t)in[0] << 24 | (uint32_t)in[1] << 16 | (uint32_t)in[2] << 8 | in[3];
	if (n == 0 || n > CAST_MSG_MAX) return -1;
	return have - 4 >= n ? (long)n + 4 : 0;
}

/* A number at *at; false past the end or longer than a number is */
static bool rnum(const uint8_t *in, size_t n, size_t *at, uint64_t *v)
{
	*v = 0;
	for (int shift = 0; shift < 64; shift += 7) {
		uint8_t b;

		if (*at >= n) return false;
		b = in[(*at)++];
		*v |= (uint64_t)(b & 0x7f) << shift;
		if (!(b & 0x80)) return true;
	}
	return false;
}

/* A name: it fits, and has no byte that ends text early or starts a line */
static bool name(char *out, size_t room, const uint8_t *d, size_t n)
{
	if (!n || n >= room) return false;
	for (size_t i = 0; i < n; i++)
		if (d[i] < 0x20 || d[i] == 0x7f) return false;
	memcpy(out, d, n);
	out[n] = 0;
	return true;
}

bool cast_read(const uint8_t *in, size_t n, cast_msg *m)
{
	size_t at = 0;
	bool has_text = false, has_bytes = false;
	const uint8_t *text = NULL, *bytes = NULL;
	size_t tn = 0, bn = 0;
	uint64_t kind = 0;

	memset(m, 0, sizeof *m);
	if (!n || n > CAST_MSG_MAX) return false;
	while (at < n) {
		uint64_t key, v;
		unsigned field, wire;

		if (!rnum(in, n, &at, &key) || key >> 3 == 0 || key >> 3 > 0x1fffffff) return false;
		field = (unsigned)(key >> 3);
		wire = (unsigned)(key & 7);
		if (wire == 0) {
			if (!rnum(in, n, &at, &v)) return false;
			if (field == 5) kind = v;
		} else if (wire == 2) {
			if (!rnum(in, n, &at, &v) || v > n - at) return false;
			if (field == 2 && !name(m->source, sizeof m->source, in + at, (size_t)v)) return false;
			if (field == 3 && !name(m->dest, sizeof m->dest, in + at, (size_t)v)) return false;
			if (field == 4 && !name(m->ns, sizeof m->ns, in + at, (size_t)v)) return false;
			if (field == 6) { text = in + at; tn = (size_t)v; has_text = true; }
			if (field == 7) { bytes = in + at; bn = (size_t)v; has_bytes = true; }
			at += (size_t)v;
		} else if (wire == 1) {
			if (n - at < 8) return false;
			at += 8;
		} else if (wire == 5) {
			if (n - at < 4) return false;
			at += 4;
		} else return false;                /* groups: no message of this channel has one */
	}
	if (!m->source[0] || !m->dest[0] || !m->ns[0] || kind > 1) return false;
	m->binary = kind == 1;
	if (m->binary ? !has_bytes : !has_text) return false;
	m->data = m->binary ? bytes : text;
	m->len = m->binary ? bn : tn;
	return true;
}
