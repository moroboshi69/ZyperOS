/* SPDX-License-Identifier: GPL-3.0-only */
/* When Private Network's program runs, and what its row says (src/meshrule.h) */
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "i18n.h"
#include "meshrule.h"

/* 100.64.0.0/10, the shared range every such network takes its addresses from */
bool meshrule_shared(uint32_t ip)
{
	return ip >> 22 == (100u << 24 | 64u << 16) >> 22;
}

mesh_run meshrule_run(const mesh_facts *f)
{
	if (!f->engine) return MR_NO_ENGINE;
	if (!f->signed_in) return MR_SIGNED_OUT;
	if (!f->on) return MR_OFF;
	if (f->in_game) return MR_GAME;
	if (!f->network) return MR_NO_NETWORK;
	if (f->range_taken || meshrule_shared(f->lan_ip)) return MR_CLASH;
	if (!f->charging && f->battery >= 0 && f->battery < MESHRULE_MIN_BATTERY) return MR_WAIT_BATTERY;
	if (f->hot) return MR_WAIT_HEAT;
	return MR_RUN;
}

const char *meshrule_run_name(mesh_run r)
{
	switch (r) {
	case MR_NO_ENGINE:    return "no program";
	case MR_SIGNED_OUT:   return "signed out";
	case MR_OFF:          return "off";
	case MR_GAME:         return "a game";
	case MR_NO_NETWORK:   return "no network";
	case MR_CLASH:        return "the Wi-Fi has its addresses";
	case MR_WAIT_BATTERY: return "waiting, battery";
	case MR_WAIT_HEAT:    return "waiting, heat";
	case MR_RUN:          return "running";
	}
	return "?";
}

void meshrule_value(mesh_run r, const mesh_status *s, char *out, size_t n)
{
	const char *t = "";

	switch (r) {
	case MR_NO_ENGINE:    break;
	case MR_SIGNED_OUT:   t = T(S_SYSMENU_SIGN_IN); break;
	case MR_OFF:          t = T(S_MENU_OFF); break;
	case MR_NO_NETWORK:   t = T(S_MENU_NEEDS_WIFI); break;
	case MR_CLASH:        t = T(S_MESH_VALUE_CLASH); break;
	case MR_WAIT_BATTERY: t = T(S_SYNC_VALUE_BATTERY); break;
	case MR_WAIT_HEAT:    t = T(S_SYNC_VALUE_HOT); break;
	case MR_GAME:         t = T(S_WIFI_CONNECTING); break;
	case MR_RUN:
		switch (s->state) {
		case MS_NEED_TOKEN: t = T(S_SYSMENU_SIGN_IN); break;
		case MS_JOINING:    t = T(S_WIFI_CONNECTING); break;
		case MS_UP:         t = T(S_SYNC_CONNECTED); break;
		case MS_KNOWN_ONLY: t = T(S_MESH_VALUE_AGAIN); break;
		case MS_FAILED:     t = T(S_MESH_VALUE_FAILED); break;
		case MS_LINK:       t = T(S_SYSMENU_SIGN_IN); break;
		case MS_ENDED:      t = T(S_MESH_VALUE_AGAIN); break;
		}
		break;
	}
	snprintf(out, n, "%s", t);
}

mesh_mark meshrule_mark(mesh_run r, const mesh_status *s)
{
	switch (r) {
	case MR_NO_ENGINE:
	case MR_SIGNED_OUT:
	case MR_OFF:
	case MR_GAME:
	case MR_NO_NETWORK:   return MM_NONE;
	case MR_WAIT_BATTERY:
	case MR_WAIT_HEAT:    return MM_WAIT;
	case MR_CLASH:        return MM_LOST;
	case MR_RUN:          break;
	}
	return s->state == MS_UP ? MM_UP : s->state == MS_JOINING ? MM_WAIT : MM_LOST;
}

bool meshrule_token(const char *text, char *out, size_t n)
{
	size_t len = 0;

	if (!n) return false;
	out[0] = '\0';
	if (n <= MESH_TOKEN_LEN) return false;
	for (; *text; text++) {
		char c = *text;

		if (strchr(" \t\r\n", c)) continue;
		if (c >= 'A' && c <= 'F') c = (char)(c - 'A' + 'a');
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')) || len == MESH_TOKEN_LEN) {
			memset(out, 0, n);
			return false;
		}
		out[len++] = c;
	}
	if (len != MESH_TOKEN_LEN) {
		memset(out, 0, n);
		return false;
	}
	out[len] = '\0';
	return true;
}

