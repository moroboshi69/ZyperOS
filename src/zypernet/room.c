/* SPDX-License-Identifier: GPL-3.0-only */
#include "room.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static int64_t millis(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* A stalled relay cannot hold the launcher open. Treat unexpected answers
 * on stdin as cancellation, including when connecting to the relay. */
static bool ready(int fd, short event, int64_t end)
{
	struct pollfd p[] = {{fd, event, 0}, {fd == STDIN_FILENO ? -1 : STDIN_FILENO, POLLIN, 0}};
	for (;;) {
		int64_t left = end - millis();
		if (left <= 0) return false;
		int n = poll(p, 2, (int)left);
		if (n < 0 && errno == EINTR) continue;
		return n > 0 && !p[1].revents && (p[0].revents & event);
	}
}

static bool read_line(int fd, char *out, size_t size, int64_t end)
{
	/* Bounded setup lines only. Never consume a following TLS record. */
	for (size_t i = 0; i < size; i++) {
		if (!ready(fd, POLLIN, end) || read(fd, out + i, 1) != 1) return false;
		if (out[i] == '\n') { out[i] = 0; return true; }
		if (out[i] < 32 || out[i] > 126) return false;
	}
	return false;
}

static bool digits(const char *code)
{
	return strlen(code) == 8 && strspn(code, "0123456789") == 8;
}

static bool rendezvous(int fd, bool host, const char *code, int64_t end)
{
	char line[24] = "ZNR1 HOST\n";
	if (!host) snprintf(line, sizeof line, "ZNR1 JOIN %.8s\n", code);
	for (size_t at = 0, len = strlen(line); at < len;) {
		if (!ready(fd, POLLOUT, end)) return false;
		ssize_t n = write(fd, line + at, len - at);
		if (n <= 0) return false;
		at += (size_t)n;
	}
	if (host) {
		if (!read_line(fd, line, sizeof line, end) || strncmp(line, "ROOM ", 5) || !digits(line + 5)) return false;
		puts(line);
		end = millis() + 95000;
	}
	return read_line(fd, line, sizeof line, end) && !strcmp(line, "GO");
}

int room_open(struct in_addr local, const char *endpoint, bool host)
{
	struct sockaddr_in from = { .sin_family = AF_INET, .sin_addr = local };
	struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(56397) };
	char ip[22], code[10] = {0};
	if (strlen(endpoint) >= sizeof ip) return -1;
	strcpy(ip, endpoint);
	char *colon = strchr(ip, ':');
	if (colon) {
		*colon++ = 0;
		if (!*colon || strspn(colon, "0123456789") != strlen(colon)) return -1;
		long port = strtol(colon, NULL, 10);
		if (port < 1 || port > 65535) return -1;
		to.sin_port = htons((uint16_t)port);
	}
	if (inet_pton(AF_INET, ip, &to.sin_addr) != 1 || !to.sin_addr.s_addr ||
	    ntohl(to.sin_addr.s_addr) >> 24 >= 224) return -1;
	puts("WAIT");
	int64_t end = millis() + 12000;
	if (!host && (!read_line(STDIN_FILENO, code, sizeof code, end) || !digits(code))) return -1;
	int fd = socket(AF_INET, SOCK_STREAM, 0), error;
	socklen_t len = sizeof error;
	if (fd < 0) return -1;
	if (fcntl(fd, F_SETFL, O_NONBLOCK) || bind(fd, (struct sockaddr *)&from, sizeof from) ||
	    (connect(fd, (struct sockaddr *)&to, sizeof to) &&
	     (errno != EINPROGRESS || !ready(fd, POLLOUT, end) ||
	      getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &len) || error)) ||
	    !rendezvous(fd, host, code, end)) {
		close(fd);
		return -1;
	}
	return fd;
}
