/* SPDX-License-Identifier: GPL-3.0-only */
#include "zypernet.h"
#include "cableid.h"

#include <stdlib.h>
#include <string.h>

enum { HAVE = 1, NEED, OFFER, ACCEPT, DECLINE, VERIFIED };
enum phase { SETUP, PLAY, DONE };

struct zn_session {
	zn_link link;
	zn_core core;
	enum phase phase;
	unsigned mine, delay, corrections;
	uint16_t allowed;
	bool analog;
	size_t rom_limit;
	zn_pad held;
	uint32_t frame, next; /* next local simulation, next remote input to read */
	zn_pad pads[ZN_WINDOW + 1][ZN_PORTS];
	uint8_t digest[32], *snapshots, *received;
};

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = v >> 24;
	p[1] = v >> 16;
	p[2] = v >> 8;
	p[3] = v;
}

static uint32_t get32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

const char *zn_message(enum zn_result r)
{
	static const char *const messages[] = {
		"OK", "Invalid session", "Connection lost", "Incompatible game settings or core",
		"Transfer declined", "Invalid ROM or checksum", "Core error", "Game states differ",
		"Invalid controller input", "Insufficient memory"
	};
	return (unsigned)r < sizeof messages / sizeof *messages ? messages[r] : "Unknown error";
}

void zn_close(zn_session *s)
{
	if (!s) return;
	free(s->snapshots);
	free(s->received);
	free(s);
}

static enum zn_result consent(const zn_link *link, bool host, size_t n, const uint8_t *hash)
{
	bool yes = link->approve && link->approve(host, n, hash);
	uint8_t answer = yes ? (host ? OFFER : ACCEPT) : DECLINE;
	if (!link->send(&answer, 1)) return ZN_IO;
	return yes ? ZN_OK : ZN_DECLINED;
}

/* Only the host identifies a ROM. A guest never sends its own library's
 * hashes, and a mismatch never grants permission to send any file. */
static enum zn_result agree_rom(zn_session *s, zn_rom local, zn_rom *game)
{
	const zn_link *l = &s->link;
	uint8_t id[36], hash[32], reply;
	enum zn_result r;
	if (local.size) cableid_sha256(local.data, local.size, hash);
	if (s->mine == 0) {
		put32(id, (uint32_t)local.size);
		memcpy(id + 4, hash, 32);
		if (!l->send(id, sizeof id) || !l->recv(&reply, 1)) return ZN_IO;
		if (reply == NEED) {
			r = consent(l, true, local.size, hash);
			if (r != ZN_OK) return r;
			if (!l->recv(&reply, 1)) return ZN_IO;
			if (reply != ACCEPT) return reply == DECLINE ? ZN_DECLINED : ZN_INVALID;
			if (!l->send(local.data, local.size)) return ZN_IO;
		} else if (reply != HAVE) return ZN_INVALID;
		uint8_t proof[33];
		if (!l->recv(proof, sizeof proof)) return ZN_IO;
		if (proof[0] != VERIFIED || memcmp(proof + 1, hash, 32)) return ZN_BAD_ROM;
	} else {
		if (!l->recv(id, sizeof id)) return ZN_IO;
		uint32_t n = get32(id);
		if (!n || n > s->rom_limit) return ZN_BAD_ROM;
		reply = local.size == n && !memcmp(hash, id + 4, 32) ? HAVE : NEED;
		if (!l->send(&reply, 1)) return ZN_IO;
		if (reply == NEED) {
			if (!l->recv(&reply, 1)) return ZN_IO;
			if (reply != OFFER) return reply == DECLINE ? ZN_DECLINED : ZN_INVALID;
			r = consent(l, false, n, id + 4);
			if (r != ZN_OK) return r;
			s->received = malloc(n);
			if (!s->received) return ZN_NO_MEMORY;
			if (!l->recv(s->received, n)) return ZN_IO;
			cableid_sha256(s->received, n, hash);
			if (memcmp(hash, id + 4, 32)) return ZN_BAD_ROM;
			local = (zn_rom){ s->received, n };
		}
		uint8_t proof[33] = { VERIFIED };
		memcpy(proof + 1, hash, 32);
		if (!l->send(proof, sizeof proof)) return ZN_IO;
	}
	*game = local;
	return ZN_OK;
}

uint16_t zn_buttons(enum zn_system system)
{
	switch (system) {
	case ZN_GB: case ZN_GBC: case ZN_NES: return 0x01fd;
	case ZN_SNES: return 0x0fff;
	case ZN_GBA: return 0x0dfd;
	case ZN_N64: return 0x3ffb; /* Select is a local modifier. */
	default: return 0;
	}
}

