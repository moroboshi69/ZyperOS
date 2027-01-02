/* SPDX-License-Identifier: GPL-3.0-only */
/* The handhelds that a guest can join. See near.h. */
#include "near.h"

#include <stdio.h>
#include <string.h>

static bool plain(const char *name)
{
	const size_t n = strlen(name);

	for (size_t i = 0; i < n; i++)
		if (name[i] < 0x20 || name[i] > 0x7e) return false;
	return n && n < sizeof ((zn_host *)0)->name;
}

bool zn_own_name(const mp_profile *system, const char *name, zn_own *out)
{
	*out = (zn_own){0};
	if (!system || !name || !plain(name)) return false;
	const int n = snprintf(out->ssid, sizeof out->ssid, ZN_OWN_PREFIX "%s-%s", system->tag, name);
	return n > 0 && (size_t)n < sizeof out->ssid;
}

const mp_profile *zn_own_read(const char *ssid, char *name, size_t n)
{
	const size_t pre = sizeof ZN_OWN_PREFIX - 1;
	char tag[8];

	if (strncmp(ssid, ZN_OWN_PREFIX, pre)) return NULL;
	const char *t = ssid + pre, *dash = strchr(t, '-');
	if (!dash || (size_t)(dash - t) >= sizeof tag || !plain(dash + 1) || strlen(dash + 1) >= n) return NULL;
	snprintf(tag, sizeof tag, "%.*s", (int)(dash - t), t);
	const mp_profile *p = mp_system(tag);
	if (p) snprintf(name, n, "%s", dash + 1);
	return p;
}

bool zn_near_same(const zn_host *a, const zn_host *b)
{
	if (a->id || b->id) return a->id == b->id;
	if (*a->own.bssid || *b->own.bssid) return !strcmp(a->own.bssid, b->own.bssid) && !strcmp(a->own.ssid, b->own.ssid);
	return !strcmp(a->own.ssid, b->own.ssid);
}

/* `now`: every one of its kind that is there */
static void follow(zn_near *n, const zn_host *now, unsigned count, bool own)
{
	bool listed[ZN_NEAR_MAX] = {0};
	unsigned kept = 0, cursor = n->selected;

	for (unsigned i = 0; i < n->count; i++) {
		bool there = (n->host[i].id == 0) != own;    /* the other kind: not this look's */
		for (unsigned k = 0; !there && k < count; k++)
			if (zn_near_same(&n->host[i], &now[k])) there = listed[k] = true;
		if (!there) {
			if (i < n->selected) cursor--;
			continue;
		}
		n->host[kept++] = n->host[i];
	}
	for (unsigned k = 0; k < count && kept < ZN_NEAR_MAX; k++)
		if (!listed[k]) n->host[kept++] = now[k];
	n->count = kept;
	n->selected = cursor < kept ? cursor : kept ? kept - 1 : 0;
}

void zn_near_rooms(zn_near *n, const mp_session *s)
{
	zn_host now[sizeof s->rooms / sizeof *s->rooms];
	const unsigned count = s->stage == MP_ROOMS ? s->count : 0;

	for (unsigned i = 0; i < count; i++) {
		now[i] = (zn_host){ .profile = s->rooms[i].profile, .id = s->rooms[i].id };
		snprintf(now[i].name, sizeof now[i].name, "%s", s->rooms[i].name);
		snprintf(now[i].title, sizeof now[i].title, "%s", s->rooms[i].title);
	}
	follow(n, now, count, false);
}

void zn_near_heard(zn_near *n, const zn_own *heard, int count)
{
	zn_host now[ZN_NEAR_MAX];
	unsigned k = 0;

	for (int i = 0; i < count && k < ZN_NEAR_MAX; i++) {
		zn_host h = { .own = heard[i] };
		bool twice = false;
		if (!(h.profile = zn_own_read(heard[i].ssid, h.name, sizeof h.name))) continue;
		for (unsigned j = 0; j < k; j++) twice |= zn_near_same(&now[j], &h);
		if (!twice) now[k++] = h;
	}
	follow(n, now, k, true);
}
