/* SPDX-License-Identifier: GPL-3.0-only */
/* A port's sound let go and taken back (plastron's zyperos-eq, zyrelay.c), as
 * a save state does it. This program is both sides: SDL2's gate (the relay
 * finds ZY_StateAdd in it) and a port, whose thread plays to ALSA's default
 * in one of the ways programs do:
 *
 *     portrelay-try HELD WAY...
 *
 *   write   blocking writes, an underrun answered with snd_pcm_recover
 *   sdl     not blocking, asking for room and sleeping (SDL 2's backend)
 *   openal  mapped, waiting with snd_pcm_wait (OpenAL Soft's backend)
 *   poll    not blocking, its poll descriptor asked for once and kept
 *   never   its stop threshold the boundary: it hears of no underrun
 *   late    as write, but late now and then: its own underruns still reach
 *           it (over a real card, the stand-in makes none)
 *
 * For each: it plays at its rate; three times the sound is let go (the third
 * for longer than any wait of alsa-lib's or a program's), after which
 * this process has no file whose name has HELD in it (/dev/snd on a handheld,
 * the stand-in's file on a computer), no mapping of one and no SysV memory,
 * and the thread plays nothing; taken back, it plays at its rate again. `poll`
 * also opens a second stream while the sound is gone, which has to wait. Then
 * what it wrote is heard to the end, and after the close nothing is held.
 * For tools/portrelay-check.sh, and by hand in the Simulator's VM and on a
 * handheld. A line for each way, exit 1 when one failed. */
#include <alsa/asoundlib.h>
#include <dirent.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { RATE = 44100 };

typedef struct {
	const char *name; int order; void *ctx;
	bool (*can)(void *ctx, char *why, size_t n);
	bool (*let_go)(void *ctx, const char *dir, char *why, size_t n);
	bool (*take_back)(void *ctx, const char *dir, char *why, size_t n);
} ZY_StatePart;

static ZY_StatePart part;
static int nparts;
static const char *held_name;
static atomic_long wrote, underruns, broken;
static atomic_bool stop_it, second_open;

__attribute__((visibility("default"))) int ZY_StateAdd(const ZY_StatePart *p);
int ZY_StateAdd(const ZY_StatePart *p)
{
	part = *p;
	nparts++;
	return 0;
}

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

static void ms(int n) { usleep((useconds_t)n * 1000); }

/* What this process holds of the sound; said when `say` */
static int held(bool say)
{
	DIR *d = opendir("/proc/self/fd");
	struct dirent *e;
	char b[600];
	int n = 0;
	FILE *f;

	while (d && (e = readdir(d))) {
		const ssize_t k = readlinkat(dirfd(d), e->d_name, b, sizeof b - 1);

		if (k <= 0) continue;
		b[k] = 0;
		if (!strstr(b, held_name)) continue;
		if (say) printf("    holds file %s\n", b);
		n++;
	}
	if (d) closedir(d);
	if (!(f = fopen("/proc/self/maps", "r"))) return n;
	while (fgets(b, sizeof b, f)) {
		if (!strstr(b, held_name) && !strstr(b, "SYSV")) continue;
		if (say) printf("    maps %s", b);
		n++;
	}
	fclose(f);
	return n;
}

