/* SPDX-License-Identifier: GPL-3.0-only */
/* See filelink.h. */
#include "filelink.h"

#include "httpd.h"
#include "textadd.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define AT    "/to-phone/"
#define TOKEN 16                       /* of 32 letters: 80 bits */
/* A name in the link: httpd.h takes 511 letters of a path */
#define NAME_MOST 480
/* httpd_set_tag: a part of a video, and a reply that has the file's end */
#define PART  1
#define SENDS 2

static struct {
	bool on;
	char path[1536], token[TOKEN + 1], name[NAME_MOST + 1];
	const char *type;
	bool video;
	int sending, sent;
} g;

const char *filelink_type(const char *path, bool *video)
{
	static const struct { const char *end, *type; } OF[] = {
		{ "png", "image/png" }, { "jpg", "image/jpeg" }, { "jpeg", "image/jpeg" }, { "gif", "image/gif" },
		{ "webp", "image/webp" }, { "bmp", "image/bmp" }, { "mp4", "video/mp4" },
	};
	const char *dot = strrchr(path, '.');

	*video = false;
	for (size_t i = 0; dot && i < sizeof OF / sizeof *OF; i++)
		if (!strcasecmp(dot + 1, OF[i].end)) {
			*video = !strncmp(OF[i].type, "video", 5);
			return OF[i].type;
		}
	return NULL;
}

/* A path's last part as a link has it. A phone saves the file by what is there. */
static bool encoded(const char *s, char *out, size_t n)
{
	size_t k = 0;

	for (; *s; s++) {
		const unsigned char c = (unsigned char)*s;

		if (k + 4 > n) return false;
		if (isalnum(c) || strchr("-_.~", c)) out[k++] = (char)c;
		else (void)text_addf(out, n, &k, "%%%02X", c);
	}
	out[k] = '\0';
	return true;
}

/* A name that is too long in the link (nine letters for one of Japanese) has
 * its first part there, whole letters, and its end, .png */
static bool name_make(const char *base)
{
	const char *dot = strrchr(base, '.');
	char stem[256], end[32];
	size_t n = dot ? (size_t)(dot - base) : 0;

	if (!dot || n >= sizeof stem || !encoded(dot, end, sizeof end)) return false;
	memcpy(stem, base, n);
	for (;;) {
		stem[n] = '\0';
		if (encoded(stem, g.name, sizeof g.name - strlen(end))) break;
		do n--; while (n && ((unsigned char)stem[n] & 0xc0) == 0x80);
	}
	strcat(g.name, end);
	return true;
}

static bool token_make(char out[TOKEN + 1])
{
	static const char LETTER[33] = "abcdefghijkmnpqrstuvwxyz23456789";
	uint8_t b[TOKEN];
	const int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	size_t n = 0;

	while (fd >= 0 && n < sizeof b) {
		const ssize_t k = read(fd, b + n, sizeof b - n);

		if (k > 0) n += (size_t)k;
		else if (!(k < 0 && errno == EINTR)) break;
	}
	if (fd >= 0) close(fd);
	if (n < sizeof b) return false;
	for (n = 0; n < TOKEN; n++) out[n] = LETTER[b[n] & 31];
	out[TOKEN] = '\0';
	return true;
}

/* A phone asks for a video in parts, and for two bytes of it first: it has
 * opened it once it has its end */
static bool to_the_end(httpd_req *r)
{
	const char *range = g.video ? httpd_header(r, "Range") : NULL, *last = range ? strchr(range, '-') : NULL;
	struct stat is;

	return !last || !isdigit((unsigned char)last[1]) || (stat(g.path, &is) == 0 && atoll(last + 1) >= (long long)is.st_size - 1);
}

static void on_request(httpd_req *r, bool done, void *ctx)
{
	const char *p = httpd_path(r), *m = httpd_method(r);
	char to[1024];
	int fd;

	(void)done;
	(void)ctx;
	if (strncmp(p, AT, sizeof AT - 1)) {
		httpd_reply_status(r, 404, "not here");
		return;
	}
	p += sizeof AT - 1;
	if (strncmp(p, g.token, TOKEN) || (p[TOKEN] && p[TOKEN] != '/')) {
		httpd_reply_status(r, 404, "not here any more");
	} else if (strcmp(m, "GET")) {
		httpd_reply_status(r, 405, "only to be read");
	} else if (strcmp(p + TOKEN, "") && !strcmp(p + TOKEN + 1, g.name)) {
		fd = open(g.path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
		if (fd < 0) {
			httpd_reply_status(r, 404, "not here any more");
		} else if (g.video ? httpd_reply_video_fd(r, fd, g.type) : httpd_reply_fd(r, fd, g.type, "Cache-Control: no-store\r\n")) {
			httpd_set_tag(r, to_the_end(r) ? SENDS : PART);
			g.sending++;
		}
	} else {
		snprintf(to, sizeof to, "Location: " AT "%s/%s\r\nCache-Control: no-store\r\n", g.token, g.name);
		httpd_reply(r, 302, "text/plain", "", 0, to);
	}
}

static void on_end(httpd_req *r, bool whole, void *ctx)
{
	(void)ctx;
	if (!httpd_tag(r)) return;
	if (g.sending > 0) g.sending--;
	if (whole && httpd_tag(r) == SENDS) g.sent++;
}

bool filelink_open(const char *path)
{
	static const int PORTS[] = { 8180, 8181, 8182, 8183 };
	const char *base = strrchr(path, '/');
	struct stat is;

	filelink_close();
	if (snprintf(g.path, sizeof g.path, "%s", path) >= (int)sizeof g.path || !(g.type = filelink_type(path, &g.video)) ||
	    !name_make(base ? base + 1 : path) || lstat(path, &is) != 0 || !S_ISREG(is.st_mode) || !token_make(g.token))
		return false;
	g.sending = g.sent = 0;
	if (httpd_running() || !httpd_start(PORTS, (int)(sizeof PORTS / sizeof *PORTS))) return false;
	g.on = true;
	return true;
}

bool filelink_on(void) { return g.on; }

void filelink_close(void)
{
	if (!g.on) return;
	httpd_stop();
	memset(&g, 0, sizeof g);
}

void filelink_url(const char *address, char *out, size_t n)
{
	snprintf(out, n, "http://%s:%d" AT "%s", address, httpd_port(), g.token);
}

bool filelink_poll(void)
{
	if (g.on) (void)httpd_poll(on_request, on_end, NULL);
	return g.sending > 0;
}

int filelink_sent(void) { return g.sent; }
