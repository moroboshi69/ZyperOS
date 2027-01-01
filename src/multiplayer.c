/* SPDX-License-Identifier: GPL-3.0-only */
#include "multiplayer.h"
#include "spawn.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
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

static const mp_profile profiles[] = {
	{ "NES", "fceumm", "nes", "nes" },
	{ "SFC", "snes9x2010", "snes", "sfc" },
	{ "GBA", "mgba_zypernet", "gba", "gba" },
	{ "GB", "mgba_zypernet", "gb", "gb" },
	{ "GBC", "mgba_zypernet", "gbc", "gbc" }
};

const mp_profile *mp_system(const char *tag)
{
	for (size_t i = 0; tag && i < sizeof profiles / sizeof *profiles; i++)
		if (!strcmp(tag, profiles[i].tag)) return &profiles[i];
	return NULL;
}

bool mp_supported(const char *tag, const char *file)
{
	const mp_profile *p = mp_system(tag);
	const char *ext = file ? strrchr(file, '.') : NULL;
	if (!p || !ext) return false;
	return !strcasecmp(ext, ".zip") || !strcasecmp(ext + 1, p->ext) ||
	       (!strcmp(tag, "SFC") && !strcasecmp(ext, ".smc")) ||
	       (!strcmp(tag, "GBA") && !strcasecmp(ext, ".agb")) ||
	       (!strcmp(tag, "GB") && !strcasecmp(ext, ".dmg")) ||
	       (!strcmp(tag, "GBC") && !strcasecmp(ext, ".cgb"));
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
	int k = snprintf(out, n, "%s/cores/%s_libretro.so", root, p->core);
	return k > 0 && (size_t)k < n;
}

bool mp_begin_indexed(mp_session *s, const char *root, bool host, const char *tag, const char *rom,
                      const char *self, const char *peer, mp_library write_index, void *ctx)
{
	int pair[2], n = 0;
	char exe[1024], core[1024], cores[1024], library[128], *args[19];
	struct rlimit lim;
#ifdef __linux__
	pid_t parent = getpid();
#endif
	*s = (mp_session){ .fd = -1, .stage = MP_ERROR, .host = host, .profile = mp_system(tag) };
	if (!self || !*self || (host && !rom) || (rom && !mp_supported(tag, rom)) ||
	    !path(exe, sizeof exe, root, "zypernet") || !path(cores, sizeof cores, root, "cores") ||
	    (host && !core_path(core, sizeof core, root, s->profile))) return false;
	strcpy(s->dir, "/tmp/zypernet.XXXXXX");
	if (!mkdtemp(s->dir)) { s->dir[0] = 0; return false; }
	args[n++] = exe;
	args[n++] = host ? "--host" : "--join";
	args[n++] = "--bind"; args[n++] = (char *)self;
	if (peer && *peer) { args[n++] = "--peer"; args[n++] = (char *)peer; }
	args[n++] = "--dir"; args[n++] = s->dir;
	args[n++] = host ? "--core" : "--cores"; args[n++] = host ? core : cores;
	if (rom) {
		args[n++] = "--system"; args[n++] = (char *)tag;
		args[n++] = "--rom"; args[n++] = (char *)rom;
	}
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
	return true;
err:
	close(pair[0]);
	close(pair[1]);
	return false;
}

