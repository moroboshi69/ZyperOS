/* SPDX-License-Identifier: GPL-3.0-only */
/* See castctl.h. */
#include <stdio.h>
#include <string.h>

#include "../rajson.h"
#include "castctl.h"

static bool plain(const char *s, size_t most)
{
	const size_t n = strlen(s);

	if (!n || n > most) return false;
	for (; *s; s++)
		if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-' || *s == '_' || *s == '.' || *s == ':'))
			return false;
	return true;
}

static bool app_ok(const char *s)
{
	if (strlen(s) != 8) return false;
	for (; *s; s++)
		if (!((*s >= '0' && *s <= '9') || (*s >= 'A' && *s <= 'F'))) return false;
	return true;
}

size_t cast_say_connect(uint8_t *out, size_t room, const char *dest)
{
	return plain(dest, 63) ? cast_write(out, room, CAST_SENDER, dest, CAST_NS_CONNECTION, "{\"type\":\"CONNECT\"}") : 0;
}

size_t cast_say_close(uint8_t *out, size_t room, const char *dest)
{
	return plain(dest, 63) ? cast_write(out, room, CAST_SENDER, dest, CAST_NS_CONNECTION, "{\"type\":\"CLOSE\"}") : 0;
}

size_t cast_say_ping(uint8_t *out, size_t room)
{
	return cast_write(out, room, CAST_SENDER, CAST_RECEIVER, CAST_NS_HEARTBEAT, "{\"type\":\"PING\"}");
}

size_t cast_say_pong(uint8_t *out, size_t room)
{
	return cast_write(out, room, CAST_SENDER, CAST_RECEIVER, CAST_NS_HEARTBEAT, "{\"type\":\"PONG\"}");
}

size_t cast_pong_due(uint8_t *out, size_t room, bool *asked, size_t waiting)
{
	size_t n;

	if (!*asked || waiting) return 0;
	n = cast_say_pong(out, room);
	if (n) *asked = false;
	return n;
}

size_t cast_say_launch(uint8_t *out, size_t room, const char *app, int request)
{
	char j[96];

	if (!app_ok(app) || request < 1) return 0;
	snprintf(j, sizeof j, "{\"type\":\"LAUNCH\",\"appId\":\"%s\",\"requestId\":%d}", app, request);
	return cast_write(out, room, CAST_SENDER, CAST_RECEIVER, CAST_NS_RECEIVER, j);
}

size_t cast_say_status(uint8_t *out, size_t room, int request)
{
	char j[64];

	if (request < 1) return 0;
	snprintf(j, sizeof j, "{\"type\":\"GET_STATUS\",\"requestId\":%d}", request);
	return cast_write(out, room, CAST_SENDER, CAST_RECEIVER, CAST_NS_RECEIVER, j);
}

size_t cast_say_stop(uint8_t *out, size_t room, const char *session, int request)
{
	char j[160];

	if (!plain(session, 63) || request < 1) return 0;
	snprintf(j, sizeof j, "{\"type\":\"STOP\",\"sessionId\":\"%s\",\"requestId\":%d}", session, request);
	return cast_write(out, room, CAST_SENDER, CAST_RECEIVER, CAST_NS_RECEIVER, j);
}

void cast_heard(const cast_msg *m, const char *app, cast_news *news)
{
	jsv root, v, apps, it = { 0 }, one;
	char type[32], id[16];

	memset(news, 0, sizeof *news);
	if (m->binary || !m->len) return;
	root = js_root((const char *)m->data, m->len);
	if (!js_member(root, "type", &v) || !js_str(v, type, sizeof type)) return;
	if (js_member(root, "requestId", &v)) {
		const long r = js_int(v);

		news->request = r > 0 && r < 0x7fffffff ? (int)r : 0;
	}
	if (!strcmp(m->ns, CAST_NS_HEARTBEAT)) {
		news->kind = !strcmp(type, "PING") ? CAST_PING : !strcmp(type, "PONG") ? CAST_PONG : CAST_OTHER;
	} else if (!strcmp(m->ns, CAST_NS_CONNECTION)) {
		news->kind = !strcmp(type, "CLOSE") ? CAST_CLOSE : CAST_OTHER;
	} else if (!strcmp(m->ns, CAST_NS_RECEIVER)) {
		if (!strcmp(type, "LAUNCH_ERROR")) { news->kind = CAST_LAUNCH_ERROR; return; }
		if (strcmp(type, "RECEIVER_STATUS")) return;
		news->kind = CAST_STATUS;
		if (!app_ok(app) || !js_member(root, "status", &v) || !js_member(v, "applications", &apps)) return;
		while (js_next(apps, &it, &one)) {
			char session[80], transport[80];

			if (!js_member(one, "appId", &v) || !js_str(v, id, sizeof id) || strcmp(id, app)) continue;
			if (!js_member(one, "sessionId", &v) || !js_str(v, session, sizeof session) || !plain(session, 63)) continue;
			if (!js_member(one, "transportId", &v) || !js_str(v, transport, sizeof transport) || !plain(transport, 63)) continue;
			news->runs = true;
			snprintf(news->session, sizeof news->session, "%s", session);
			snprintf(news->transport, sizeof news->transport, "%s", transport);
			return;
		}
	}
}