bool meshrule_key(const char *text, char *out, size_t n)
{
	size_t len = 0;

	if (!n) return false;
	for (; *text; text++) {
		const char c = *text;

		if (strchr(" \t\r\n", c)) continue;
		if (len + 1 >= n || !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_'))
			break;
		out[len++] = c;
	}
	if (*text || len < 16) {
		memset(out, 0, n);
		return false;
	}
	out[len] = '\0';
	return true;
}

/* A host's name or address, with its port if it has one */
static bool host(const char *s, size_t n)
{
	const char *port = memchr(s, ':', n);
	size_t name = port ? (size_t)(port - s) : n, i;

	if (!name || !memchr(s, '.', name) || s[0] == '.' || s[name - 1] == '.') return false;
	for (i = 0; i < name; i++)
		if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '.' || s[i] == '-')) return false;
	if (!port) return true;
	if (n - name - 1 < 1 || n - name - 1 > 5) return false;
	for (i = name + 1; i < n; i++) if (s[i] < '0' || s[i] > '9') return false;
	return true;
}

bool meshrule_server(const char *text, char *out, size_t n)
{
	char s[256];
	size_t len, i, at;

	if (!n) return false;
	out[0] = '\0';
	text += strspn(text, " \t\r\n");
	len = strcspn(text, " \t\r\n");
	if (text[len + strspn(text + len, " \t\r\n")] || len >= sizeof s) return false;
	for (i = 0; i < len; i++) s[i] = text[i] >= 'A' && text[i] <= 'Z' ? (char)(text[i] + 32) : text[i];
	while (len && s[len - 1] == '/') len--;
	s[len] = '\0';
	at = !strncmp(s, "https://", 8) ? 8 : !strncmp(s, "http://", 7) ? 7 : 0;
	if (!host(s + at, len - at) || len + 9 > n) return false;
	snprintf(out, n, "%s%s", at ? "" : "https://", s);
	return true;
}

bool meshrule_carries(const mesh_status *s, bool up, const char *host)
{
	if (!up || !host || !*host || (s->state != MS_UP && s->state != MS_KNOWN_ONLY)) return false;
	for (int i = 0; i < s->ndev; i++)
		if (!strcmp(host, s->dev[i].addr)) return true;
	return false;
}

int meshrule_stay(const mesh_status *was, const mesh_status *now, int sel)
{
	const char *addr = sel > 0 && sel <= was->ndev ? was->dev[sel - 1].addr : "";
	int i;

	for (i = 0; *addr && i < now->ndev; i++) if (!strcmp(now->dev[i].addr, addr)) return i + 1;
	return sel > now->ndev ? now->ndev : sel;
}

mesh_turn meshrule_turn(bool signed_in, mesh_run run, const mesh_status *s)
{
	if (!signed_in) return MN_ENDED;
	if (run != MR_RUN) return MN_WAIT;
	switch (s->state) {
	case MS_UP:         return MN_UP;
	case MS_KNOWN_ONLY: return MN_REFUSED;
	case MS_FAILED:     return MN_FAILED;
	default:            return MN_WAIT;
	}
}

bool meshrule_server_said(const mesh_status *was, const mesh_status *now)
{
	return now->server[0] && strcmp(was->server, now->server);
}

/* a, and b's first l letters, but for capitals */
static bool same_name(const char *a, const char *b, size_t l)
{
	return strlen(a) == l && !strncasecmp(a, b, l);
}

mesh_found meshrule_device(const mesh_status *s, bool up, const char *end, const char *name,
                           char *addr, size_t n, bool *online)
{
	const size_t all = strlen(name), e = end ? strlen(end) : 0;
	const mesh_device *is = NULL;
	const char *net = NULL;  /* the network it is said to be of; NULL the player's */
	size_t l = all;

	if (n) *addr = '\0';
	if (!up || (s->state != MS_UP && s->state != MS_KNOWN_ONLY)) return MD_NO_NETWORK;
	if (e && all > e && !strcasecmp(name + all - e, end)) {
		l = all - e;
		if (memchr(name, '.', l)) {
			net = (const char *)memchr(name, '.', l) + 1;
			l = (size_t)(net - 1 - name);
		}
	} else if (strchr(name, '.')) {
		/* Another service's name */
		return MD_UNKNOWN;
	}
	for (int i = 0; l && i < s->ndev; i++) {
		const char *of = s->dev[i].net;

		if (!same_name(s->dev[i].name, name, l)) continue;
		if (net ? strcasecmp(net, of[0] ? of : s->net) != 0 : of[0] != '\0') continue;
		if (is) return MD_TWO;
		is = &s->dev[i];
	}
	if (!is) return MD_UNKNOWN;
	if (online) *online = is->online;
	if (!is->addr[0]) return MD_NO_ADDRESS;
	return snprintf(addr, n, "%s", is->addr) < (int)n ? MD_FOUND : MD_UNKNOWN;
}

void meshrule_end(const mesh_status *s, const char *end, char *out, size_t n)
{
	const size_t l = strlen(s->net), e = strlen(end);
	const bool whole = e && l > e && !strcasecmp(s->net + l - e, end) && l + 1 < n;

	snprintf(out, n, "%s%s", whole ? "." : "", whole ? s->net : end);
}
