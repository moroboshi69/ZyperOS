/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
#ifndef ZYPERNET_GAMESHARE_H
#define ZYPERNET_GAMESHARE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Guest players (NES player 2 first), between Diatom and ZyperNet's
 * browser server (stream.c).
 *
 * A second player joins from a browser. ZyperNet serves the page, so it
 * needs the game's picture, and Diatom needs the guest's buttons. The two cross
 * between the processes as plain memory: one file in /tmp (RAM on the
 * device), mapped by both. Diatom writes the frames and reads the pad words;
 * ZyperNet reads the frames and writes the pad words. No socket line per frame,
 * and nothing for Diatom to wait for: the Pixel must never drop a frame for
 * a guest.
 *
 * What a guest gets is the system's: the launcher's system table says which
 * RetroPad buttons it has and how many play at once, SETPLAYER2 tells Diatom,
 * and Diatom writes them here (buttons, players) for ZyperNet, which tells
 * the page. The NES is 0x01FD and 2. The Pixel's own player is port 0; the
 * guests are ports 1 to players-1, each with its own pad word (pad[k] is port
 * k+1's) and its bit in guests. One beat for all: it is the server's,
 * not a guest's.
 *
 * Three slots, as in src/mp4frame.h: Diatom writes the slot after the newest,
 * so it never writes the one ZyperNet may be reading, and each slot's sequence
 * number is odd while it is being written (a seqlock), so even a reader that
 * stalled for a whole frame cannot keep a half-written picture.
 *
 * A picture is XRGB8888, each row exactly w x 4 bytes. Diatom converts what
 * the core hands over (libretro's 0RGB1555, XRGB8888 or RGB565) as it copies,
 * so ZyperNet never has to know the core's format.
 *
 * Diatom writes magic and version last, once the rest of the file is set
 * (players and buttons too), so a reader that sees them sees a file it can
 * use.
 *
 * Shared by Diatom, by ZyperNet (src/zypernet/stream.c) and its feed
 * (tools/zypernet/feed.c), and by tools/zypernet/share-check.c. Either license,
 * for the same reason as src/osdbar.c. */

#define ZN_SHARE_PATH       "/tmp/zyperos-p2"
#define ZN_SHARE_MAGIC      0x50325348u          /* "P2SH" */
#define ZN_SHARE_VERSION    3u
#define ZN_SHARE_SLOTS      3
#define ZN_SHARE_MAX_W      640
#define ZN_SHARE_MAX_H      480
#define ZN_SHARE_HEAD       4096u
#define ZN_SHARE_SLOT_BYTES ((uint32_t)ZN_SHARE_MAX_W * ZN_SHARE_MAX_H * 4u)   /* XRGB8888 */
/* The game's sound, for a guest who asks for it: a ring of 16-bit mono
 * samples at the core's own rate, after the frame slots. 16384 samples are
 * a third of a second at 48000: ZyperNet reads it every few milliseconds, and a
 * reader that falls further behind than the ring skips to now. A power of
 * two, so a position is its low bits. */
#define ZN_SHARE_SOUND       16384u
#define ZN_SHARE_SOUND_AT    (ZN_SHARE_HEAD + (uint32_t)ZN_SHARE_SLOTS * ZN_SHARE_SLOT_BYTES)
#define ZN_SHARE_SIZE       (ZN_SHARE_SOUND_AT + ZN_SHARE_SOUND * 2u)
#define ZN_SHARE_GUESTS      3                   /* ports 1 to 3; port 0 is the Pixel's player */
#define ZN_SHARE_PLAYERS_MAX (ZN_SHARE_GUESTS + 1)
/* Legacy P packets contain up to twelve RetroPad buttons. N64's J packet
 * has a separate layout selected by this exact mask. Diatom converts its
 * Z trigger and four C buttons to the core's RetroPad controls. */
#define ZN_SHARE_N64         0xFDFBu  /* A B - Start U D L R Z - L R Cu Cd Cl Cr */
#define ZN_SHARE_NO_PICTURE  1u       /* flags: use controls and audio only */
#define ZN_SHARE_PAD_MASK    0x01FDu             /* B SELECT START UP DOWN LEFT RIGHT A */
#define ZN_SHARE_PAD_CEILING 0x0FFFu             /* B Y SELECT START UP DOWN LEFT RIGHT A X L R */

typedef struct {
	uint32_t seq;              /* odd while the slot is being written */
	uint32_t w, h;
	uint32_t frame;            /* which picture this is, counted from 1 */
} zn_share_slot;

typedef struct {
	uint32_t magic, version;
	uint32_t latest;           /* Diatom: the slot with the newest whole frame */
	uint32_t frame;            /* Diatom: frames published, 0 = none yet */
	uint32_t players;          /* Diatom: 2 to ZN_SHARE_PLAYERS_MAX, before the magic */
	uint32_t buttons;          /* Diatom: the system's RetroPad bits, before the magic */
	uint32_t pad[ZN_SHARE_GUESTS];  /* ZyperNet: port k+1's RetroPad bits, within buttons */
	uint32_t pad_beat;         /* ZyperNet: bumped at least every 100 ms while it runs */
	uint32_t guests;           /* ZyperNet: bit k set while a browser plays port k+1 */
	zn_share_slot slot[ZN_SHARE_SLOTS];
	uint32_t sound_rate;       /* Diatom: the ring's samples a second, 0 = none yet */
	uint32_t sound_at;         /* Diatom: samples written since the start, going round at 2^32 */
	/* A zero demand word means a server older than it: use pad[] and keep
	 * the sound ring running. */
	uint32_t demand;
	uint32_t input[ZN_SHARE_GUESTS]; /* held bits below, unconsumed presses above */
	uint32_t stick[ZN_SHARE_GUESTS]; /* signed left X (low 16), Y (high 16), one atomic sample */
	uint32_t flags;            /* Diatom: video can fail during a session */
	uint32_t video_interval_us; /* ZyperNet: receiver pacing, 0 for no limit */
} zn_share_head;

#define ZN_SHARE_INPUT  1u  /* input[] valid */
#define ZN_SHARE_VIDEO  4u  /* a visible guest wants pictures */
#define ZN_SHARE_AUDIO  2u  /* at least one guest wants sound */

/* The daemon updates held buttons and adds rising edges in one atomic word.
 * A down and up between two polls (or in one TCP read) reach one frame.
 * The old pad words keep their exact meaning for an older Diatom. */
static inline void zn_share_pad_put(zn_share_head *hd, unsigned k, uint32_t held, uint32_t seen)
{
	uint32_t old = __atomic_load_n(&hd->input[k], __ATOMIC_RELAXED);
	uint32_t next;

	do {
		next = held | (old & 0xffff0000u) | ((seen & ~old) << 16);
	} while (!__atomic_compare_exchange_n(&hd->input[k], &old, next, false,
	                                      __ATOMIC_RELAXED, __ATOMIC_RELAXED));
	__atomic_store_n(&hd->pad[k], held, __ATOMIC_RELAXED);
}

/* Disconnect and timeout cancel unconsumed taps too. */
static inline void zn_share_pad_clear(zn_share_head *hd, unsigned k)
{
	__atomic_store_n(&hd->stick[k], 0u, __ATOMIC_RELAXED);
	__atomic_store_n(&hd->input[k], 0u, __ATOMIC_RELAXED);
	__atomic_store_n(&hd->pad[k], 0u, __ATOMIC_RELAXED);
}

static inline uint32_t zn_share_pad_take(zn_share_head *hd, unsigned k)
{
	if (!(__atomic_load_n(&hd->demand, __ATOMIC_ACQUIRE) & ZN_SHARE_INPUT))
		return __atomic_load_n(&hd->pad[k], __ATOMIC_RELAXED);
	uint32_t v = __atomic_load_n(&hd->input[k], __ATOMIC_RELAXED);
	if (v >> 16) v = __atomic_fetch_and(&hd->input[k], 0xffffu, __ATOMIC_RELAXED);
	return (v | (v >> 16)) & 0xffffu;
}

/* What SETPLAYER2 asked for, as the share holds it: the buttons within the
 * ceiling, the NES's when none is left (or none was asked); 2 to
 * ZN_SHARE_PLAYERS_MAX players, 2 for anything else. Diatom applies them to what
 * the launcher sends, and ZyperNet again to what it reads, since it sizes its
 * tables by players. */
static inline uint32_t zn_share_buttons(uint32_t asked)
{
	if (asked == ZN_SHARE_N64) return asked;
	asked &= ZN_SHARE_PAD_CEILING;
	return asked ? asked : ZN_SHARE_PAD_MASK;
}

static inline uint32_t zn_share_players(long asked)
{
	return asked >= 2 && asked <= ZN_SHARE_PLAYERS_MAX ? (uint32_t)asked : 2u;
}

static inline uint8_t *zn_share_slot_data(void *base, int s)
{
	return (uint8_t *)base + ZN_SHARE_HEAD + (uint32_t)s * ZN_SHARE_SLOT_BYTES;
}

/* ---- the writer (Diatom) ------------------------------------------------ */

/* libretro's numbering: 0 = 0RGB1555, 1 = XRGB8888, 2 = RGB565. A channel of
 * n bits widens by repeating its top bits, so full is full: 0xF800 is exactly
 * 0x00FF0000. */
static inline uint32_t zn_share_from1555(uint16_t v)
{
	uint32_t r = (v >> 10) & 31u, g = (v >> 5) & 31u, b = v & 31u;

	return ((r << 3 | r >> 2) << 16) | ((g << 3 | g >> 2) << 8) | (b << 3 | b >> 2);
}

static inline uint32_t zn_share_from565(uint16_t v)
{
	uint32_t r = (v >> 11) & 31u, g = (v >> 5) & 63u, b = v & 31u;

	return ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
}

/* One writer, CPU or GPU. Commit only after every row is present. */
static inline int zn_share_begin(zn_share_head *hd)
{
	int s = (int)((__atomic_load_n(&hd->latest, __ATOMIC_RELAXED) + 1) % ZN_SHARE_SLOTS);

	__atomic_store_n(&hd->slot[s].seq, hd->slot[s].seq | 1u, __ATOMIC_RELAXED);
	__atomic_thread_fence(__ATOMIC_RELEASE);
	return s;
}

static inline void zn_share_commit(zn_share_head *hd, int s, unsigned w, unsigned h)
{
	hd->slot[s].w = w;
	hd->slot[s].h = h;
	hd->slot[s].frame = hd->frame + 1u;

	__atomic_store_n(&hd->slot[s].seq, hd->slot[s].seq + 1u, __ATOMIC_RELEASE);
	__atomic_store_n(&hd->latest, (uint32_t)s, __ATOMIC_RELEASE);
	__atomic_store_n(&hd->frame, hd->slot[s].frame, __ATOMIC_RELEASE);
}

/* Diatom: copy a w x h frame (fmt: 0 = 0RGB1555, 1 = XRGB8888, 2 = RGB565,
 * libretro's numbering) into the slot after `latest` as XRGB8888, seqlocked.
 * A mode larger than the pixel store cannot be sent losslessly. */
static inline void zn_share_write(void *base, const void *px, unsigned w, unsigned h,
                             size_t pitch, int fmt)
{
	zn_share_head *hd = base;
	uint8_t *dst;
	int s;

	if (!w || !h || !px) return;
	if (w > ZN_SHARE_MAX_W || h > ZN_SHARE_MAX_H) {
		if (hd->buttons == ZN_SHARE_N64) __atomic_store_n(&hd->flags, ZN_SHARE_NO_PICTURE, __ATOMIC_RELEASE);
		return;
	}
	if (pitch < w * (fmt == 1 ? 4u : 2u) || pitch > SIZE_MAX / h) return;
	s = zn_share_begin(hd);
	dst = zn_share_slot_data(base, s);

	for (unsigned y = 0; y < h; y++) {
		const uint8_t *row = (const uint8_t *)px + (size_t)y * pitch;
		uint32_t *out = (uint32_t *)(void *)(dst + (size_t)y * w * 4u);

		if (fmt == 1) {
			memcpy(out, row, (size_t)w * 4u);
		} else {
			for (unsigned x = 0; x < w; x++) {
				uint16_t v;

				memcpy(&v, row + (size_t)x * 2u, 2);
				out[x] = fmt == 2 ? zn_share_from565(v) : zn_share_from1555(v);
			}
		}
	}
	zn_share_commit(hd, s, w, h);
}

/* Diatom: `frames` of the core's stereo sound into the ring as mono, and
 * the count after them. One writer, no lock and no wait: with nobody
 * reading, or a reader that is late, it writes on all the same, over the
 * oldest. */
static inline void zn_share_sound_write(void *base, const int16_t *stereo, size_t frames, uint32_t rate)
{
	zn_share_head *hd = base;
	int16_t *ring = (int16_t *)(void *)((uint8_t *)base + ZN_SHARE_SOUND_AT);
	uint32_t at = __atomic_load_n(&hd->sound_at, __ATOMIC_RELAXED);

	if (!stereo || !frames || !rate) return;
	if (hd->sound_rate != rate) __atomic_store_n(&hd->sound_rate, rate, __ATOMIC_RELAXED);
	for (size_t i = 0; i < frames; i++)
		ring[(at + (uint32_t)i) & (ZN_SHARE_SOUND - 1u)] = (int16_t)(((int)stereo[2 * i] + (int)stereo[2 * i + 1]) / 2);
	__atomic_store_n(&hd->sound_at, at + (uint32_t)frames, __ATOMIC_RELEASE);
}

/* ---- the reader (ZyperNet) ---------------------------------------------- */

/* ZyperNet: the ring's samples from the reader's own place *at on, cap at the
 * most, into out; *at moves past them and *rate is theirs. 0 when there is
 * nothing new. A reader more than three quarters of the ring behind has
 * lost its place (the writer is about to write over it, or did): it skips to
 * a few milliseconds before now and says so with *lost, so the far end can
 * drop what it had queued. Read while the writer wrote over it, the copy
 * is thrown away the same way. */
static inline size_t zn_share_sound_read(void *base, uint32_t *at, int16_t *out, size_t cap,
                                    uint32_t *rate, bool *lost)
{
	const zn_share_head *hd = base;
	const int16_t *ring = (const int16_t *)(const void *)((const uint8_t *)base + ZN_SHARE_SOUND_AT);
	uint32_t w, have, n;

	*lost = false;
	if (hd->magic != ZN_SHARE_MAGIC || hd->version != ZN_SHARE_VERSION) return 0;
	w = __atomic_load_n(&hd->sound_at, __ATOMIC_ACQUIRE);
	*rate = __atomic_load_n(&hd->sound_rate, __ATOMIC_RELAXED);
	have = w - *at;
	if (!*rate || have == 0) return 0;
	if (have > ZN_SHARE_SOUND - ZN_SHARE_SOUND / 4u) {
		*at = w - (w - *at > ZN_SHARE_SOUND / 32u ? ZN_SHARE_SOUND / 32u : 0u);
		*lost = true;
		have = w - *at;
	}
	n = have < cap ? have : (uint32_t)cap;
	for (uint32_t i = 0; i < n; i++) out[i] = ring[(*at + i) & (ZN_SHARE_SOUND - 1u)];
	__atomic_thread_fence(__ATOMIC_ACQUIRE);
	if (__atomic_load_n(&hd->sound_at, __ATOMIC_RELAXED) - *at > ZN_SHARE_SOUND) {
		*at = __atomic_load_n(&hd->sound_at, __ATOMIC_RELAXED);
		*lost = true;
		return 0;
	}
	*at += n;
	return n;
}

/* ZyperNet: the newest whole frame into dst (w*h*4 bytes at most cap); false when
 * none, when torn twice in a row, or when it does not fit */
static inline bool zn_share_read(void *base, uint8_t *dst, size_t cap,
                            unsigned *w, unsigned *h, uint32_t *frame)
{
	const zn_share_head *hd = base;

	if (hd->magic != ZN_SHARE_MAGIC || hd->version != ZN_SHARE_VERSION) return false;
	if (__atomic_load_n(&hd->frame, __ATOMIC_ACQUIRE) == 0) return false;
	for (int attempt = 0; attempt < 2; attempt++) {
		int s = (int)(__atomic_load_n(&hd->latest, __ATOMIC_ACQUIRE) % ZN_SHARE_SLOTS);
		uint32_t seq = __atomic_load_n(&hd->slot[s].seq, __ATOMIC_ACQUIRE);
		uint32_t sw, sh, sf;
		size_t bytes;

		if (seq & 1u) continue;
		sw = hd->slot[s].w;
		sh = hd->slot[s].h;
		sf = hd->slot[s].frame;
		if (sw == 0 || sh == 0 || sw > ZN_SHARE_MAX_W || sh > ZN_SHARE_MAX_H) return false;
		bytes = (size_t)sw * sh * 4u;
		if (bytes > cap) return false;
		memcpy(dst, zn_share_slot_data(base, s), bytes);
		__atomic_thread_fence(__ATOMIC_ACQUIRE);
		if (__atomic_load_n(&hd->slot[s].seq, __ATOMIC_RELAXED) != seq) continue;
		*w = sw;
		*h = sh;
		*frame = sf;
		return true;
	}
	return false;
}

#endif
