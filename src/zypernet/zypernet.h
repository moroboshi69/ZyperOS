/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPERNET_H
#define ZYPERNET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ZyperNet 1. One game per authenticated, ordered, full-duplex stream.
 * All operations run on the core thread. The transport owns timeouts and
 * cancellation. A failed call ends the game. Close the stream on either end.
 * See tools/zypernet/README.md for the bytes and the two timelines. */
enum { ZN_PORTS = 2, ZN_WINDOW = 2, ZN_INTERVAL = 60, ZN_ROM_MAX = 32 * 1024 * 1024 };
enum zn_system { ZN_NES = 1, ZN_SNES = 2, ZN_GBA = 3, ZN_GB = 4, ZN_GBC = 5,
                 /* 6 belongs to the independent DS radio transport. */
                 ZN_N64 = 7 };

static inline size_t zn_rom_limit(enum zn_system system)
{
	return system == ZN_N64 ? 64u * 1024u * 1024u : ZN_ROM_MAX;
}
enum zn_mode { ZN_DELAY = 1, ZN_ROLLBACK = 2 };
enum zn_result {
	ZN_OK, ZN_INVALID, ZN_IO, ZN_INCOMPATIBLE, ZN_DECLINED, ZN_BAD_ROM,
	ZN_CORE_ERROR, ZN_DESYNC, ZN_BAD_INPUT, ZN_NO_MEMORY,
	/* Not ends: what zn_turn says while the other end's input is not here */
	ZN_WAITING, ZN_AWAY
};

typedef struct {
	bool (*send)(const void *, size_t);   /* all bytes or fail */
	bool (*recv)(void *, size_t);
	bool (*readable)(size_t bytes);      /* optional, complete message available */
	bool (*approve)(bool sending, size_t bytes, const uint8_t sha256[32]);
} zn_link;

typedef struct {
	bool host;
	enum zn_system system;
	enum zn_mode mode;
	uint8_t core[32], settings[32];       /* SHA-256, never a path or a name */
} zn_config;

typedef struct {
	const void *data;
	size_t size;
} zn_rom;

/* Sample all axes at the same tick as the buttons. Only N64 carries
 * the axes on the wire. The digital formats keep their original sizes. */
typedef struct {
	uint16_t buttons;
	int16_t x, y, rx, ry;
} zn_pad;

typedef struct {
	bool (*run)(const zn_pad pads[ZN_PORTS], bool replay);
	bool (*digest)(uint8_t out[32]);      /* stable RAM and other canonical state */
	/* Only rollback requires local snapshots. Never send a core state. */
	size_t state_size;
	bool (*save)(void *, size_t);
	bool (*load)(const void *, size_t);
} zn_core;

typedef struct zn_session zn_session;

uint16_t zn_buttons(enum zn_system system);

/* Pass the same bytes to load_game that open returns in game. They remain
 * valid until close. Keep the local bytes alive and immutable until then.
 * Only a guest may supply {NULL,0}. Approval is per transfer, on both ends. */
enum zn_result zn_open(zn_session **out, const zn_link *link, const zn_config *config,
                       zn_rom local, zn_rom *game);
/* Call once, after loading a fresh game, before even a warm-up frame.
 * rate is the core's frames per second in millionths. */
enum zn_result zn_ready(zn_session *s, const zn_core *core, uint32_t rate);
/* One new local pad sample. The session owns sequencing and any replays. */
enum zn_result zn_step_pad(zn_session *s, zn_pad local);
enum zn_result zn_step(zn_session *s, uint16_t local);
/* The same frame of ZN_DELAY in three calls, none of which waits, for a host
 * whose loop answers its own keys while the other end is late. link.readable
 * is required. zn_offer once: this end's input is on its way. zn_turn until
 * ZN_OK: everything that arrived is taken, and the frame can run. Else
 * ZN_WAITING, or ZN_AWAY once the other end said it is paused and all it sent
 * before that has run. zn_frame: it runs. */
enum zn_result zn_offer(zn_session *s, zn_pad local);
enum zn_result zn_turn(zn_session *s);
enum zn_result zn_frame(zn_session *s);
/* Whether this end is paused, said as that changes, and again as a sign of
 * life while it sends no input. In any order with the three calls above. */
enum zn_result zn_say(zn_session *s, bool paused);
/* Both ends call at the same planned tick. For unilateral exit close instead. */
enum zn_result zn_finish(zn_session *s);
unsigned zn_corrections(const zn_session *s);
void zn_close(zn_session *s);
const char *zn_message(enum zn_result result);

#endif