bool mp_begin(mp_session *s, const char *root, bool host, const char *tag, const char *rom,
              const char *self, const char *peer)
{
	return mp_begin_indexed(s, root, host, tag, rom, self, peer, NULL, NULL);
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
	} else if (s->stage == MP_WAIT && !strncmp(msg, "PAIR ", 5) &&
	           strlen(msg + 5) == 8 && strspn(msg + 5, "0123456789") == 8) {
		snprintf(s->code, sizeof s->code, "%.4s %.4s", msg + 5, msg + 9);
		s->stage = MP_PAIR;
	} else if (!s->host && s->stage == MP_CHECK && !strncmp(msg, "TITLE ", 6) && msg[6]) {
		snprintf(s->title, sizeof s->title, "%.*s", (int)sizeof s->title - 1, msg + 6);
	} else if (s->stage == MP_CHECK && !strncmp(msg, s->host ? "SEND " : "TAKE ", 5)) {
		char *end;
		unsigned long bytes = strtoul(msg + 5, &end, 10);
		if (!bytes || bytes > 32u * 1024u * 1024u || *end) { fail(s, MP_CONTENT); return; }
		s->bytes = (unsigned)bytes;
		s->stage = s->host ? MP_SEND : MP_TAKE;
	} else if ((s->stage == MP_CHECK || s->stage == MP_TRANSFER) && !strncmp(msg, "READY ", 6)) {
		const mp_profile *p = mp_system(msg + 6);
		if (!p || (s->host && s->profile != p)) { fail(s, MP_INCOMPATIBLE); return; }
		s->profile = p;
		s->stage = MP_READY;
	} else fail(s, MP_FAILED);
}

void mp_poll(mp_session *s)
{
	if (s->fd < 0 || s->stage == MP_ERROR || s->stage == MP_READY) return;
	char buf[512];
	ssize_t n = read(s->fd, buf, sizeof buf);
	if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;
	if (n <= 0) { fail(s, MP_NETWORK); return; }
	for (ssize_t i = 0; i < n; i++) {
		if (!buf[i] || s->used + 1 >= sizeof s->input) { fail(s, MP_FAILED); return; }
		if (buf[i] == '\n') {
			s->input[s->used] = 0;
			line(s, s->input);
			s->used = 0;
			if (s->stage == MP_ERROR) return;
		} else s->input[s->used++] = buf[i];
	}
}

bool mp_accept(mp_session *s)
{
	if (s->stage != MP_PAIR && s->stage != MP_SEND && s->stage != MP_TAKE) return false;
	if (send(s->fd, "YES\n", 4,
#ifdef MSG_NOSIGNAL
	         MSG_NOSIGNAL
#else
	         0
#endif
	    ) != 4) { fail(s, MP_NETWORK); return false; }
	s->stage = s->stage == MP_PAIR ? MP_CHECK : MP_TRANSFER;
	return true;
}

bool mp_command(const mp_session *s, const char *root, mp_launch *run)
{
	if (s->stage != MP_READY || !s->profile) return false;
	int n = snprintf(run->game, sizeof run->game, "%s/game.%s", s->dir, s->profile->ext);
	if (n < 1 || (size_t)n >= sizeof run->game ||
	    !path(run->executable, sizeof run->executable, root, "diatom") ||
	    !core_path(run->core, sizeof run->core, root, s->profile) ||
	    !path(run->socket, sizeof run->socket, s->dir, "play.sock")) return false;
	char *args[] = { run->executable, "--core", run->core, "--rom", run->game,
	                 "--zypernet", s->host ? "host" : "join", (char *)s->profile->system,
	                 "delay", run->socket, NULL };
	memcpy(run->argv, args, sizeof args);
	return true;
}

void mp_end(mp_session *s)
{
	if (s->fd >= 0) { close(s->fd); s->fd = -1; }
	if (s->pid > 0) {
		/* Only our own unreaped child. Cancel a pending accept or TLS read. */
		kill((pid_t)s->pid, SIGTERM);
		while (waitpid((pid_t)s->pid, NULL, 0) < 0 && errno == EINTR) {}
		s->pid = 0;
	}
	if (*s->dir) {
		static const char *const files[] = { "game.nes", "game.sfc", "game.gba", "game.gb", "game.gbc", "play.sock", "library" };
		char file[128];
		for (unsigned i = 0; i < sizeof files / sizeof *files; i++)
			if (path(file, sizeof file, s->dir, files[i]) && unlink(file) && errno != ENOENT)
				perror("multiplayer: clearing session");
		if (rmdir(s->dir) && errno != ENOENT) perror("multiplayer: session directory");
		s->dir[0] = 0;
	}
}