enum zn_result zn_open(zn_session **out, const zn_link *link, const zn_config *c,
                       zn_rom local, zn_rom *game)
{
	uint8_t hello[72] = { 'Z','N',1 }, other[72];
	if (!out || !game) return ZN_INVALID;
	*out = NULL;
	*game = (zn_rom){0};
	if (!c || !link || !link->send || !link->recv ||
	    !zn_buttons(c->system) ||
	    (c->mode != ZN_DELAY && c->mode != ZN_ROLLBACK)) return ZN_INVALID;
	/* Both linked consoles execute together. Their link coordinator does not
	 * serialize, so never predict inputs for them. */
	if (c->system != ZN_NES && c->system != ZN_SNES && c->mode != ZN_DELAY) return ZN_INCOMPATIBLE;
	if (local.size > zn_rom_limit(c->system) || (local.size && !local.data) || (!local.size && c->host))
		return ZN_BAD_ROM;

	hello[3] = c->host ? 0 : 1;
	hello[4] = c->system;
	hello[5] = c->mode;
	hello[6] = ZN_PORTS;
	hello[7] = ZN_WINDOW;
	memcpy(hello + 8, c->core, 32);
	memcpy(hello + 40, c->settings, 32);
	if (!link->send(hello, sizeof hello) || !link->recv(other, sizeof other)) return ZN_IO;
	hello[3] ^= 1;
	if (memcmp(hello, other, sizeof hello)) return ZN_INCOMPATIBLE;

	zn_session *s = calloc(1, sizeof *s);
	if (!s) return ZN_NO_MEMORY;
	s->link = *link;
	s->mine = c->host ? 0 : 1;
	s->allowed = zn_buttons(c->system);
	s->analog = c->system == ZN_N64;
	s->rom_limit = zn_rom_limit(c->system);
	s->next = s->delay = c->mode == ZN_DELAY ? ZN_WINDOW : 0;
	enum zn_result r = agree_rom(s, local, game);
	if (r != ZN_OK) zn_close(s);
	else *out = s;
	return r;
}

static enum zn_result check(zn_session *s, uint8_t type, uint32_t value)
{
	uint8_t local[37], remote[37];
	local[0] = type;
	put32(local + 1, value);
	if (!s->core.digest(local + 5)) return ZN_CORE_ERROR;
	if (!s->link.send(local, sizeof local) || !s->link.recv(remote, sizeof remote)) return ZN_IO;
	if (memcmp(local, remote, 5)) return ZN_INCOMPATIBLE;
	return memcmp(local + 5, remote + 5, 32) ? ZN_DESYNC : ZN_OK;
}

enum zn_result zn_ready(zn_session *s, const zn_core *core, uint32_t rate)
{
	if (!s || s->phase != SETUP || !core || !core->digest || !core->run || !rate) return ZN_INVALID;
	s->phase = DONE;
	if (!s->delay) {
		if (!core->save || !core->load || !core->state_size ||
		    core->state_size > SIZE_MAX / ZN_WINDOW) return ZN_CORE_ERROR;
		s->snapshots = calloc(ZN_WINDOW, core->state_size);
		if (!s->snapshots) return ZN_NO_MEMORY;
	}
	s->core = *core;
	enum zn_result r = check(s, 'R', rate);
	if (r == ZN_OK) s->phase = PLAY;
	return r;
}

static zn_pad *pads(zn_session *s, uint32_t f)
{
	return s->pads[f % (ZN_WINDOW + 1)];
}

static void *snapshot(zn_session *s, uint32_t f)
{
	return s->snapshots + (f % ZN_WINDOW) * s->core.state_size;
}

/* At input target 62 both algorithms have confirmed frames 0..59.
 * Carry their digest with the input instead of pausing for a round trip.
 * Even in rollback, the oldest outstanding input is never far enough back
 * to need a second digest slot. A replay replaces any speculative sum. */
static size_t input_size(const zn_session *s, uint32_t target)
{
	size_t base = s->analog ? 16 : 8;
	return base + (target > ZN_WINDOW && (target - ZN_WINDOW) % ZN_INTERVAL == 0 ? 32 : 0);
}

/* Axes are signed big-endian samples. Keep the magnitude symmetric:
 * (-32768)^2 + (-32768)^2 exceeds a signed 32-bit stick calculation. */
static int16_t axis(int16_t value) { return value == INT16_MIN ? -32767 : value; }

static void put_axis(uint8_t *p, int16_t value)
{
	p[0] = (uint16_t)value >> 8;
	p[1] = (uint8_t)value;
}

