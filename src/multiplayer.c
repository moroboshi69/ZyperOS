/* SPDX-License-Identifier: GPL-3.0-only */
#include "multiplayer.h"
#include "spawn.h"
#include "design.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

const mp_profile *mp_system(const char *tag)
{
	for (size_t i = 1; tag && i < ZN_PROFILE_COUNT; i++)
		if (!strcmp(tag, zn_profiles[i].tag)) return &zn_profiles[i];
	return NULL;
}

bool mp_supported(const char *tag, const char *file)
{
	const mp_profile *p = mp_system(tag);
	const char *ext = file ? strrchr(file, '.') : NULL;
	if (!p || !ext) return false;
	return !strcasecmp(ext, ".zip") || zn_extension(p, ext);
}

static void fail(mp_session *s, mp_error err)
{
	s->stage = MP_ERROR;
	s->error = err;
}

static bool path(char *out, size_t n, const char *root, const char *name)
{
	int k = snprintf(out, n, "%s/%s", root, name);
	return k > 0 && (size_t)k < n;
}

static bool core_path(char *out, size_t n, const char *root, const mp_profile *p)
{
	int k = snprintf(out, n, "%s/cores/%s", root, p->library);
	return k > 0 && (size_t)k < n;
}

static bool tell(mp_session *s, const char *data, size_t n)
{
	if (send(s->fd, data, n,
#ifdef MSG_NOSIGNAL
	         MSG_NOSIGNAL
#else
	         0
#endif
	    ) == (ssize_t)n) return true;
	fail(s, MP_NETWORK);
	return false;
}

bool mp_begin_indexed(mp_session *s, const char *root, bool host, const char *tag, const char *rom,
                      const char *self, const char *peer, mp_library write_index, void *ctx, const mp_route *route)
{
	int pair[2], n = 0;
	char exe[1024], core[1024], cores[1024], library[128], *args[22];
	struct rlimit lim;
#ifdef __linux__
	pid_t parent = getpid();
#endif
	*s = (mp_session){ .fd = -1, .stage = MP_ERROR, .host = host, .profile = mp_system(tag) };
	s->nearby = route && route->nearby;
	s->internet = route && route->relay;
	s->phone = route && route->web;
	if (s->phone && (!host || s->nearby || s->internet || (peer && *peer) ||
	    !s->profile || s->profile->transport != MP_RADIO)) return false;
	if (s->internet && (s->nearby || (!host && (!route->invite || strlen(route->invite) != 8 ||
	    strspn(route->invite, "0123456789") != 8)))) return false;
	if (!self || !*self || (host && !rom) || (rom && !mp_supported(tag, rom)) ||
	    !path(exe, sizeof exe, root, "zypernet") || !path(cores, sizeof cores, root, "cores") ||
	    (host && !core_path(core, sizeof core, root, s->profile))) return false;
	strcpy(s->dir, "/tmp/zypernet.XXXXXX");
	if (!mkdtemp(s->dir)) { s->dir[0] = 0; return false; }
	args[n++] = exe;
	args[n++] = s->phone ? "--phone" : host ? "--host" : "--join";
	args[n++] = "--bind"; args[n++] = (char *)self;
	if (peer && *peer) { args[n++] = "--peer"; args[n++] = (char *)peer; }
	if (s->nearby) { args[n++] = "--nearby"; args[n++] = "1"; }
	if (host && (s->nearby || s->phone) && route->label && *route->label) {
		args[n++] = "--label"; args[n++] = (char *)route->label;
	}
	if (s->internet) { args[n++] = "--relay"; args[n++] = (char *)route->relay; }
	args[n++] = "--dir"; args[n++] = s->dir;
	if (s->phone) {
		if (strlen(self) >= sizeof s->ip) return false;
		strcpy(s->ip, self);
		args[n++] = "--web"; args[n++] = (char *)route->web;
		args[n++] = "--lang"; args[n++] = (char *)(route->lang ? route->lang : "en");
		if (route->hotspot) { args[n++] = "--hotspot"; args[n++] = "1"; }
	} else {
		args[n++] = host ? "--core" : "--cores"; args[n++] = host ? core : cores;
		if (rom) { args[n++] = "--system"; args[n++] = (char *)tag; }
	}
	if (rom) { args[n++] = "--rom"; args[n++] = (char *)rom; }
	if (!host && !rom && write_index) {
		if (!path(library, sizeof library, s->dir, "library")) return false;
		int file = open(library, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
		if (file < 0) return false;
		bool ok = write_index(ctx, file);
		if (close(file) || !ok) return false;
		args[n++] = "--library"; args[n++] = library;
	}
	args[n] = NULL;

	if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair)) return false;
	if (fcntl(pair[0], F_SETFD, FD_CLOEXEC) || fcntl(pair[0], F_SETFL, O_NONBLOCK)) goto err;
