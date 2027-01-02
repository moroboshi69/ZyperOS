/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-appsound: an app's sound beside MP4's (tools/appsound.h). The
 * real worker over check-pcmmix's stand-in device, the real keeper, and real
 * alsa-lib with the plugin an app has. MP4's song goes on through all of it,
 * and every sample of it that reached the device is looked at after each
 * case. The hostile apps speak to the keeper past the plugin. */
#define main mixbus_check_main
#include "mixbus-check.c"
#undef main
#include "appsound.h"
#include <alsa/asoundlib.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <sys/prctl.h>
#include <sys/wait.h>

#define DOOR 40   /* the number in the app's ALSA file (appsound-check.sh) */

/* ---- MP4: a song whose every sample is known ---- */

static mix_client music;
static volatile bool singing;
static pthread_t singer;

/* Never silence, and never loud enough for a limiter */
static int16_t song_at(unsigned i, int channel)
{
	const unsigned x = (i * 2 + (unsigned)channel) * 2654435761u;
	const int v = (int)(x >> 19);               /* 0 to 8191 */
	return (int16_t)(x & 1024 ? v + 1 : -v - 1);
}

static void *sing(void *arg)
{
	int16_t data[2 * MIX_PERIOD];
	unsigned at = 0;

	(void)arg;
	while (singing) {
		for (unsigned k = 0; k < MIX_PERIOD; k++, at++) {
			data[2 * k] = song_at(at, 0);
			data[2 * k + 1] = song_at(at, 1);
		}
		assert(mix_write_all(&music, data, MIX_PERIOD));
	}
	return NULL;
}

/* The song from its start, with the app silent under it (Game Volume 0) */
static void song_start(void)
{
	assert(!truncate(getenv("MIX_RECORD"), 0));
	assert(route_test(F->device, "before", false, 0));
	assert(mix_join(&music, MIX_PLAYER));
	mix_playing(&music, true);
	singing = true;
	assert(!pthread_create(&singer, NULL, sing, NULL));
	const int from = F->writes;
	assert(until(&F->writes, from + 8, 2000));
}

/* ...and its end: at least `ms` of it was heard, and each sample is the
 * song's, in its place. A frame of silence is this computer's own (the song
 * late for a block), passed over and counted. */
static void song_end(int ms, const char *what)
{
	FILE *f;
	int16_t pair[2];
	unsigned at = 0, silent = 0, wrong = 0;
	const int opened = F->opens;

	singing = false;
	assert(!pthread_join(singer, NULL));
	mix_playing(&music, false);
	mix_leave(&music, true);
	assert((f = fopen(getenv("MIX_RECORD"), "rb")));
	while (fread(pair, sizeof pair, 1, f) == 1) {
		if (!pair[0] && !pair[1]) { silent++; continue; }
		if (pair[0] != song_at(at, 0) || pair[1] != song_at(at, 1)) wrong++;
		at++;
	}
	fclose(f);
	if (wrong || at < (unsigned)ms * 48 || F->opens != opened || F->other)
		printf("  FAIL %s: of the song's %u frames %u are not its own; %u of silence; the device opened %d times\n",
		       what, at, wrong, silent, F->opens);
	assert(!wrong && at >= (unsigned)ms * 48 && !F->other);
	printf("  ok   %s; %u frames of the song, each its own%s\n", what, at, silent ? ", with a gap of this computer's" : "");
	fflush(stdout);
	assert(route_test(F->device, "before", false, MIX_LEVELS));
}

/* ---- the app ---- */

static pid_t keeper;

/* This process's child beside the worker: its own keeper, or that of an app
 * which has ended and left it here (main) */
static void keeper_find(void)
{
	char path[64];
	FILE *f;
	int pid = 0;

	keeper = 0;
	snprintf(path, sizeof path, "/proc/self/task/%d/children", (int)getpid());
	assert((f = fopen(path, "r")));
	while (fscanf(f, "%d", &pid) == 1)
		if (pid != F->pid) keeper = pid;
	fclose(f);
	assert(keeper > 0);
}

static void door_make(void)
{
	const int door = appsound_start(getenv("ZYPEROS_EQ_FILE"), NULL, 0);

	assert(door >= 0 && dup2(door, DOOR) == DOOR);
	close(door);
}

