/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MESHSVC_H
#define ZYPEROS_MESHSVC_H

#include <stdbool.h>
#include <stddef.h>

/* The private networks a player may already have, one line each: all the
 * launcher knows that differs between them. The program behind each speaks
 * the same lines (meshnet/proto.rs, tailnet/lines.go), so everything else is one code
 * (src/meshd.c, src/mesh_screen.c). An image without a service's program
 * shows nothing of it. */

typedef struct {
	const char *id;       /* its folder's name on the card, and its word in the image's "has" line */
	const char *name;     /* as its maker writes it, never translated */
	const char *account;  /* whose account it is, a name too */
	const char *maker;    /* who makes it, a name too */
	const char *pic;      /* what stands for it, as a device's system does (meshart_of) */
	const char *end;      /* what its devices' names end in, typed as a host */
	const char *program;
	const char *env;      /* another program in its place, for the checks and a test card */
	/* The program's arguments after its name, up to max with their NULL:
	 * the socket the launcher listens on, the service's folder on the card
	 * and this handheld's name; the strings it makes go into buf */
	void (*args)(const char **argv, int max, const char *sock, const char *dir, const char *name,
	             char *buf, int n);
	/* The file in that folder that says the player is signed in */
	const char *state;
	/* A phone signs in at a page of the service's own, whose link the
	 * program gives, and the player can have a server of their own. Without
	 * it the phone sends a token through a page of ours (res/web/mesh.html). */
	bool by_link;
	/* What a player types: whole, into out, or false; and its strings, its
	 * name, what is none, and one the service refused (%s: whose account) */
	bool (*token)(const char *text, char *out, size_t n);
	int s_token, s_bad, s_refused;
} mesh_service;

extern const mesh_service meshsvc_tailscale, meshsvc_meshnet;

/* Every one, in the order of the page that asks which, a NULL at the end */
extern const mesh_service *const mesh_services[];

#endif
