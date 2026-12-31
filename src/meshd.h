/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MESHD_H
#define ZYPEROS_MESHD_H

/* Private Network's engine: the program of the service the player signed in
 * to (src/meshsvc.h), run as the launcher's child.
 *
 * The launcher listens on a socket of its own and starts the program, which
 * connects; the player's doings go to it as lines and its status comes back
 * as one (src/meshline.h). Every descriptor here answers at once or not at
 * all, so a pass (meshd_tick) never waits for the program, the network or
 * the card, and there is no thread. The program is stopped (SIGSTOP) for a
 * game and whenever it has to wait (src/meshrule.h), and ends when the
 * player turns the network off or signs out, when the Wi-Fi has the private
 * network's own addresses (stopped, it would keep its route), and with the
 * launcher: its socket closed is its end.
 *
 * Signed in means the service's file is in its folder
 * (.userdata/<handheld>/mesh/<service>/): with none, nothing is started and
 * nothing is written. Nothing here logs a name, an address or a token.
 *
 * The launcher's thread calls all of it; meshd_status, meshd_run,
 * mesh_carries and mesh_network may be asked from any. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "meshline.h"
#include "meshrule.h"
#include "meshsvc.h"

/* At the start: this handheld's name, and whether the image has a part
 * (plat_system_has; NULL: only a program the environment names). Ends a
 * program that an earlier launcher left when it crashed. */
void meshd_init(const char *name, bool (*has)(const char *part));

/* Every pass out of a game. Of the facts, only the ones from outside are
 * read: network, charging, hot, battery, lan_ip (meshd_lan_ip), range_taken
 * (meshd_range_taken) and starting. True when what the row or the page say
 * changed. */
bool meshd_tick(const mesh_facts *f, unsigned now_ms);
/* This handheld's own address on the way out to the internet, 0 for none */
uint32_t meshd_lan_ip(void);
/* A network here, the Wi-Fi's or a phone's on the cable, whichever of them
 * leads to the internet, has the private network's own range */
bool meshd_range_taken(void);

/* The services this image has, up to max */
int meshd_services(const mesh_service **out, int max);
/* The one signed in to, or that has just signed this handheld out
 * (meshd_status says why); NULL for none */
const mesh_service *meshd_service(void);

bool meshd_signed_in(void);
bool meshd_on(void);
mesh_run meshd_run(void);
void meshd_status(mesh_status *out);
/* This handheld's own address on the network, which its devices reach from
 * anywhere; false, and empty, while it is not up */
bool meshd_address(char *out, size_t n);
void meshd_value(char *out, size_t n);
mesh_mark meshd_mark(void);
/* The program's pid while there is one, 0 for none */
long meshd_pid(void);

/* Sign in to a service with a token its own `token` made whole, or by a link
 * for a phone (NULL): the status has it in a moment. `server` is the player's
 * own, one meshrule_server made whole, or "". */
void meshd_sign_in(const mesh_service *svc, const char *token, const char *server);
/* Stop a sign-in: what was on the card before it stays, and with nothing
 * there this is a sign-out */
void meshd_cancel(void);
/* Off and on again, still signed in */
void meshd_set_on(bool on);
/* Something the player opened wants the network now: its program does not wait
 * for the launcher's start to be over (mesh_facts.starting). A sign-in, the
 * network's own page and its switch say so by themselves. From any thread. */
void meshd_need(void);
/* The device list, asked for now; and that with a new start, if it ended by
 * itself */
void meshd_refresh(void);
void meshd_retry(void);
/* Signed out here at once, and on the card before this returns; the program
 * tells the service and goes. Cut in the middle, by a crash or with the power,
 * the next start takes the rest off the card, and nobody tells the service. */
void meshd_sign_out(void);

void meshd_game_begin(void);
void meshd_game_end(void);
/* The launcher ends: at most a second */
void meshd_quit(void);

/* What is sent to host, an address, goes over the private network now
 * (meshrule_carries) */
bool mesh_carries(const char *host);
/* The device that a typed name is (meshrule_device) */
mesh_found mesh_device_named(const char *name, char *addr, size_t n, bool *online);
/* What the devices' names end in on the network signed in to; "" for none */
void mesh_name_end(char *out, size_t n);
/* Which network carries it: every one of them gives out the same addresses, so
 * an address alone can be another device after a sign-in elsewhere. A random
 * word of 32 letters and digits, made when a sign-in is up and new for each,
 * into the same service too; the same after a restart; and gone from the card
 * with the sign-out. False, and empty, whenever nothing is carried. */
#define MESH_WORD 33
bool mesh_network(char *out, size_t n);
/* A connection to File Transfer closes (httpd_on_close): how fast it was goes
 * into the log while the network is up (meshspeed.h) */
void meshd_note_closed(int fd, const char *peer, unsigned open_ms);

/* A shot's or a check's made-up network, nothing run and nothing asked */
void meshd_shot(const mesh_service *svc, mesh_run run, const mesh_status *st);

/* What a log pack must never say: every name, account, address and link in s, up to max.
 * They point into s. */
#define MESH_PRIVATE (5 + 2 * MESH_DEVICES)
int meshd_private(const mesh_status *s, const char **out, int max);

#endif
