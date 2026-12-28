/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zycast/caststream.h: a mirrored picture and its sound as a Cast
 * receiver takes them ("Cast Streaming"), as bytes. No sockets here.
 *
 * After the mirroring app runs (castctl.h), the sender says one OFFER on the
 * app's conversation and hears one ANSWER with a UDP port. Everything else
 * goes to that port:
 *
 *   A frame (one H.264 picture with start codes, or one Opus packet) is
 *   sealed whole with AES-128 in counter mode: the key and a mask of 16
 *   bytes each are the sender's making, a pair a stream, said in the OFFER
 *   (which is why the control channel is TLS). The counter's first block is
 *   16 zeros with the frame's number in bytes 8 to 11, each byte XOR the
 *   mask's.
 *
 *   The sealed frame goes out in packets of 1472 bytes at most: RTP's 12
 *   bytes (the last packet of a frame has the mark), then Cast's 7:
 *
 *     1  0x80 a whole picture | 0x40 the next-but-five byte is there | 0
 *     1  the frame's number, its low 8 bits
 *     2  this packet's number in the frame, from 0
 *     2  the frame's last packet's number
 *     1  the number of the frame this one is made from (its own, for a
 *        whole picture), its low 8 bits
 *
 *   Every 500 ms the sender says a report (RTCP SR, 28 bytes, alone). The
 *   receiver says what it has: a "CAST" message (RTCP type 206, kind 15)
 *   with the last frame it has whole and all before it (the checkpoint) and
 *   the packets it misses, and a PLI (206, kind 1) when it needs a whole
 *   picture. A missed packet is sent again; all sizes most significant
 *   byte first. Neither the packets' heads nor RTCP are sealed or signed:
 *   the caller takes RTCP only from the receiver's own address and port. */
#ifndef ZYCAST_CASTSTREAM_H
#define ZYCAST_CASTSTREAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CAST_PACKET   1472               /* a packet's most: Ethernet's 1500 less IP and UDP */
#define CAST_HEAD     19
#define CAST_PIECE    (CAST_PACKET - 23) /* a frame's bytes in each packet but its last */
#define CAST_REPORT   28
#define CAST_REPORT_MS 500
#define CAST_PT_VIDEO 96                 /* the numbers Android TV sets want, and all others take */
#define CAST_PT_SOUND 127
#define CAST_LOSSES   64

typedef struct {
	uint32_t ssrc;                       /* ours; the sound's under 50001, the picture's over */
	uint32_t theirs;                     /* the receiver's for this stream, from the ANSWER */
	uint8_t  pt;
	uint16_t seq;                        /* counts every packet sent, those sent again too */
	uint32_t packets, octets;
	uint8_t  key[16], mask[16];
} cast_stream;

/* The OFFER's JSON: a picture of w x h at `fps` and `kbps` at most, the
 * sound, and `delay_ms`, how long the receiver holds a frame before it shows
 * it. The length, or 0 when it does not fit. */
size_t cast_offer(char *out, size_t room, int seq, const cast_stream *video, const cast_stream *sound,
                  int w, int h, int fps, int kbps, int delay_ms);

typedef struct {
	uint16_t port;
	bool     video, sound;               /* which of the two the receiver takes */
	uint32_t video_theirs, sound_theirs;
} cast_reply;

/* The ANSWER to OFFER `seq`: false for one that is not "ok", is for another
 * OFFER, has no port, or takes neither stream */
bool cast_answer(const char *json, size_t n, int seq, cast_reply *r);

/* A picture as x264 gives it with b_annexb 0 (each NAL after its length in
 * 4 bytes) to the form Cast takes (each after 00 00 00 01), in place. False
 * for lengths that do not add up; the bytes are then as they were. */
bool cast_annexb(uint8_t *au, size_t n);

/* Seals (and opens: it is the same) a whole frame in place */
bool cast_seal(const cast_stream *s, uint32_t frame, uint8_t *d, size_t n);

/* How many packets a frame of n bytes is: 1 at least */
int cast_pieces(size_t n);

/* Packet `piece` of a sealed frame, numbered and counted as sent now: its
 * length in out, or 0 for a piece the frame does not have. `from` is the
 * frame this one is made from; `ts` its time in the stream's own count. */
size_t cast_packet(cast_stream *s, const uint8_t *sealed, size_t n, uint32_t frame, bool whole, uint32_t from,
                   uint32_t ts, int piece, uint8_t out[CAST_PACKET]);

/* The sender's report: `ts` is the stream's time at `ntp` (seconds since
 * 1900 in the high half) */
void cast_report(const cast_stream *s, uint64_t ntp, uint32_t ts, uint8_t out[CAST_REPORT]);

typedef struct {
	uint8_t  frame;                      /* low 8 bits; after the checkpoint */
	uint16_t piece;                      /* 0xffff: all of the frame */
	uint8_t  more;                       /* bit i: piece + 1 + i is missed too */
} cast_loss;

typedef struct {
	bool      pli;
	bool      has;                       /* a "CAST" message was in it */
	uint8_t   checkpoint;                /* low 8 bits of the last frame that is whole with all before it */
	uint16_t  delay_ms;
	int       losses;
	cast_loss loss[CAST_LOSSES];
	bool      timed;                     /* its report names a report of ours: */
	uint32_t  lsr, dlsr;                 /* that one's time (the middle 32 bits of its NTP), and how
	                                      * long the receiver held it, in 1/65536 s */
} cast_feedback;

/* What the receiver's RTCP says to stream `s` (parts for another stream are
 * passed over). False for bytes that are not RTCP from end to end. */
bool cast_rtcp_read(const uint8_t *in, size_t n, const cast_stream *s, cast_feedback *f);

#endif