static void door_open(void)
{
	door_make();
	keeper_find();
}

/* Every end of the app's is shut: the keeper ends by itself */
static void door_shut(void)
{
	int st, ms = 0;

	close(DOOR);
	while (waitpid(keeper, &st, WNOHANG | __WALL) == 0) { assert(ms++ < 2000); usleep(1000); }
	assert(WIFEXITED(st) && !WEXITSTATUS(st));
	keeper = 0;
}

static snd_pcm_t *line(unsigned rate, unsigned channels)
{
	snd_pcm_t *p;
	int r = snd_pcm_open(&p, "default", SND_PCM_STREAM_PLAYBACK, 0);

	if (r >= 0) r = snd_pcm_set_params(p, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED,
	                                  channels, rate, 1, 60000);
	if (r < 0) fprintf(stderr, "default at %u Hz: %s\n", rate, snd_strerror(r));
	return r < 0 ? NULL : p;
}

static void play(snd_pcm_t *p, int value)
{
	int16_t data[2 * MIX_PERIOD];

	block(data, MIX_PERIOD, value);
	for (int k = 0; k < 12; k++) assert(snd_pcm_writei(p, data, MIX_PERIOD) == MIX_PERIOD);
	assert(!snd_pcm_drain(p));
	assert(!snd_pcm_prepare(p));
}

