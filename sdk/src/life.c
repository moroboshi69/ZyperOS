/* SPDX-License-Identifier: MIT */
/* An app's life: the system speaks to it with signals, and zy_poll gives
 * them as events.
 *
 *   SIGUSR1   ZY_EV_PAUSE    the system stops the app, 100 ms later at the most
 *   SIGCONT   ZY_EV_RESUME   it runs again
 *   SIGTERM   ZY_EV_QUIT     it has 2 s to save and leave
 *   SIGINT    ZY_EV_QUIT     Ctrl-C in a computer's terminal
 *
 * A signal handler may do almost nothing, so each one writes a byte into a
 * pipe and returns; zy_poll reads the pipe. The pipe never blocks either
 * end: a full pipe drops the byte, and that many signals not yet read are
 * the same event many times over. */
#include "internal.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

static const int SIGNALS[] = { SIGUSR1, SIGCONT, SIGTERM, SIGINT };
#define N_SIGNALS ((int)(sizeof SIGNALS / sizeof SIGNALS[0]))

static int pipe_r = -1;
/* Read in the handler */
static volatile sig_atomic_t pipe_w = -1;
static struct sigaction before[N_SIGNALS];
static sigset_t mask_before;
static bool open_now;

static void on_signal(int sig)
{
	const int e = errno;
	const unsigned char byte = (unsigned char)sig;

	if (pipe_w >= 0) {
		/* A full pipe: dropped, as said above */
		ssize_t n = write((int)pipe_w, &byte, 1);

		(void)n;
	}
	errno = e;
}

static bool no_wait_no_leak(int fd)
{
	const int fl = fcntl(fd, F_GETFL), fdfl = fcntl(fd, F_GETFD);

	return fl != -1 && fdfl != -1 && fcntl(fd, F_SETFL, fl | O_NONBLOCK) != -1 &&
	       fcntl(fd, F_SETFD, fdfl | FD_CLOEXEC) != -1;
}

bool zy__life_open(void)
{
	struct sigaction sa;
	sigset_t ours;
	int fds[2], i;

	if (open_now) return true;
	if (pipe(fds) != 0) {
		zy__fail("no pipe for the system's signals");
		return false;
	}
	if (!no_wait_no_leak(fds[0]) || !no_wait_no_leak(fds[1])) {
		close(fds[0]);
		close(fds[1]);
		zy__fail("no pipe for the system's signals");
		return false;
	}
	pipe_r = fds[0];
	pipe_w = fds[1];
	sigemptyset(&sa.sa_mask);
	/* SA_RESTART: a read or a write the app was in goes on after the
	 * handler, as if no signal had come */
	sa.sa_flags = SA_RESTART;
	sa.sa_handler = on_signal;
	sigemptyset(&ours);
	for (i = 0; i < N_SIGNALS; i++) {
		sigaction(SIGNALS[i], &sa, &before[i]);
		sigaddset(&ours, SIGNALS[i]);
	}
	/* Whoever started the app may have held these back: one sent before
	 * this line is delivered now, and is the first event */
	pthread_sigmask(SIG_UNBLOCK, &ours, &mask_before);
	open_now = true;
	return true;
}

void zy__life_close(void)
{
	int i;

	if (!open_now) return;
	pthread_sigmask(SIG_SETMASK, &mask_before, NULL);
	for (i = 0; i < N_SIGNALS; i++) sigaction(SIGNALS[i], &before[i], NULL);
	close((int)pipe_w);
	close(pipe_r);
	pipe_w = -1;
	pipe_r = -1;
	open_now = false;
}

zy_event_type zy__life_next(void)
{
	unsigned char byte;

	if (pipe_r < 0) return ZY_EV_NONE;
	for (;;) {
		const ssize_t n = read(pipe_r, &byte, 1);

		if (n == 1) break;
		if (n < 0 && errno == EINTR) continue;
		return ZY_EV_NONE;
	}
	if (byte == SIGUSR1) return ZY_EV_PAUSE;
	if (byte == SIGCONT) return ZY_EV_RESUME;
	return ZY_EV_QUIT;
}