static snd_pcm_t *open_as(const char *way)
{
	const bool mapped = !strcmp(way, "openal"), waits = strcmp(way, "sdl") && strcmp(way, "poll");
	snd_pcm_uframes_t period = 1024, buffer = 2048, edge;
	snd_pcm_hw_params_t *hw;
	snd_pcm_sw_params_t *sw;
	unsigned rate = RATE;
	snd_pcm_t *p;
	int r;

	snd_pcm_hw_params_alloca(&hw);
	snd_pcm_sw_params_alloca(&sw);
	if ((r = snd_pcm_open(&p, "default", SND_PCM_STREAM_PLAYBACK, waits ? 0 : SND_PCM_NONBLOCK)) < 0) {
		printf("    open: %s\n", snd_strerror(r));
		return NULL;
	}
	if ((r = snd_pcm_hw_params_any(p, hw)) < 0 ||
	    (r = snd_pcm_hw_params_set_access(p, hw, mapped ? SND_PCM_ACCESS_MMAP_INTERLEAVED : SND_PCM_ACCESS_RW_INTERLEAVED)) < 0 ||
	    (r = snd_pcm_hw_params_set_format(p, hw, SND_PCM_FORMAT_S16_LE)) < 0 ||
	    (r = snd_pcm_hw_params_set_channels(p, hw, 2)) < 0 ||
	    (r = snd_pcm_hw_params_set_rate_near(p, hw, &rate, NULL)) < 0 ||
	    (r = snd_pcm_hw_params_set_period_size_near(p, hw, &period, NULL)) < 0 ||
	    (r = snd_pcm_hw_params_set_buffer_size_near(p, hw, &buffer)) < 0 || (r = snd_pcm_hw_params(p, hw)) < 0 ||
	    (r = snd_pcm_sw_params_current(p, sw)) < 0 ||
	    (r = snd_pcm_sw_params_set_start_threshold(p, sw, buffer / 2)) < 0 ||
	    (r = snd_pcm_sw_params_set_avail_min(p, sw, period)) < 0 ||
	    (!strcmp(way, "never") && ((r = snd_pcm_sw_params_get_boundary(sw, &edge)) < 0 ||
	                               (r = snd_pcm_sw_params_set_stop_threshold(p, sw, edge)) < 0)) ||
	    (r = snd_pcm_sw_params(p, sw)) < 0) {
		printf("    parameters: %s\n", snd_strerror(r));
		snd_pcm_close(p);
		return NULL;
	}
	return p;
}

/* An error of the stream's: an underrun is prepared again, else it is broken */
static void answer(snd_pcm_t *p, int r)
{
	if (r == -EPIPE) underruns++;
	if ((r = snd_pcm_recover(p, r, 1)) < 0) {
		if (!broken++) printf("    broken: %s\n", snd_strerror(r));
		ms(10);
	}
}

static void sound(short *b, snd_pcm_uframes_t n)
{
	static double at;
	snd_pcm_uframes_t i;

	for (i = 0; i < n; i++, at += 440.0 / RATE) b[i * 2] = b[i * 2 + 1] = (short)(6000 * sin(2 * M_PI * at));
}

static void play_mapped(snd_pcm_t *p)
{
	const snd_pcm_channel_area_t *a;
	snd_pcm_uframes_t off, n = 512;
	snd_pcm_sframes_t r;

	if ((r = snd_pcm_avail_update(p)) < 0 || (r < 512 && (r = snd_pcm_state(p) == SND_PCM_STATE_PREPARED ?
	                                                       snd_pcm_start(p) : snd_pcm_wait(p, 1000)) < 0)) {
		answer(p, (int)r);
		return;
	}
	if ((r = snd_pcm_avail_update(p)) < 512) return;
	if ((r = snd_pcm_mmap_begin(p, &a, &off, &n)) < 0) {
		answer(p, (int)r);
		return;
	}
	sound((short *)a[0].addr + off * 2, n);
	if ((r = snd_pcm_mmap_commit(p, off, n)) < 0) answer(p, (int)r);
	else wrote += r;
}

static void *player(void *arg)
{
	const char *way = arg;
	static short b[512 * 2];
	struct pollfd fd[8];
	snd_pcm_sframes_t r;
	int nfd = 0, turns = 0;
	snd_pcm_t *p = open_as(way);

	if (!p) {
		broken++;
		return NULL;
	}
	if (!strcmp(way, "poll")) nfd = snd_pcm_poll_descriptors(p, fd, 8);
	while (!stop_it) {
		if (!strcmp(way, "openal")) {
			play_mapped(p);
			continue;
		}
		if (!strcmp(way, "sdl") && (r = snd_pcm_avail(p)) < 512) {
			if (r < 0 && r != -EAGAIN) answer(p, (int)r);
			else ms(5);
			continue;
		}
		if (nfd && snd_pcm_state(p) == SND_PCM_STATE_RUNNING) {
			unsigned short got = 0;

			if (poll(fd, (nfds_t)nfd, 2000) < 0) broken++;
			snd_pcm_poll_descriptors_revents(p, fd, (unsigned)nfd, &got);
			if (!got) continue;
		}
		if (!strcmp(way, "late") && ++turns % 100 == 0) ms(200);
		sound(b, 512);
		if ((r = snd_pcm_writei(p, b, 512)) == -EAGAIN) ms(1);
		else if (r < 0) answer(p, (int)r);
		else wrote += r;
	}
	snd_pcm_nonblock(p, 0);
	/* An underrun here: the queue ran out before it was asked, all of it heard */
	if ((r = snd_pcm_drain(p)) < 0 && r != -EPIPE && strcmp(way, "never")) {
		printf("    to its end: %s\n", snd_strerror((int)r));
		broken++;
	}
	snd_pcm_close(p);
	return NULL;
}

