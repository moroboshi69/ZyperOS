/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MULTIPLAYER_H
#define ZYPEROS_MULTIPLAYER_H

#include "zypernet/profiles.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The launcher's end of one ZyperNet session. The broker owns the network
 * sockets and game bytes. Only the launcher answers its two questions. */
typedef enum {
	MP_WAIT, MP_ROOMS, MP_PAIR, MP_CHECK, MP_SEND, MP_TAKE, MP_TRANSFER, MP_LOBBY, MP_START, MP_READY, MP_ERROR
} mp_stage;
typedef enum { MP_FAILED, MP_NETWORK, MP_CONTENT, MP_DECLINED, MP_INCOMPATIBLE } mp_error;
typedef struct {
	const char *relay, *invite; /* invite goes through the launcher socket only */
	bool nearby;
} mp_route;
typedef struct {
	long pid;
	int fd;
	bool host, nearby, internet, picked;
	unsigned count, selected;
	struct { const mp_profile *profile; char number[5]; uint8_t id; } rooms[4];
	mp_stage stage;
	mp_error error;
	const mp_profile *profile;
	char dir[96], code[10], title[256], input[512];
	unsigned bytes;
	size_t used;
} mp_session;

const mp_profile *mp_system(const char *tag);
bool mp_supported(const char *tag, const char *file);
typedef bool (*mp_library)(void *ctx, int fd);
bool mp_begin_indexed(mp_session *s, const char *root, bool host, const char *tag, const char *rom,
                      const char *self, const char *peer, mp_library write_index, void *ctx, const mp_route *route);
bool mp_begin(mp_session *s, const char *root, bool host, const char *tag, const char *rom,
              const char *self, const char *peer);
void mp_poll(mp_session *s);
bool mp_accept(mp_session *s);
bool mp_pick(mp_session *s);
void mp_end(mp_session *s);

/* No resume path, library save or persistent options in a match. */
typedef struct {
	char executable[1024], core[1024], game[128], socket[128];
	char *argv[11];
} mp_launch;
bool mp_command(const mp_session *s, const char *root, mp_launch *run);

#endif