#ifdef SO_NOSIGPIPE
	int one = 1;
	if (setsockopt(pair[0], SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one)) goto err;
#endif
	const int maxfd = !getrlimit(RLIMIT_NOFILE, &lim) && lim.rlim_cur < 65536 ? (int)lim.rlim_cur : 65536;
	s->pid = fork();
	if (s->pid < 0) goto err;
	if (!s->pid) {
#ifdef __linux__
		if (prctl(PR_SET_PDEATHSIG, SIGTERM) || getppid() != parent) _exit(126);
#endif
		close(pair[0]);
		if (dup2(pair[1], STDIN_FILENO) < 0 || dup2(pair[1], STDOUT_FILENO) < 0) _exit(126);
		for (int i = 3; i < maxfd; i++) close(i);
		spawn_unblock();
		execv(exe, args);
		_exit(127);
	}
	close(pair[1]);
	s->fd = pair[0];
	s->stage = MP_WAIT;
	if (s->internet && !host) {
		char line[10];
		snprintf(line, sizeof line, "%.8s\n", route->invite);
		return tell(s, line, 9);
	}
	return true;
err:
	close(pair[0]);
	close(pair[1]);
	return false;
}

bool mp_begin(mp_session *s, const char *root, bool host, const char *tag, const char *rom,
              const char *self, const char *peer)
{
	return mp_begin_indexed(s, root, host, tag, rom, self, peer, NULL, NULL, NULL);
}

const char *mp_code(const mp_session *s)
{
	return s->secure[0] && (s->asked || (s->there && s->way == MP_NETWORK_WAY)) ? s->secure : s->url;
}

void mp_address(const mp_session *s, const char *name, char *out, size_t n)
{
	const char *host = name && *name ? name : s->ip;
	if (s->port == 80) snprintf(out, n, "http://%s", host);
	else snprintf(out, n, "http://%s:%u", host, s->port);
}

static int digit(char c) { return c <= '9' ? c - '0' : c - 'a' + 10; }

static bool unhex(const char *hex, uint8_t *out, size_t n)
{
	if (strspn(hex, "0123456789abcdef") < 2 * n) return false;
	for (size_t i = 0; i < n; i++) out[i] = (uint8_t)(digit(hex[2 * i]) << 4 | digit(hex[2 * i + 1]));
	return true;
}

/* The code for the page on zyperos.com. After the # a browser sends nothing
 * to any server. site/play/start.js reads it, 59 bytes as base64url: the
 * version, the system's wire ID, the way, our address, the web port, the
 * data channel's port, the key and our certificate's SHA-256. A change of
 * any of them, or of what the two say to each other, is a new version, and
 * the site has to know it first. */