static void *opener(void *arg)
{
	snd_pcm_t *p = open_as("write");

	(void)arg;
	second_open = true;
	if (p) snd_pcm_close(p);
	else broken++;
	return NULL;
}

/* It plays: half a second of sound is taken, in no less than the time that
 * needs but for what the buffers take at once. A busy computer may need
 * longer */
static bool plays(const char *when)
{
	const long a = wrote;
	const double t = now();

	while (wrote - a < RATE / 2 && now() - t < 20000) ms(10);
	if (wrote - a >= RATE / 2 && now() - t > 350) return true;
	printf("    %s: %ld frames in %.0f ms\n", when, wrote - a, now() - t);
	return false;
}

static bool one(const char *way)
{
	pthread_t t, t2;
	char why[200] = "";
	double away = 0, home = 0;
	/* How many underruns one time makes: a real card may add its own */
	const long most = getenv("DMIXLIKE_CARD") ? 1 : 3;
	bool ok = true;
	int round;

	wrote = underruns = broken = 0;
	stop_it = second_open = false;
	pthread_create(&t, NULL, player, (void *)way);
	ok = plays("from its start");
	if (!held(false)) {
		printf("    it plays and nothing is held: %s is the wrong name\n", held_name);
		ok = false;
	}
	if (nparts != 1) {
		printf("    %d parts registered with the gate, not 1\n", nparts);
		stop_it = true;
		pthread_join(t, NULL);
		return false;
	}
	for (round = 0; round < 3; round++) {
		const long before = underruns;
		const bool with = !strcmp(way, "poll") && round == 1;
		double t0 = now();
		long at;

		if (!part.can(part.ctx, why, sizeof why) || !part.let_go(part.ctx, "/", why, sizeof why)) ok = false;
		if (now() - t0 > away) away = now() - t0;
		if (held(true)) ok = false;
		at = wrote;
		if (with) pthread_create(&t2, NULL, opener, NULL);
		ms(round == 2 ? 2500 : 300);
		/* the write it was in when the sound was let go may count after */
		if (wrote - at > 512 || (with && second_open) || held(true)) {
			printf("    let go: %ld frames went on%s\n", wrote - at, with && second_open ? ", a second stream opened" : "");
			ok = false;
		}
		t0 = now();
		if (!part.take_back(part.ctx, "/", why, sizeof why)) ok = false;
		if (now() - t0 > home) home = now() - t0;
		if (with) pthread_join(t2, NULL);
		ok = plays("taken back") && ok;
		if (strcmp(way, "late") && underruns - before > (strcmp(way, "never") ? most : 0)) {
			printf("    %ld underruns from one time\n", underruns - before);
			ok = false;
		}
	}
	stop_it = true;
	pthread_join(t, NULL);
	if (broken || held(true)) ok = false;
	if (!strcmp(way, "late") && underruns <= 3) {
		printf("    late, and told of no underrun of its own\n");
		ok = false;
	}
	printf("  %s %-6s let go in %.0f ms, back in %.0f ms, %ld frames, %ld underruns\n", ok ? "PASS" : "FAIL", way, away,
	       home, wrote, underruns);
	return ok;
}

int main(int argc, char **argv)
{
	int i, bad = 0;

	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc < 3) return 2;
	held_name = argv[1];
	for (i = 2; i < argc; i++) bad += !one(argv[i]);
	return bad ? 1 : 0;
}
