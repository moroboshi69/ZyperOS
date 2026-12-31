/* SPDX-License-Identifier: GPL-3.0-only */
/* See immichvid.h. All but immvid_open is on the video's own thread. */
#include "immichvid.h"
#include "farvid.h"
#include "immich.h"
#include "immichd.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	char            id[IMM_ID_MAX];
	immichd_account a;
	unsigned        known;       /* the network an Immich was found there on (immichd_way_no) */
	char            url[IMM_URL_MAX + 128], head[IMM_KEY_MAX + 16], addr[INET_ADDRSTRLEN];
} imm_video;

static bool halted(void *ctx)
{
	(void)ctx;
	return immichd_halted();
}

/* A request on its way ends with its network too, as src/immichpics.c's */
static bool cut(void *ctx)
{
	return halted(ctx) || !farvid_wanted() || !immichd_network();
}

/* ...and one that carries the key as another network comes in its place: the
 * next is asked where it is first */
static bool moved(void *ctx)
{
	return cut(ctx) || ((const imm_video *)ctx)->known != immichd_way_no();
}

/* The key goes to no address where an Immich has not said so, and that is
 * asked again on each network: the same address on another can be another's */
static bool where(void *ctx, net_req *q)
{
	imm_video *v = ctx;
	const unsigned way = immichd_way_no();

	if (!immichd_network() || !immichd_account_now(&v->a)) return false;
	if (v->known != way) {
		if (!immichd_there(&v->a, cut, NULL)) return false;
		v->known = way;
	}
	snprintf(v->url, sizeof v->url, "%s/api/assets/%s/video/playback", v->a.url, v->id);
	snprintf(v->head, sizeof v->head, "x-api-key: %s", v->a.key);
	q->url = v->url;
	q->header[0] = v->head;
	q->iface = imm_iface(v->a.url);
	q->addr = immichd_addr(v->a.url, v->addr, sizeof v->addr) ? v->addr : NULL;
	return true;
}

/* What stands before the server can say no as well, and knows nothing of the
 * key: then it is as good as no answer */
static bool no(void *ctx, int http)
{
	imm_video *v = ctx;

	return (http == 401 || http == 403) && immichd_key_look(&v->a, cut, NULL) == IMMICHD_KEY_UNKNOWN;
}

static void done(void *ctx)
{
	immichd_wipe(ctx, sizeof(imm_video));
	free(ctx);
}

bool immvid_open(const char *id, char *path, size_t n)
{
	imm_video *v;

	if (!imm_uuid(id) || !(v = calloc(1, sizeof *v))) return false;
	snprintf(v->id, sizeof v->id, "%s", id);
	if (farvid_open(&(farvid_from){ .where = where, .no = no, .cut = moved, .stop = halted, .done = done, .ctx = v }, path, n)) return true;
	free(v);
	return false;
}
