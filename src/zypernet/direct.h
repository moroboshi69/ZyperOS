/* SPDX-License-Identifier: GPL-3.0-only */
/* One guest's page over WebRTC: ICE-lite, DTLS and one data channel. It
 * carries words and records both ways, as a page's WebSocket does, and it
 * knows nothing of a game or a system: web.c opens it and says who may come,
 * and the guest's own game (ds.c) reads and writes it.
 *
 * A page from a secure address (https) may open no ws:// connection to the
 * local network. It may open a WebRTC one, and that needs no server between
 * the two: the link the guest opens names our address, our port, the key
 * and our certificate. The browser makes every connectivity check itself and
 * signs it with the key, and it refuses any other certificate. We answer
 * only a check with the right signature (../zystream/stun.h), and the guest
 * still says the key inside the encrypted channel, as at every door (door.h). */
#ifndef ZYPERNET_DIRECT_H
#define ZYPERNET_DIRECT_H

#include <netinet/in.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ZN_DIRECT_BODY 16000u   /* the longest words or record to a guest */
#define ZN_DIRECT_TAKE 2064u    /* and from one: site/play/direct.js says it too */

typedef struct zn_direct zn_direct;

/* Opens a UDP port on `own` alone and makes a certificate for this session.
 * `key` is 32 hex digits. NULL where this build has no data channel. */
zn_direct *zn_direct_open(struct in_addr own, int port, const char *key);
void zn_direct_close(zn_direct *d);
/* For poll: -1 and no events for NULL. None too while messages wait to be
 * taken, so that a full box does not turn the loop. */
int zn_direct_fd(const zn_direct *d);
short zn_direct_events(const zn_direct *d);
unsigned zn_direct_waiting(const zn_direct *d);   /* messages that wait */
int zn_direct_port(const zn_direct *d);
const uint8_t *zn_direct_print(const zn_direct *d);   /* SHA-256, 32 bytes */
/* Read what has come and keep the timers. Call at least every `wait` ms. */
void zn_direct_run(zn_direct *d, int64_t now);
int zn_direct_wait(const zn_direct *d);
/* The address that the guest's way leads to, 0 before its first check */
struct in_addr zn_direct_guest(const zn_direct *d);
int64_t zn_direct_heard(const zn_direct *d);      /* the guest's last packet, in run's time */
bool zn_direct_ready(const zn_direct *d);
/* The channel was open and is gone. zn_direct_again waits for another guest. */
bool zn_direct_failed(const zn_direct *d);
void zn_direct_again(zn_direct *d);
/* A guest that came in keeps the place: no new connection takes it. */
void zn_direct_hold(zn_direct *d);
/* op is the WebSocket's own: 1 for words, 2 for bytes. 1 done, 0 not yet
 * (none waits, or no space), -1 failed. */
int zn_direct_recv(zn_direct *d, unsigned *op, uint8_t *body, size_t cap, size_t *n);
int zn_direct_send(zn_direct *d, unsigned op, const void *body, size_t n);
/* The last words of a session: returns when the guest has them, after
 * LAST_MS at most. What still comes in is left unread. */
void zn_direct_last(zn_direct *d, const char *words, size_t n);

#endif
