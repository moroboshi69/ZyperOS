/* SPDX-License-Identifier: GPL-3.0-only */
/* src/zycast/castctl.h: what is said on a Cast receiver's control channel
 * (castmsg.h carries it): the JSON a sender says, and what it hears back.
 * No sockets here.
 *
 * A sender's first minutes with a receiver:
 *
 *     to "receiver-0", connection:  {"type":"CONNECT"}
 *     to "receiver-0", heartbeat:   {"type":"PING"} every 5 s; the receiver
 *                                   says PONG, and PINGs too
 *     to "receiver-0", receiver:    {"type":"LAUNCH","appId":...,"requestId":n}
 *     from it, receiver:            {"type":"RECEIVER_STATUS","status":{
 *                                    "applications":[{"appId":...,
 *                                    "sessionId":...,"transportId":...}]}}
 *                                   or {"type":"LAUNCH_ERROR","reason":...}
 *     to the app's transportId, connection: {"type":"CONNECT"}
 *     ... the app's own conversation, with the transportId ...
 *     to "receiver-0", receiver:    {"type":"STOP","sessionId":...,"requestId":n}
 *
 * Every name the receiver gives (a session's, a transport's) goes back into
 * what we say, so one is taken only when it is plain letters, digits and
 * "-_.:" : a receiver cannot make us say what we did not mean. */
#ifndef ZYCAST_CASTCTL_H
#define ZYCAST_CASTCTL_H

#include "castmsg.h"

#define CAST_NS_CONNECTION "urn:x-cast:com.google.cast.tp.connection"
#define CAST_NS_HEARTBEAT  "urn:x-cast:com.google.cast.tp.heartbeat"
#define CAST_NS_RECEIVER   "urn:x-cast:com.google.cast.receiver"
#define CAST_SENDER        "sender-0"
#define CAST_RECEIVER      "receiver-0"
#define CAST_PING_MS       5000

/* Each: the message ready to send in out, or 0 when it does not fit or a
 * name in it is not plain (an app's id is 8 of 0-9 A-F) */
size_t cast_say_connect(uint8_t *out, size_t room, const char *dest);
size_t cast_say_close(uint8_t *out, size_t room, const char *dest);
size_t cast_say_ping(uint8_t *out, size_t room);
size_t cast_say_pong(uint8_t *out, size_t room);
size_t cast_say_launch(uint8_t *out, size_t room, const char *app, int request);
size_t cast_say_status(uint8_t *out, size_t room, int request);
size_t cast_say_stop(uint8_t *out, size_t room, const char *session, int request);

/* The answer to the PINGs heard so far (`asked`), ready to send, or 0 when none
 * is due now. One PONG answers all of them, and none is made while `waiting`
 * bytes of ours are not taken yet: a receiver that says PING faster than it
 * reads would else fill the room there with PONGs, and a share would end for
 * it. `asked` is taken back once the PONG is made. */
size_t cast_pong_due(uint8_t *out, size_t room, bool *asked, size_t waiting);

typedef enum {
	CAST_OTHER,          /* nothing a sender acts on */
	CAST_PING, CAST_PONG,
	CAST_CLOSE,          /* the receiver, or the app, ended the conversation */
	CAST_STATUS,         /* RECEIVER_STATUS: see cast_heard's `app` */
	CAST_LAUNCH_ERROR
} cast_kind;

typedef struct {
	cast_kind kind;
	int       request;                    /* the requestId it answers, or 0 */
	bool      runs;                       /* CAST_STATUS: the app asked about runs */
	char      session[64], transport[64]; /* and these are its names */
} cast_news;

/* What a message that was read says. `app` is the app a CAST_STATUS is
 * searched for (8 of 0-9 A-F). */
void cast_heard(const cast_msg *m, const char *app, cast_news *news);

#endif