static void secure_url(mp_session *s, const char *key)
{
	static const char set[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
	uint8_t b[59] = { MP_PAGE_VERSION, (uint8_t)(s->profile - zn_profiles), (uint8_t)s->way };
	_Static_assert(sizeof MP_PAGE + (sizeof b * 8 + 5) / 6 <= sizeof s->secure, "the code fits");
	if (!s->direct || inet_pton(AF_INET, s->ip, b + 3) != 1 || !unhex(key, b + 11, 16)) return;
	b[7] = (uint8_t)(s->port >> 8);
	b[8] = (uint8_t)s->port;
	b[9] = (uint8_t)(s->direct >> 8);
	b[10] = (uint8_t)s->direct;
	memcpy(b + 27, s->print, 32);
	char *p = s->secure + snprintf(s->secure, sizeof s->secure, MP_PAGE);
	unsigned held = 0, bits = 0;
	for (size_t i = 0; i < sizeof b; i++) {
		held = held << 8 | b[i];
		for (bits += 8; bits >= 6; bits -= 6) *p++ = set[held >> (bits - 6) & 63];
	}
	if (bits) *p++ = set[held << (6 - bits) & 63];
	*p = 0;
}

/* Treat the helper as a finite state machine. No line from a peer can
 * select a file path, start a command or stand in for a player's consent. */
static void line(mp_session *s, const char *msg)
{
	if (!strncmp(msg, "ERROR ", 6)) {
		const char *why = msg + 6;
		fail(s, !strcmp(why, "declined") ? MP_DECLINED :
		        !strcmp(why, "core") || !strcmp(why, "incompatible") ? MP_INCOMPATIBLE :
		        !strcmp(why, "rom") || !strcmp(why, "storage") ? MP_CONTENT : MP_NETWORK);
	} else if (s->stage == MP_WAIT && !strcmp(msg, "WAIT")) {
		return;
	} else if (s->phone && s->stage == MP_WAIT && !s->port && !strncmp(msg, "PORT ", 5)) {
		char *end;
		unsigned long port = strtoul(msg + 5, &end, 10);
		if (!port || port > 65535 || *end) { fail(s, MP_FAILED); return; }
		s->port = (unsigned)port;
	} else if (s->phone && s->port && s->stage == MP_WAIT && !s->direct && !strncmp(msg, "DIRECT ", 7)) {
		char *end;
		unsigned long port = strtoul(msg + 7, &end, 10);
		if (!port || port > 65535 || *end != ' ' || strlen(end + 1) != 64 || !unhex(end + 1, s->print, 32)) {
			fail(s, MP_FAILED);
			return;
		}
		s->direct = (unsigned)port;
	} else if (s->phone && s->port && s->stage == MP_WAIT && !strncmp(msg, "WEB ", 4) &&
	           strlen(msg + 4) == 41 && strspn(msg + 4, "0123456789abcdef") == 32 &&
	           msg[36] == ' ' && strspn(msg + 37, "0123456789") == 8) {
		char addr[32];
		mp_address(s, NULL, addr, sizeof addr);
		snprintf(s->url, sizeof s->url, "%s/ds/#%.32s", addr, msg + 4);
		memcpy(s->pin, msg + 37, 9);
		secure_url(s, msg + 4);
		s->stage = MP_SCAN;
	} else if (s->phone && s->stage == MP_SCAN && s->secure[0] && !strcmp(msg, "SECURE")) {
		s->asked = true;
	} else if (s->phone && s->port && s->stage > MP_WAIT && !strncmp(msg, "KEPT ", 5)) {
		/* Only while we wait for a guest. A phone that comes after one is
		 * nobody's, and it never ends or disturbs that one's session. */
		struct in_addr a;
		if (inet_pton(AF_INET, msg + 5, &a) != 1) { fail(s, MP_FAILED); return; }
		if (s->stage == MP_SCAN) snprintf(s->again, sizeof s->again, "%s", msg + 5);
	} else if (s->phone && s->stage == MP_SCAN && !strcmp(msg, "PINOFF")) {
		memset(s->pin, 0, sizeof s->pin);
	} else if (s->phone && s->stage == MP_SCAN && !strcmp(msg, "JOINED")) {
		memset(s->pin, 0, sizeof s->pin);
		memset(s->url, 0, sizeof s->url);
		memset(s->secure, 0, sizeof s->secure);
		memset(s->again, 0, sizeof s->again);
		s->stage = MP_CHECK;
	} else if (s->stage == MP_WAIT && s->host && s->internet && !strncmp(msg, "ROOM ", 5) &&
	           strlen(msg + 5) == 8 && strspn(msg + 5, "0123456789") == 8) {
		snprintf(s->code, sizeof s->code, "%.4s %.4s", msg + 5, msg + 9);
	} else if (s->stage == MP_WAIT && s->host && s->nearby && !strncmp(msg, "NEAR ", 5) &&
	           strlen(msg + 5) == 4 && strspn(msg + 5, "0123456789") == 4) {
		memcpy(s->code, msg + 5, 5);
	} else if (!s->host && s->nearby && (s->stage == MP_WAIT || s->stage == MP_ROOMS) &&
	           (!strncmp(msg, "FOUND ", 6) || !strncmp(msg, "GONE ", 5))) {
		if (s->picked) return; /* already in flight at selection */
		bool found = *msg == 'F';
		const char *id = msg + (found ? 6 : 5);
		if (strspn(id, "0123456789") != 3) { fail(s, MP_FAILED); return; }
		unsigned token = (unsigned)atoi(id);
		if (!token || token > 255) { fail(s, MP_FAILED); return; }
		if (found) {
			if (id[3] != ' ' || strspn(id + 4, "0123456789") != 4 || id[8] != ' ') { fail(s, MP_FAILED); return; }
			/* Only the text after the tab is a title. The rest of the
			 * room identity is independent of its display label. */
			const char *label = strchr(id + 9, '\t');
			char tag[8];
			if (!label || (size_t)(label - (id + 9)) >= sizeof tag) { fail(s, MP_FAILED); return; }
			size_t n = (size_t)(label - (id + 9));
			memcpy(tag, id + 9, n);
			tag[n] = 0;
			const mp_profile *p = mp_system(tag);
			label++;
			if (!p || s->count >= 4 || !*label || strlen(label) >= sizeof s->rooms[0].title ||
			    strpbrk(label, "\t\r/\\")) { fail(s, MP_FAILED); return; }
			for (unsigned i = 0; i < s->count; i++)
				if (s->rooms[i].id == token) { fail(s, MP_FAILED); return; }
			strcpy(s->rooms[s->count].title, label);
			s->rooms[s->count].profile = p;
			s->rooms[s->count].id = (uint8_t)token;
			memcpy(s->rooms[s->count++].number, id + 4, 4);
			s->stage = MP_ROOMS;
		} else {
			unsigned i = 0;
			while (i < s->count && s->rooms[i].id != token) i++;
			if (id[3] || i == s->count) { fail(s, MP_FAILED); return; }
			s->count--;
			memmove(&s->rooms[i], &s->rooms[i + 1], (s->count - i) * sizeof *s->rooms);
			if (s->selected && (i < s->selected || s->selected >= s->count)) s->selected--;
			if (!s->count) s->stage = MP_WAIT;
		}
	} else if (!s->phone && s->stage == MP_WAIT && !strncmp(msg, "PAIR ", 5) &&
	           strlen(msg + 5) == 8 && strspn(msg + 5, "0123456789") == 8) {
		snprintf(s->code, sizeof s->code, "%.4s %.4s", msg + 5, msg + 9);
		s->stage = MP_PAIR;
	} else if (!s->phone && (s->stage == MP_LOBBY || s->stage == MP_START) && !strcmp(msg, "SKIP")) {
		s->skip = true;
	} else if (!s->host && s->stage == MP_CHECK && !strncmp(msg, "TITLE ", 6) && msg[6]) {
		snprintf(s->title, sizeof s->title, "%.*s", (int)sizeof s->title - 1, msg + 6);
	} else if (s->stage == MP_CHECK && !strncmp(msg, s->host ? "SEND " : "TAKE ", 5)) {
		char *end;
		unsigned long bytes = strtoul(msg + 5, &end, 10);
		if (!bytes || bytes > 512u * 1024u * 1024u || *end) { fail(s, MP_CONTENT); return; }
		s->bytes = (unsigned)bytes;
		s->stage = s->host ? MP_SEND : MP_TAKE;
	} else if ((s->stage == MP_CHECK || s->stage == MP_TRANSFER || s->stage == MP_START) &&
	           (!strncmp(msg, "READY ", 6) || !strncmp(msg, "LOBBY ", 6))) {
		const mp_profile *p = mp_system(msg + 6);
		bool lobby = *msg == 'L';
		if (!p || ((s->host || s->stage == MP_START) && s->profile != p) ||
		    (lobby && (s->stage == MP_START || p->transport != MP_RADIO)) ||
		    (!lobby && ((p->transport == MP_RADIO) != (s->stage == MP_START)))) {
			fail(s, MP_INCOMPATIBLE);
			return;
		}
		s->profile = p;
		s->stage = lobby ? MP_LOBBY : MP_READY;
	} else fail(s, MP_FAILED);
}

void mp_poll(mp_session *s)
{
	/* READY can span the solo game's save. An EOF or ERROR during
	 * that handoff still invalidates the launch. The fd is nonblocking. */
	if (s->fd < 0 || s->stage == MP_ERROR) return;
	char buf[512];
	ssize_t n = read(s->fd, buf, sizeof buf);
	if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;
	if (n <= 0) { fail(s, MP_NETWORK); return; }
	for (ssize_t i = 0; i < n; i++) {
		if (!buf[i] || s->used + 1 >= sizeof s->input) { fail(s, MP_FAILED); return; }
		if (buf[i] == '\n') {
			s->input[s->used] = 0;
			line(s, s->input);
			if (s->phone) memset(s->input, 0, sizeof s->input);
			s->used = 0;
			if (s->stage == MP_ERROR) return;
		} else s->input[s->used++] = buf[i];
	}
}

bool mp_pick(mp_session *s)
{
	if (s->stage != MP_ROOMS || s->selected >= s->count) return false;
	char pick = (char)s->rooms[s->selected].id;
	if (!tell(s, &pick, 1)) return false;
	s->picked = true;
	s->stage = MP_WAIT;
	return true;
}

bool mp_accept(mp_session *s)
{
	if (s->stage != MP_PAIR && s->stage != MP_SEND && s->stage != MP_TAKE && s->stage != MP_LOBBY) return false;
	if (!tell(s, "YES\n", 4)) return false;
	s->stage = s->stage == MP_PAIR ? MP_CHECK : s->stage == MP_LOBBY ? MP_START : MP_TRANSFER;
	return true;
}

uint32_t mp_elapsed(const mp_session *s, uint32_t now)
{
	uint32_t ms = s->counting ? now - s->since : 0;
	return ms > DS_MS_HOLD_DEMO ? DS_MS_HOLD_DEMO : ms;
}

bool mp_countdown(mp_session *s, uint32_t now, bool visible, bool press)
{
	if (s->stage != MP_LOBBY || !visible) return false;
	if (!s->counting) { s->since = now; s->counting = true; }
	if (!press && !s->skip && mp_elapsed(s, now) < DS_MS_HOLD_DEMO) return false;
	return mp_accept(s);
}

bool mp_command(const mp_session *s, const char *root, mp_launch *run)
{
	if (s->stage != MP_READY || !s->profile) return false;
	int n = snprintf(run->game, sizeof run->game, "%s/%s", s->dir, s->profile->game);
	if (n < 1 || (size_t)n >= sizeof run->game ||
	    !path(run->executable, sizeof run->executable, root, "diatom") ||
	    !core_path(run->core, sizeof run->core, root, s->profile) ||
	    !path(run->socket, sizeof run->socket, s->dir, "play.sock")) return false;
	if (s->profile->transport == MP_RADIO) { run->argv[0] = NULL; return true; }
	char *args[] = { run->executable, "--core", run->core, "--rom", run->game,
	                 "--zypernet", s->host ? "host" : "join", (char *)s->profile->system,
	                 "delay", run->socket, NULL };
	memcpy(run->argv, args, sizeof args);
	return true;
}

void mp_end(mp_session *s)
{
	/* Give a waiting browser the reason for leaving. The broker emits
	 * its final status after sending the close frame. Never wait on
	 * a browser round trip or on a game which has already started. */
	if (s->phone && s->fd >= 0 && (s->stage == MP_SEND || s->stage == MP_LOBBY) &&
	    tell(s, "NO\n", 3) && s->pid > 0) {
		struct pollfd p = { s->fd, POLLIN, 0 };
		(void)poll(&p, 1, 60);
	}
	memset(s->pin, 0, sizeof s->pin);
	memset(s->url, 0, sizeof s->url);
	memset(s->secure, 0, sizeof s->secure);
	if (s->fd >= 0) { close(s->fd); s->fd = -1; }
	if (s->pid > 0) {
		/* Only our own unreaped child. Cancel a pending accept or TLS read. */
		kill((pid_t)s->pid, SIGTERM);
		while (waitpid((pid_t)s->pid, NULL, 0) < 0 && errno == EINTR) {}
		s->pid = 0;
	}
	if (*s->dir) {
		static const char *const files[] = { "play.sock", "library" };
		char file[128];
		for (unsigned i = 1; i < ZN_PROFILE_COUNT; i++)
			if (path(file, sizeof file, s->dir, zn_profiles[i].game) && unlink(file) && errno != ENOENT)
				perror("multiplayer: clearing game");
		for (unsigned i = 0; i < sizeof files / sizeof *files; i++)
			if (path(file, sizeof file, s->dir, files[i]) && unlink(file) && errno != ENOENT)
				perror("multiplayer: clearing session");
		if (rmdir(s->dir) && errno != ENOENT) perror("multiplayer: session directory");
		s->dir[0] = 0;
	}
}
