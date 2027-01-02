/* SPDX-License-Identifier: GPL-3.0-only */
/* One guest of a game that the handheld shares: its socket once it may play
 * (web.h), what it sent that is not a whole message yet, and what is on its
 * way to it.
 *
 * What a guest may send, each a binary message, little-endian:
 *
 *   'V' + u8    1: pictures, from a KEY; 0: none
 *   'A' + u32   a picture that it has drawn (an ack), by the frame's number
 *   'K'         a KEY next: it could not read a picture, so it has none to
 *               add a delta to
 *   'P' + u16   the buttons it holds now, RetroPad bits
 *   'J' + le16 + le16 + le16    the same on the Nintendo 64, with the stick's
 *               X and Y, signed
 *   'U' + u8    1: the game's sound too (sound.h); 0: no more of it
 *
 * Anything else, and anything ws_parse refuses, closes it: the page is the
 * only client and is written beside this file, so a message it would never
 * send is a page that is not ours. A ping gets its pong and a close its close
 * here, without the caller.
 *
 * What goes to it: its status as text ("S" and a line of JSON), pictures as
 * binary (codec.h), and the sound, binary too. A piece of sound is small and
 * late at once, so it goes before a picture that has not started. With the
 * last one still here none is made, and its samples wait in the share. Two
 * pictures at most wait for an ack, so a slow link gets fewer pictures rather
 * than a queue of old ones, and the game never waits whatever the guest does.
 * A picture is encoded only when the socket can take it now (guest_ready), so
 * the one waiting is the share's newest. Once encoded it is a link in the
 * codec's chain of deltas and goes. One that has started out finishes before
 * anything else, as a WebSocket's frames cannot interleave. Until then a
 * status or a close goes first, and a close drops a picture that has not
 * started.
 *
 * A page can be quiet while the game runs: nobody presses a button, and the
 * picture stands still. So it is asked with a WebSocket ping, and any byte
 * from it counts, its browser's own pong too. One that has sent nothing for
 * GUEST_QUIET_MS is gone: a phone that walked out of range, or a tab closed
 * while it was, sends no FIN, and TCP would take many minutes to say so, all
 * of them with the second player held and the same friend's reload told it is
 * taken. One quiet for GUEST_NAP_MS is asleep (guest_asleep): a phone stops
 * the page that it no longer shows, and says nothing. It keeps its place for
 * the time above, unless the same phone opens the page again (stream.c's seat).
 *
 * The socket is non-blocking and every call does a bounded amount, as in
 * src/httpd.h: one thread has all the sockets. */
#ifndef ZYPERNET_GUEST_H
#define ZYPERNET_GUEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sound.h"
#include "framepace.h"

#define GUEST_HEAD     10    /* the longest frame head, ws_frame_head's */
#define GUEST_FLIGHT   ZN_PACE_FLIGHT  /* frames sent and not acked, at most */
#define GUEST_QUIET_MS 5000  /* not a byte from it, or no picture acked */
#define GUEST_NAP_MS   1000  /* not a byte from it: its page is asleep */
#define GUEST_PING_MS   500  /* one probe before a quiet seat can change hands */

typedef struct {
	int      fd;                    /* -1: the slot is free */
	uint8_t  in[256];               /* read, not a whole message yet */
	size_t   in_used;
	uint8_t  ctl[512];              /* status, pongs and the close, in order */
	size_t   ctl_len, ctl_sent;
	uint8_t *out;                   /* GUEST_HEAD bytes, then a frame message */
	size_t   out_cap;               /* the message's most bytes */
	size_t   out_start;             /* where the frame's head begins in out */
	size_t   out_at, out_end;       /* still to go; out_end 0 for no frame */
	uint8_t  snd[GUEST_HEAD + ZN_SND_MAX];  /* a piece of sound, its head before it */
	size_t   snd_start, snd_at, snd_end;   /* as out's; snd_end 0 for none */
	uint32_t last_frame;            /* the newest frame put to it */
	uint32_t flight[GUEST_FLIGHT];  /* sent and not acked */
	int      nflight;
	bool     picture;                /* asked for pictures (V) */
	bool     n64;                    /* seated with the N64 wire profile */
	long     ping_ms;
	zn_pace pace;
	bool     closing;               /* our close is queued: nothing else goes */
	bool     heard;                 /* its close came, or it can no longer be read */
	bool     shut;                  /* our close is out, since shut_ms */
	long     shut_ms;
	long     in_ms;                 /* when it last sent a byte, or came */
	long     wait_ms;               /* when a frame went out with none unacked */
	long     quiet_ms;              /* went for its silence: since when; else 0 */
	bool     dead;                  /* drop it: the socket failed or it flooded */
	const char *why;                /* why it went, for the log; NULL while here */
} guest;

typedef struct {
	int  pad;                       /* the last P or J, -1 when none came */
	uint32_t stick;                 /* J: two signed little-endian 16-bit axes */
	uint32_t seen;                  /* union of pads in this read */
	int  video;                     /* last V, or -1 */
	bool video_off;                 /* V0 came, even if followed by V1 */
	bool key;                       /* a 'K' came */
	int  sound;                     /* the last 'U' read, 0 or 1, -1 when none came */
	bool moved;                     /* a byte went either way */
} guest_news;

/* The slot's frame buffer, once at start, for messages of up to `cap` bytes */
bool guest_alloc(guest *g, size_t cap);

/* A guest on `fd`, at `now_ms`, that sent `n` bytes already */
void guest_open(guest *g, int fd, const uint8_t *sent, size_t n, long now_ms);

/* The socket closed, the slot free */
void guest_drop(guest *g);

/* Not a byte from it for GUEST_NAP_MS, read or still in its socket (a loop
 * that ran late has not read it yet) */
bool guest_asleep(const guest *g, long now_ms);

/* A text message, queued; false when there is no room or it is closing */
bool guest_text(guest *g, const char *s);

/* A close with `code` (RFC 6455, 7.4), queued; once it is out and the
 * guest's own close has come (or half a second has gone), guest_poll says the
 * guest is over */
void guest_close(guest *g, unsigned code);

/* Whether a frame may be put now: open, nothing of its own going out, fewer
 * than GUEST_FLIGHT unacked, and the socket able to take more */
bool guest_ready(guest *g);

/* Where the next frame's message goes and its room; then guest_frame_put
 * with its length sends it on its way */
uint8_t *guest_frame_room(guest *g, size_t *cap);
void guest_frame_put(guest *g, size_t len, uint32_t frame, long now_ms);

/* Where a piece of sound goes (ZN_SND_MAX bytes), NULL while the last one is
 * still here or the guest is closing; then guest_sound_put with its length */
uint8_t *guest_sound_room(guest *g);
void guest_sound_put(guest *g, size_t len);

/* Moves the guest along: writes what is queued, reads what came, answers
 * pings and closes, counts acks. The newest pad in `news`. False when the
 * guest is over (it hung up, failed, went quiet, or its close is done):
 * guest_drop it. */
bool guest_poll(guest *g, long now_ms, guest_news *news);

#endif