static int16_t get_axis(const uint8_t *p)
{
	int value = (int)p[0] << 8 | p[1];
	return value >= 32768 ? value - 65536 : value;
}

static bool simulate(zn_session *s, uint32_t f, bool replay)
{
	if (!s->core.run(pads(s, f), replay)) return false;
	return (f + 1) % ZN_INTERVAL != 0 || s->core.digest(s->digest);
}

static bool predict(zn_session *s, uint32_t f, bool replay)
{
	pads(s, f)[1 - s->mine] = s->held;
	return s->core.save(snapshot(s, f), s->core.state_size) && simulate(s, f, replay);
}

/* Confirm exactly one input, in order. All later guesses used the old
 * held value. Replace their snapshots too, before another correction. */
static enum zn_result receive(zn_session *s)
{
	uint8_t in[48];
	unsigned remote = 1 - s->mine;
	uint32_t f = s->next;
	size_t n = input_size(s, f), base = s->analog ? 16 : 8;
	if (!s->link.recv(in, n)) return ZN_IO;
	uint16_t mask = (uint16_t)in[6] << 8 | in[7];
	if (in[0] != 'I' || in[1] != remote || get32(in + 2) != f || (mask & ~s->allowed))
		return ZN_BAD_INPUT;
	zn_pad sample = { .buttons = mask };
	if (s->analog) {
		sample.x = get_axis(in + 8);
		sample.y = get_axis(in + 10);
		sample.rx = get_axis(in + 12);
		sample.ry = get_axis(in + 14);
		if (sample.x == INT16_MIN || sample.y == INT16_MIN ||
		    sample.rx == INT16_MIN || sample.ry == INT16_MIN) return ZN_BAD_INPUT;
	}
	if (n > base && memcmp(in + base, s->digest, 32)) return ZN_DESYNC;
	s->next++;
	s->held = sample;
	if (f >= s->frame) {
		pads(s, f)[remote] = sample;
	} else if (pads(s, f)[remote].buttons != mask) { /* digital rollback only */
		if (!s->core.load(snapshot(s, f), s->core.state_size)) return ZN_CORE_ERROR;
		pads(s, f)[remote] = sample;
		if (!simulate(s, f, true)) return ZN_CORE_ERROR;
		for (++f; f < s->frame; f++)
			if (!predict(s, f, true)) return ZN_CORE_ERROR;
		s->corrections++;
	}
	return ZN_OK;
}

enum zn_result zn_step(zn_session *s, uint16_t local)
{
	return zn_step_pad(s, (zn_pad){ .buttons = local });
}

enum zn_result zn_step_pad(zn_session *s, zn_pad local)
{
	if (!s || s->phase != PLAY) return ZN_INVALID;
	s->phase = DONE;
	if (!s->analog && (local.x || local.y || local.rx || local.ry)) return ZN_BAD_INPUT;
	if ((local.buttons & ~s->allowed) || s->frame >= UINT32_MAX - ZN_WINDOW) return ZN_BAD_INPUT;
	uint32_t now = s->frame, target = now + s->delay;
	size_t n = input_size(s, target), base = s->analog ? 16 : 8;
	uint8_t out[48] = { 'I', s->mine, 0, 0, 0, 0, local.buttons >> 8, local.buttons & 255 };
	if (s->analog) {
		put_axis(out + 8, local.x = axis(local.x));
		put_axis(out + 10, local.y = axis(local.y));
		put_axis(out + 12, local.rx = axis(local.rx));
		put_axis(out + 14, local.ry = axis(local.ry));
	}
	put32(out + 2, target);
	pads(s, target)[s->mine] = local;
	if (n > base) memcpy(out + base, s->digest, 32);
	if (!s->link.send(out, n)) return ZN_IO;

	while (s->next <= now && (s->delay || now - s->next >= ZN_WINDOW ||
	       (s->link.readable && s->link.readable(input_size(s, s->next))))) {
		enum zn_result r = receive(s);
		if (r != ZN_OK) return r;
	}
	bool ran = s->next <= now ? predict(s, now, false) : simulate(s, now, false);
	if (!ran) return ZN_CORE_ERROR;
	s->frame++;
	s->phase = PLAY;
	return ZN_OK;
}

enum zn_result zn_finish(zn_session *s)
{
	if (!s || s->phase != PLAY) return ZN_INVALID;
	s->phase = DONE;
	while (s->next < s->frame + s->delay) {
		enum zn_result r = receive(s);
		if (r != ZN_OK) return r;
	}
	return check(s, 'F', s->frame);
}

unsigned zn_corrections(const zn_session *s)
{
	return s->corrections;
}