static void honest(void)
{
	snd_pcm_t *a = line(48000, 2), *b = line(22050, 1), *c = line(44100, 2);
	snd_pcm_uframes_t capacity, period;
	snd_pcm_sframes_t pending;
	int16_t data[2 * MIX_CAP];

	assert(a && b && c);
	play(a, 1000);
	assert(F->last == 1000);
	int was = F->blocks;
	play(b, 700);
	assert(F->blocks > was);
	play(c, 300);
	/* Two at once, as an app's music and its clicks are (libzyper's) */
	block(data, MIX_PERIOD, 1000);
	for (int k = 0; k < 3; k++) assert(snd_pcm_writei(a, data, MIX_PERIOD) == MIX_PERIOD);
	snd_pcm_t *d = line(48000, 2);
	assert(d && snd_pcm_writei(d, data, MIX_PERIOD) == MIX_PERIOD);
	assert(!snd_pcm_drain(a) && !snd_pcm_drain(d));
	assert(!snd_pcm_close(d) && !snd_pcm_close(c) && !snd_pcm_close(b));
	/* The player's boost reaches it once, from the system's file */
	int fd = open(getenv("ZYPEROS_EQ_FILE"), O_RDWR);
	assert(fd >= 0);
	eq_share *s = mmap(NULL, sizeof *s, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	assert(s != MAP_FAILED);
	close(fd);
	assert(!snd_pcm_prepare(a));
	eq_share_put(s, NULL, 6);
	play(a, 1000);
	assert(abs(F->last - 1995) <= 1);
	eq_share_put(s, NULL, 0);
	munmap(s, sizeof *s);
	/* A whole buffer played between two looks */
	assert(!snd_pcm_get_params(a, &capacity, &period) && capacity <= MIX_CAP);
	block(data, (int)capacity, 200);
	assert(snd_pcm_writei(a, data, capacity) == (long)capacity);
	do { assert(!snd_pcm_delay(a, &pending)); usleep(500); } while (pending > 0);
	assert(snd_pcm_avail_update(a) == (long)capacity);
	/* Dropped in the middle, and played again: a program's pause */
	assert(!snd_pcm_prepare(a));
	assert(snd_pcm_writei(a, data, capacity / 2) == (long)(capacity / 2) && !snd_pcm_drop(a) && !snd_pcm_prepare(a));
	play(a, 400);
	assert(F->last == 400);
	/* The output changes under it (a headset), and it plays on */
	mix_wake();
	assert(route_test(F->device, "after", false, MIX_LEVELS));
	play(a, 500);
	assert(F->last == 500 && !F->other);
	assert(route_test(F->device, "before", false, MIX_LEVELS));
	assert(!snd_pcm_close(a));
	puts("  ok   an app through alsa-lib: three rates, two lines at once, the boost once, a drop, a new output");
	fflush(stdout);
}

/* Game Volume under the song, as a port's */
static void under(void)
{
	snd_pcm_t *a = line(48000, 2);
	mix_client still = { 0 };

	assert(a && mix_join(&still, MIX_PLAYER));
	mix_playing(&still, true);
	assert(route_test(F->device, "before", false, 0));
	play(a, 1000);
	assert(!F->last);
	assert(route_test(F->device, "before", false, MIX_LEVELS / 2));
	play(a, 1000);
	assert(F->last == 500);
	mix_playing(&still, false);
	play(a, 1000);
	assert(F->last == 1000);
	mix_leave(&still, false);
	assert(route_test(F->device, "before", false, MIX_LEVELS));
	assert(!snd_pcm_close(a));
	puts("  ok   Game Volume: silent at 0 under a song, half at half, whole once the song pauses");
	fflush(stdout);
}

/* A line of a program's own making, past the plugin: its ring and its file */
static int raw(mix_client *s, int *mem)
{
	char byte = 0;
	struct iovec iov = { .iov_base = &byte, .iov_len = 1 };
	union { struct cmsghdr align; char buf[CMSG_SPACE(2 * sizeof(int))]; } control;
	struct msghdr msg = { .msg_iov = &iov, .msg_iovlen = 1, .msg_control = control.buf,
	                      .msg_controllen = sizeof control.buf };
	int got[2];

	memset(s, 0, sizeof *s);
	if (send(DOOR, "o", 1, MSG_NOSIGNAL) != 1 || recvmsg(DOOR, &msg, 0) != 1 || byte != 'y') return 0;
	memcpy(got, CMSG_DATA(CMSG_FIRSTHDR(&msg)), sizeof got);
	s->q = mmap(NULL, sizeof *s->q, PROT_READ | PROT_WRITE, MAP_SHARED, got[1], 0);
	assert(s->q != MAP_FAILED);
	s->fd = got[0];
	if (mem) *mem = got[1];
	else close(got[1]);
	return 1;
}

/* The line has ended: its socket says so, in `ms` at the most */
static bool ended(mix_client *s, int ms)
{
	struct pollfd p = { .fd = s->fd };
	const bool end = poll(&p, 1, ms) == 1 && (p.revents & POLLHUP);

	munmap(s->q, sizeof *s->q);
	close(s->fd);
	s->q = NULL;
	return end;
}

static void push(mix_client *s, int value, unsigned n)
{
	int16_t data[2 * MIX_PERIOD];

	block(data, MIX_PERIOD, value);
	mix_playing(s, true);
	while (n) {
		unsigned k = (unsigned)mix_write(s, data, n < MIX_PERIOD ? n : MIX_PERIOD);

		if (!k) break;
		n -= k;
	}
}

/* The keeper took what the line has: what follows is about a line it reads */
static void taken(mix_client *s)
{
	const unsigned end = MIX_LOAD(&s->q->written);
	int ms = 0;

	while ((int)(end - MIX_LOAD(&s->q->read)) > 0) { assert(ms++ < 2000); usleep(1000); }
}

static void hostile(void)
{
	mix_client s, more[APPSOUND_LINES];
	int mem, k;

	song_start();
	assert(raw(&s, &mem));
	/* It says it is the launcher, on its line and at the door */
	mix_request say = on("speaker_of_an_app", MIX_LEVELS, true);
	say.source = MIX_CONTROL;
	assert(!mix_send(s.fd, &say, -1) && !mix_send(DOOR, &say, -1) && !mix_send(s.fd, &say, mem));
	say.device[0] = '\0';          /* the worker's word to let go of the output and end */
	assert(!mix_send(s.fd, &say, -1) && !mix_send(DOOR, &say, mem));
	push(&s, 9000, 4 * MIX_PERIOD);
	taken(&s);
	usleep(200000);
	assert(!F->muted);
	song_end(250, "it says it is the launcher: no route, no mute, no end");

	song_start();
	/* The memory of its ring: not shorter, not longer, and no seal of its own */
	assert(ftruncate(mem, 0) && errno == EPERM);
	assert(ftruncate(mem, 1 << 20) && errno == EPERM);
	assert(fcntl(mem, 1033, 8) && errno == EPERM);
	close(mem);
	push(&s, 9000, MIX_PERIOD);
	taken(&s);
	usleep(200000);
	song_end(150, "it cuts its ring short: refused");

	song_start();
	/* A boost of 24 dB in the ring, which in the worker's is the song's too */
	MIX_STORE(&s.q->boost, 24);
	for (k = 0; k < 20; k++) { MIX_STORE(&s.q->boost, 24); push(&s, 9000, MIX_PERIOD); usleep(10000); }
	taken(&s);
	song_end(250, "it asks for a boost: the song as it was");

	song_start();
	MIX_STORE(&s.q->written, MIX_LOAD(&s.q->written) + 100000);
	assert(send(s.fd, "w", 1, MSG_NOSIGNAL) == 1);
	assert(ended(&s, 1000));
	assert(raw(&s, NULL));         /* that line alone */
	song_end(150, "a cursor past its ring: that line ends, and the next opens");

	song_start();
	/* It asks for every answer and reads none, more than its socket holds */
	for (k = 0; k < 2000 && !mix_lost(&s); k++) {
		MIX_STORE(&s.q->waiting, 1);
		push(&s, 50, 64);
		usleep(1000);
	}
	assert(k < 2000 && ended(&s, 1000));
	song_end(60, "it reads no answers: nothing waits for it, and its line ends");

	song_start();
	for (k = 0; k < APPSOUND_LINES; k++) assert(raw(&more[k], NULL));
	assert(!raw(&s, NULL));
	for (k = 0; k < APPSOUND_LINES; k++) { munmap(more[k].q, sizeof *more[k].q); close(more[k].fd); }
	for (k = 0; k < 2000 && !raw(&s, NULL); k++) usleep(1000);
	assert(k < 2000);
	song_end(50, "no more than its lines, and one again once they are closed");

	song_start();
	/* Requests and no answer read, until the door is full of answers */
	for (k = 0; k < 20000; k++) send(DOOR, "o", 1, MSG_NOSIGNAL | MSG_DONTWAIT);
	for (k = 0; k < 20000; k++) send(s.fd, "w", 1, MSG_NOSIGNAL | MSG_DONTWAIT);
	usleep(300000);
	/* They are read now, and what they held is closed again */
	for (k = 0;; k++) {
		char byte;
		ssize_t n = recv(DOOR, &byte, 1, MSG_DONTWAIT);

		if (n < 0 && errno == EAGAIN && k > 20) { usleep(50000); if (recv(DOOR, &byte, 1, MSG_DONTWAIT) < 0) break; }
		assert(n != 0 && k < 100000);
		if (n < 0) usleep(1000);
	}
	munmap(s.q, sizeof *s.q);
	close(s.fd);
	for (k = 0; k < 2000 && !raw(&s, NULL); k++) usleep(1000);
	assert(k < 2000);
	song_end(300, "a flood of requests and wake-ups");

	song_start();
	/* Anything at all in the words of its ring */
	srand(7);
	for (int lines = 0; lines < 40; lines++) {
		for (k = 0; k < 400; k++) {
			unsigned *word = (unsigned *)s.q + rand() % (int)(offsetof(mix_ring, data) / sizeof(unsigned));

			__atomic_store_n(word, k & 1 ? (unsigned)rand() : (unsigned)(rand() % 2000), __ATOMIC_SEQ_CST);
			if (k % 5 == 0 && send(s.fd, "w", 1, MSG_NOSIGNAL | MSG_DONTWAIT) != 1 && errno == EPIPE) break;
			if (k % 50 == 0) usleep(200);
		}
		munmap(s.q, sizeof *s.q);
		close(s.fd);
		for (k = 0; k < 2000 && !raw(&s, NULL); k++) usleep(1000);
		assert(k < 2000);
	}
	munmap(s.q, sizeof *s.q);
	close(s.fd);
	song_end(100, "anything at all in its ring's words, forty lines");
}

static void hang_up(mix_client *s)
{
	munmap(s->q, sizeof *s->q);
	close(s->fd);
	s->q = NULL;
}

/* Lines opened and closed in a loop. The worker takes one connection a look,
 * so a keeper that made one for each would leave the next program of the
 * system's, here another port's line, behind all of them. */
static void loop(void)
{
	mix_client s, other = { 0 };
	const uint64_t from = mix_clock();
	int n = 0, ms = 0;

	song_start();
	while (mix_clock() - from < 2 * 48000)
		if (raw(&s, NULL)) { hang_up(&s); n++; }
	const bool joined = mix_join(&other, MIX_PCM);
	if (joined) {
		push(&other, 50, MIX_PERIOD);
		while (mix_queued(&other) && ms < 1000) { usleep(1000); ms++; }
	}
	if (!joined || ms == 1000)
		printf("  FAIL after %d lines opened and closed another program %s\n", n,
		       joined ? "is not read in a second" : "cannot connect");
	fflush(stdout);
	assert(joined && ms < 1000 && n > 100);
	mix_leave(&other, false);
	song_end(1000, "lines opened and closed in a loop: the next program is read at once");
}

/* A line that is used again has nothing of the one before it: not its sound,
 * and not what the output did to it */
static void again(void)
{
	int16_t data[2 * MIX_PERIOD], pair[2];
	unsigned own = 0, old = 0;
	mix_client s;
	FILE *f;
	int ms;

	/* A whole ring, never started, which nobody plays once it is closed */
	block(data, MIX_PERIOD, 9000);
	assert(!truncate(getenv("MIX_RECORD"), 0));
	assert(raw(&s, NULL));
	while (mix_write(&s, data, MIX_PERIOD)) {}
	usleep(100000);
	hang_up(&s);
	usleep(100000);
	snd_pcm_t *p = line(48000, 2);
	assert(p);
	play(p, 1000);
	assert(!snd_pcm_close(p));
	assert((f = fopen(getenv("MIX_RECORD"), "rb")));
	while (fread(pair, sizeof pair, 1, f) == 1) {
		own += pair[0] == 1000;
		old += pair[0] > 1000;
	}
	fclose(f);
	if (old || own < 11 * MIX_PERIOD) printf("  FAIL a line used again: %u frames its own, %u of the one before\n", own, old);
	fflush(stdout);
	assert(!old && own >= 11 * MIX_PERIOD);

	/* The output fails as the next one starts, before the worker took in the
	 * end of the last; then it works again, and the line goes on */
	usleep(100000);
	assert(raw(&s, NULL));
	while (mix_write(&s, data, MIX_PERIOD)) {}
	usleep(100000);
	F->refuse = F->fail = 1;
	mix_playing(&s, true);
	assert(send(s.fd, "w", 1, MSG_NOSIGNAL) == 1);
	for (ms = 0; ms < 2000 && !MIX_LOAD(&s.q->failed); ms++) usleep(1000);
	assert(ms < 2000);
	F->refuse = F->fail = 0;
	mix_event();
	assert(route_test(F->device, "before", false, MIX_LEVELS));
	for (ms = 0; ms < 2000 && MIX_LOAD(&s.q->failed); ms++) usleep(1000);
	assert(ms < 2000);
	taken(&s);
	const int was = F->blocks;
	push(&s, 9000, 4 * MIX_PERIOD);
	taken(&s);
	assert(F->blocks >= was + 4 && !MIX_LOAD(&s.q->failed));
	hang_up(&s);
	puts("  ok   a line used again: nothing of the one before it, and on after an output that failed");
	fflush(stdout);
}

/* An app with the internet: a connection whose close waits an hour for a peer
 * that reads nothing, sent to its keeper, which closes it. The app ends, and
 * the keeper with it. */
static void held(void)
{
	struct sockaddr_in at = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
	socklen_t len = sizeof at;
	const int server = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
	pid_t app;
	int st, ms = 0;

	assert(server >= 0 && !bind(server, (struct sockaddr *)&at, sizeof at) && !listen(server, 1) &&
	       !getsockname(server, (struct sockaddr *)&at, &len));
	song_start();
	fflush(stdout);
	if (!(app = fork())) {
		const struct linger hour = { .l_onoff = 1, .l_linger = 3600 };
		mix_request any = { 0 };
		static char much[65536];
		struct pollfd answer = { .fd = DOOR, .events = POLLIN };

		door_make();
		/* After the keeper, which has no end of it then but the one sent */
		const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
		/* It made no child, and a wait for one says so at once */
		assert(waitpid(-1, NULL, 0) < 0 && errno == ECHILD);
		assert(fd >= 0 && !connect(fd, (struct sockaddr *)&at, sizeof at));
		while (send(fd, much, sizeof much, MSG_DONTWAIT) > 0) {}
		assert(errno == EAGAIN && !setsockopt(fd, SOL_SOCKET, SO_LINGER, &hour, sizeof hour));
		assert(!mix_send(DOOR, &any, fd));
		close(fd);
		/* The keeper is in that close now: it answers nothing */
		assert(send(DOOR, "o", 1, MSG_NOSIGNAL) == 1 && !poll(&answer, 1, 300));
		_exit(0);
	}
	assert(waitpid(app, &st, 0) == app && WIFEXITED(st) && !WEXITSTATUS(st));
	keeper_find();
	while (waitpid(keeper, &st, WNOHANG | __WALL) == 0 && ms < 2000) { usleep(1000); ms++; }
	if (ms == 2000) {
		printf("  FAIL the app has ended, and its keeper waits in a close\n");
		fflush(stdout);
		kill(keeper, SIGKILL);
	}
	assert(ms < 2000);
	keeper = 0;
	close(server);
	song_end(300, "its keeper held in a close, and the app ended: the keeper is gone with it");
}

/* The keeper killed under an app that plays: its write says so, its next
 * open fails, and neither waits */
static void orphan(void)
{
	snd_pcm_t *p = line(48000, 2);
	int16_t data[2 * MIX_PERIOD];
	int st, k;
	long r = 0;

	assert(p);
	song_start();
	block(data, MIX_PERIOD, 100);
	for (k = 0; k < 8; k++) assert(snd_pcm_writei(p, data, MIX_PERIOD) == MIX_PERIOD);
	assert(!kill(keeper, SIGKILL) && waitpid(keeper, &st, __WALL) == keeper);
	const uint64_t from = mix_clock();
	for (k = 0; k < 100 && r >= 0; k++) r = snd_pcm_writei(p, data, MIX_PERIOD);
	assert(r < 0);
	assert(snd_pcm_recover(p, (int)r, 1) < 0);
	snd_pcm_close(p);
	assert(!line(48000, 2));
	assert(mix_clock() - from < 48000);
	song_end(150, "the keeper killed: a write's error, no line again, no wait");
	close(DOOR);
	/* The number is another file's now: nothing goes into it */
	char got[8];
	int pipes[2];
	assert(!pipe(pipes) && dup2(pipes[1], DOOR) == DOOR);
	assert(!line(48000, 2));
	assert(!fcntl(pipes[0], F_SETFL, O_NONBLOCK) && read(pipes[0], got, sizeof got) < 0 && errno == EAGAIN);
	close(pipes[0]); close(pipes[1]); close(DOOR);
	puts("  ok   another file under the door's number: nothing written into it");
	fflush(stdout);
}

int main(int argc, char **argv)
{
	int st;
	pid_t pid;

	if (argc == 2 && !strcmp(argv[1], "--audio-mix")) return mixbus_check_main(argc, argv);
	alarm(100);
	assert(!prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0));
	signal(SIGPIPE, SIG_IGN);
	F = fake_page(true);
	assert(F);
	snprintf(F->device, sizeof F->device, "bt_test");
	assert(route_test(F->device, "before", false, MIX_LEVELS));
	F->pid = (int)L.pid;
	assert(F->pid > 0);
	door_open();
	honest();
	under();
	/* Another program with the app's door, at the rates programs ask
	 * (tools/eqchain-try.c), as an app's own child has it */
	for (int i = 1; i < argc; i++) {
		if (!(pid = fork())) { execl(argv[i], argv[i], "shared", (char *)NULL); _exit(127); }
		assert(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && !WEXITSTATUS(st));
		printf("  ok   %s\n", strrchr(argv[i], '/') + 1);
		fflush(stdout);
	}
	hostile();
	loop();
	again();
	door_shut();
	puts("  ok   the app's last end closed: its keeper ends");
	fflush(stdout);
	held();
	door_open();
	orphan();
	assert(mix_release());
	puts("ok: an app's sound beside MP4's, and nothing it does reaches the song");
	return 0;
}
