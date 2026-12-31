/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * zyrelay: a port's sound that can let go of the sound card, for save states.
 *
 * A saved program may hold no device. A port's sound holds several: the
 * dmix every program mixes into (plastron's /etc/asound.conf) is the card's
 * file, its timer, a mapping of both, and SysV shared memory. This is an
 * alsa-lib I/O plugin near the top of the port's chain (sd/zyperos/
 * eq-port.sh), over everything that opens anything. Asked to let go it
 * closes all of that, its slave PCM; asked to take back it opens the slave
 * again under the same name with the same parameters. The program's own PCM,
 * the plugs over this and this are plain memory, an epoll and an eventfd,
 * which CRIU keeps.
 *
 * Who asks: SDL2's gate, between two frames (plastron's SDL2 patches,
 * ZY_StateAdd, order 50), so a port whose sound is OpenAL's lets go as one
 * whose sound is SDL's does. No ZY_STATE_FDS in the environment, or an SDL2
 * with no gate: nothing is registered, and this only passes the sound on.
 *
 * While it is let go, whatever thread asks something of the sound waits in
 * here. What was queued is dropped. A stream that had started, or had frames
 * waiting, comes back as an underrun (-EPIPE), which every program that plays
 * through ALSA answers by preparing the stream and writing again: the same
 * that it meets today after the in-game menu, which stops the port. A
 * stream set to go on through an underrun (its stop threshold the boundary)
 * never hears of one, so it goes on: started again, its queue empty.
 *
 * The slave is opened by its name, and alsa-lib reads its config files again
 * when they changed. So a state loaded on another day plays where the sound
 * goes that day (launch.sh writes the port's config before each start).
 *
 *     pcm.NAME { type zyrelay  slave.pcm "..."  rate 48000  channels 2  format FLOAT_LE }
 *
 * One rate, channel count and format, the plug above it makes them: so the
 * slave's limits on the period and the buffer, asked as it opens, hold for
 * the program too. No buffer of its own: a frame written is a frame in the
 * slave's.
 */
#define _GNU_SOURCE                              /* RTLD_DEFAULT */
#include <alsa/asoundlib.h>
#include <alsa/pcm_external.h>
#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#define FDS 8                                   /* a slave's poll descriptors, the most */

typedef struct relay {
	snd_pcm_ioplug_t  io;
	struct relay     *next;
	char             *name;                 /* the slave's */
	snd_pcm_t        *slave;                /* NULL: let go, or it would not open */
	snd_pcm_format_t  format;
	unsigned          rate, channels;
	bool              set;                  /* the program's hardware parameters are in */
	snd_pcm_uframes_t period, buffer;       /* the program's */
	snd_pcm_uframes_t avail_min, stop, boundary;
	snd_pcm_uframes_t slave_buffer;
	snd_pcm_uframes_t written, pos;         /* since prepare: frames taken, frames played */
	bool              ran;                  /* it was running as it let go */
	bool              lost;                 /* its frames went with the slave: an underrun, until prepare */
	int               ep, kick;             /* the one descriptor the program polls, and what wakes it with no slave */
	int               fd[FDS], nfd;         /* the slave's, in `ep` */
} relay;

/* One lock over every stream of the process, held only while the slave does
 * something that does not wait: the slave is never blocking */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  back = PTHREAD_COND_INITIALIZER;
static bool            gone;
static relay          *all;

static void enter(void)
{
	pthread_mutex_lock(&lock);
	while (gone) pthread_cond_wait(&back, &lock);
}

static void leave(void) { pthread_mutex_unlock(&lock); }

/* ---- the slave ---- */

static void kick(relay *r)
{
	const uint64_t one = 1;

	if (write(r->kick, &one, sizeof one) < 0) { /* full: it is awake */ }
}

static void unkick(relay *r)
{
	uint64_t n;

	if (read(r->kick, &n, sizeof n) < 0) { /* nothing in it */ }
}

static void unwatch(relay *r)
{
	while (r->nfd > 0) epoll_ctl(r->ep, EPOLL_CTL_DEL, r->fd[--r->nfd], NULL);
}

/* The slave's descriptors into `ep`: a program that asked for its poll
 * descriptor once and keeps it still wakes after a take back */
static void watch(relay *r)
{
	struct pollfd p[FDS];
	int n = snd_pcm_poll_descriptors_count(r->slave), i;

	unwatch(r);
	if (n < 0 || n > FDS || (n = snd_pcm_poll_descriptors(r->slave, p, (unsigned)n)) < 0) return;
	for (i = 0; i < n; i++) {
		struct epoll_event e = { .events = (uint32_t)(unsigned short)p[i].events, .data.fd = p[i].fd };

		if (epoll_ctl(r->ep, EPOLL_CTL_ADD, p[i].fd, &e) == 0) r->fd[r->nfd++] = p[i].fd;
		else if (errno == EPERM) kick(r);       /* a file that is always ready (alsa-lib's null) */
	}
}

/* The slave's parameters, all but the sizes */
static int slave_any(relay *r, snd_pcm_hw_params_t *hw)
{
	int e;

	if ((e = snd_pcm_hw_params_any(r->slave, hw)) < 0) return e;
	if ((e = snd_pcm_hw_params_set_access(r->slave, hw, SND_PCM_ACCESS_RW_INTERLEAVED)) < 0) return e;
	if ((e = snd_pcm_hw_params_set_format(r->slave, hw, r->format)) < 0) return e;
	if ((e = snd_pcm_hw_params_set_channels(r->slave, hw, r->channels)) < 0) return e;
	return snd_pcm_hw_params_set_rate(r->slave, hw, r->rate, 0);
}

static int slave_open(relay *r)
{
	return r->slave ? 0 : snd_pcm_open(&r->slave, r->name, SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK);
}

static void slave_close(relay *r)
{
	if (!r->slave) return;
	unwatch(r);
	snd_pcm_drop(r->slave);
	snd_pcm_close(r->slave);
	r->slave = NULL;
}

/* How many frames more than the program's buffer the slave's holds: never
 * filled, so the program's delay is what it asked */
static snd_pcm_uframes_t spare(const relay *r)
{
	return r->slave_buffer > r->buffer ? r->slave_buffer - r->buffer : 0;
}

static int slave_hw(relay *r)
{
	snd_pcm_uframes_t period = r->period, buffer = r->buffer;
	snd_pcm_hw_params_t *hw;
	int e;

	snd_pcm_hw_params_alloca(&hw);
	if ((e = slave_any(r, hw)) < 0) return e;
	if ((e = snd_pcm_hw_params_set_period_size_near(r->slave, hw, &period, NULL)) < 0) return e;
	if ((e = snd_pcm_hw_params_set_buffer_size_near(r->slave, hw, &buffer)) < 0) return e;
	if ((e = snd_pcm_hw_params(r->slave, hw)) < 0) return e;
	return snd_pcm_hw_params_get_buffer_size(hw, &r->slave_buffer);
}

/* The program's software parameters, as the slave's buffer has them. It
 * starts when the program's stream does (r_start), never by itself */
static int slave_sw(relay *r)
{
	snd_pcm_uframes_t most, wake = r->avail_min + spare(r), stop = r->stop + spare(r);
	snd_pcm_sw_params_t *sw;
	int e;

	snd_pcm_sw_params_alloca(&sw);
	if ((e = snd_pcm_sw_params_current(r->slave, sw)) < 0) return e;
	if ((e = snd_pcm_sw_params_get_boundary(sw, &most)) < 0) return e;
	if (wake > r->slave_buffer) wake = r->slave_buffer;
	if (r->stop >= r->boundary) stop = most;        /* it goes on through an underrun */
	else if (stop > r->slave_buffer) stop = r->slave_buffer;
	if ((e = snd_pcm_sw_params_set_avail_min(r->slave, sw, wake)) < 0) return e;
	if ((e = snd_pcm_sw_params_set_stop_threshold(r->slave, sw, stop)) < 0) return e;
	if ((e = snd_pcm_sw_params_set_start_threshold(r->slave, sw, most)) < 0) return e;
	return snd_pcm_sw_params(r->slave, sw);
}

/* The slave as the program set it, opened again when it is not there */
static int slave_ready(relay *r)
{
	int e;

	if (r->slave) return 0;
	if ((e = slave_open(r)) < 0) return e;
	if (r->set && ((e = slave_hw(r)) < 0 || (e = slave_sw(r)) < 0)) {
		slave_close(r);
		return e;
	}
	watch(r);
	return 0;
}

/* ---- SDL2's gate (plastron's SDL2 patches, SDL_zystate.h) ---- */

typedef struct {
	const char *name; int order; void *ctx;
	bool (*can)(void *ctx, char *why, size_t n);
	bool (*let_go)(void *ctx, const char *dir, char *why, size_t n);
	bool (*take_back)(void *ctx, const char *dir, char *why, size_t n);
} ZY_StatePart;

static bool part_can(void *ctx, char *why, size_t n)
{
	(void)ctx; (void)why; (void)n;
	return true;
}

static bool part_let_go(void *ctx, const char *dir, char *why, size_t n)
{
	int streams = 0;
	relay *r;

	(void)ctx; (void)dir; (void)why; (void)n;
	pthread_mutex_lock(&lock);
	for (r = all; r; r = r->next) {
		if (!r->slave) continue;
		r->ran = r->io.state == SND_PCM_STATE_RUNNING || r->io.state == SND_PCM_STATE_DRAINING;
		if ((r->ran || r->written) && r->stop < r->boundary) r->lost = true;
		slave_close(r);
		streams++;
	}
	gone = true;
	pthread_mutex_unlock(&lock);
	fprintf(stderr, "zyrelay: the sound let go, %d stream%s\n", streams, streams == 1 ? "" : "s");
	return true;
}

/* True even when the sound does not open: the port goes on without it. Such
 * a stream says underrun, tries again as the program prepares it, and gives
 * the program that error, as an output that was unplugged does */
static bool part_take_back(void *ctx, const char *dir, char *why, size_t n)
{
	relay *r;
	int e;

	(void)ctx; (void)dir; (void)why; (void)n;
	pthread_mutex_lock(&lock);
	for (r = all; r; r = r->next) {
		if (r->set && (e = slave_ready(r)) < 0) {
			fprintf(stderr, "zyrelay: %s does not open: %s\n", r->name, snd_strerror(e));
			r->lost = true;
		} else if (r->set && r->ran && !r->lost) snd_pcm_start(r->slave);
		r->ran = false;
		if (r->lost) kick(r);
	}
	gone = false;
	pthread_cond_broadcast(&back);
	pthread_mutex_unlock(&lock);
	fprintf(stderr, "zyrelay: the sound is back\n");
	return true;
}

/* Once a process, as soon as an SDL2 with a gate is there: a program may
 * open its sound before it loads SDL2. Before the slave opens, and never in
 * `lock`: the gate holds its table of parts while it lets go, which takes
 * `lock`, and ZY_StateAdd waits for the table */
static void join_gate(void)
{
	static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
	static const ZY_StatePart PART = { "sound", 50, NULL, part_can, part_let_go, part_take_back };
	static bool in;
	int (*add)(const ZY_StatePart *);
	void *h;

	if (!getenv("ZY_STATE_FDS")) return;
	pthread_mutex_lock(&one);
	if (!in) {
		*(void **)&add = dlsym(RTLD_DEFAULT, "ZY_StateAdd");
		if (!add && (h = dlopen("libSDL2-2.0.so.0", RTLD_LAZY | RTLD_NOLOAD)))
			*(void **)&add = dlsym(h, "ZY_StateAdd");
		if (add) in = add(&PART) == 0;
	}
	pthread_mutex_unlock(&one);
}

/* ---- the plugin ---- */

static int r_hw_params(snd_pcm_ioplug_t *io, snd_pcm_hw_params_t *params)
{
	relay *r = io->private_data;
	int e;

	(void)params;
	join_gate();
	enter();
	r->period = io->period_size;
	r->buffer = io->buffer_size;
	/* As alsa-lib makes it, until the software parameters say it, right after */
	for (r->boundary = r->buffer; r->boundary * 2 <= LONG_MAX - r->buffer; ) r->boundary *= 2;
	r->stop = r->avail_min = r->buffer;
	r->set = false;
	if ((e = slave_open(r)) == 0 && (e = slave_hw(r)) == 0) {
		r->set = true;
		watch(r);
	}
	leave();
	return e;
}

static int r_hw_free(snd_pcm_ioplug_t *io)
{
	relay *r = io->private_data;
	int e = 0;

	enter();
	r->set = false;
	if (r->slave) {
		unwatch(r);
		e = snd_pcm_hw_free(r->slave);
	}
	leave();
	return e;
}

static int r_sw_params(snd_pcm_ioplug_t *io, snd_pcm_sw_params_t *params)
{
	relay *r = io->private_data;
	int e;

	enter();
	snd_pcm_sw_params_get_avail_min(params, &r->avail_min);
	snd_pcm_sw_params_get_stop_threshold(params, &r->stop);
	snd_pcm_sw_params_get_boundary(params, &r->boundary);
	e = r->slave ? slave_sw(r) : 0;
	leave();
	return e;
}

static int r_prepare(snd_pcm_ioplug_t *io)
{
	relay *r = io->private_data;
	int e;

	join_gate();
	enter();
	r->written = r->pos = 0;
	if ((e = slave_ready(r)) == 0 && (e = snd_pcm_prepare(r->slave)) == 0) {
		r->lost = false;
		unkick(r);
		watch(r);
	}
	leave();
	return e;
}

static int r_start(snd_pcm_ioplug_t *io)
{
	relay *r = io->private_data;
	int e;

	enter();
	e = r->lost ? -EPIPE : r->slave ? snd_pcm_start(r->slave) : -ENODEV;
	leave();
	return e;
}

static int r_stop(snd_pcm_ioplug_t *io)
{
	relay *r = io->private_data;

	enter();
	if (r->slave) snd_pcm_drop(r->slave);
	r->written = r->pos = 0;
	leave();
	return 0;
}

/* Frames the program may write: the slave's room, but what is spare. In the lock */
static snd_pcm_sframes_t room(relay *r)
{
	snd_pcm_sframes_t a;

	if (r->lost) return -EPIPE;
	if (!r->slave) return -ENODEV;
	if ((a = snd_pcm_avail_update(r->slave)) < 0) return a;
	a -= (snd_pcm_sframes_t)spare(r);
	return a > 0 ? a : 0;
}

/* Frames played since prepare, going round at the program's boundary
 * (SND_PCM_IOPLUG_FLAG_BOUNDARY_WA): all that alsa-lib counts the room by */
static snd_pcm_sframes_t r_pointer(snd_pcm_ioplug_t *io)
{
	relay *r = io->private_data;
	snd_pcm_sframes_t a;
	snd_pcm_uframes_t pos;

	enter();
	if ((a = room(r)) >= 0) {
		pos = (r->written + (snd_pcm_uframes_t)a + r->boundary - r->buffer) % r->boundary;
		/* Never back: a program that rewinds, a slave with a smaller buffer */
		if ((pos + r->boundary - r->pos) % r->boundary < r->boundary / 2) r->pos = pos;
		a = (snd_pcm_sframes_t)r->pos;
	}
	leave();
	return a;
}

static int r_delay(snd_pcm_ioplug_t *io, snd_pcm_sframes_t *frames)
{
	relay *r = io->private_data;
	int e;

	enter();
	*frames = 0;
	e = r->lost ? -EPIPE : r->slave ? snd_pcm_delay(r->slave, frames) : -ENODEV;
	leave();
	return e;
}

static snd_pcm_sframes_t r_transfer(snd_pcm_ioplug_t *io, const snd_pcm_channel_area_t *areas,
                                    snd_pcm_uframes_t offset, snd_pcm_uframes_t size)
{
	relay *r = io->private_data;
	const char *at = (const char *)areas->addr + (areas->first + areas->step * offset) / 8;
	snd_pcm_sframes_t n;

	enter();
	n = r->lost ? -EPIPE : r->slave ? snd_pcm_writei(r->slave, at, size) : -ENODEV;
	if (n > 0) r->written = (r->written + (snd_pcm_uframes_t)n) % r->boundary;
	leave();
	return n ? n : -EAGAIN;
}

/* What was written is heard, then 0. alsa-lib holds no lock of the stream's
 * here, and the slave never waits: its next room is waited for outside */
static int r_drain(snd_pcm_ioplug_t *io)
{
	relay *r = io->private_data;
	struct pollfd p = { .fd = r->ep, .events = POLLIN };
	int e;

	for (;;) {
		enter();
		if (r->lost || !r->slave) e = 0;        /* nothing of it is left to hear */
		else {
			if (snd_pcm_state(r->slave) == SND_PCM_STATE_PREPARED && r->written) snd_pcm_start(r->slave);
			e = snd_pcm_drain(r->slave);
		}
		leave();
		if (e != -EAGAIN) return e == -EPIPE ? 0 : e;
		if (io->nonblock) return e;
		poll(&p, 1, 20);
	}
}

static int r_revents(snd_pcm_ioplug_t *io, struct pollfd *pfd, unsigned int n, unsigned short *revents)
{
	relay *r = io->private_data;
	struct pollfd p[FDS];
	int k;

	(void)pfd; (void)n;
	*revents = 0;
	enter();
	if (r->lost || !r->slave) {
		if (r->lost) snd_pcm_ioplug_set_state(io, SND_PCM_STATE_XRUN);
		*revents = POLLOUT | POLLERR;
	} else if ((k = snd_pcm_poll_descriptors_count(r->slave)) > 0 && k <= FDS &&
	           (k = snd_pcm_poll_descriptors(r->slave, p, (unsigned)k)) > 0 && poll(p, (nfds_t)k, 0) >= 0) {
		snd_pcm_poll_descriptors_revents(r->slave, p, (unsigned)k, revents);
		if ((*revents & POLLERR) && snd_pcm_state(r->slave) == SND_PCM_STATE_XRUN)
			snd_pcm_ioplug_set_state(io, SND_PCM_STATE_XRUN);
	}
	leave();
	return 0;
}

static void relay_free(relay *r)
{
	if (r->ep >= 0) close(r->ep);
	if (r->kick >= 0) close(r->kick);
	free(r->name);
	free(r);
}

static int r_close(snd_pcm_ioplug_t *io)
{
	relay *r = io->private_data, **p;

	enter();
	slave_close(r);
	for (p = &all; *p; p = &(*p)->next)
		if (*p == r) {
			*p = r->next;
			break;
		}
	leave();
	relay_free(r);
	return 0;
}

static const snd_pcm_ioplug_callback_t CALLBACK = {
	.start = r_start,
	.stop = r_stop,
	.pointer = r_pointer,
	.transfer = r_transfer,
	.close = r_close,
	.hw_params = r_hw_params,
	.hw_free = r_hw_free,
	.sw_params = r_sw_params,
	.prepare = r_prepare,
	.drain = r_drain,
	.poll_revents = r_revents,
	.delay = r_delay,
};

/* The slave's own limits on the period and the buffer, the program's too */
static int limits(relay *r)
{
	const snd_pcm_uframes_t MOST = 1 << 18;         /* a slave with none (null, a file) */
	/* The plugs that convert (a rate, a format, a channel count) sit only on
	 * a PCM with mmap access: without it only a program that plays in the
	 * relay's own rate and format opens. alsa-lib keeps that buffer, plain
	 * memory, and hands r_transfer the frames out of it */
	const unsigned access[] = { SND_PCM_ACCESS_MMAP_INTERLEAVED, SND_PCM_ACCESS_RW_INTERLEAVED };
	const unsigned format = (unsigned)r->format;
	const unsigned frame = (unsigned)snd_pcm_format_physical_width(r->format) / 8 * r->channels;
	snd_pcm_uframes_t pmin, pmax, bmin, bmax;
	snd_pcm_hw_params_t *hw;
	snd_pcm_ioplug_t *io = &r->io;
	int e;

	snd_pcm_hw_params_alloca(&hw);
	if ((e = slave_any(r, hw)) < 0) return e;
	if ((e = snd_pcm_hw_params_get_period_size_min(hw, &pmin, NULL)) < 0 ||
	    (e = snd_pcm_hw_params_get_period_size_max(hw, &pmax, NULL)) < 0 ||
	    (e = snd_pcm_hw_params_get_buffer_size_min(hw, &bmin)) < 0 ||
	    (e = snd_pcm_hw_params_get_buffer_size_max(hw, &bmax)) < 0)
		return e;
	if (!pmin) pmin = 1;
	if (bmin < pmin) bmin = pmin;
	if (pmax > MOST) pmax = MOST;
	if (bmax > MOST) bmax = MOST;
	if ((e = snd_pcm_ioplug_set_param_list(io, SND_PCM_IOPLUG_HW_ACCESS, 2, access)) < 0 ||
	    (e = snd_pcm_ioplug_set_param_list(io, SND_PCM_IOPLUG_HW_FORMAT, 1, &format)) < 0 ||
	    (e = snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_CHANNELS, r->channels, r->channels)) < 0 ||
	    (e = snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_RATE, r->rate, r->rate)) < 0 ||
	    (e = snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_PERIOD_BYTES, (unsigned)pmin * frame,
	                                         (unsigned)pmax * frame)) < 0 ||
	    (e = snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_BUFFER_BYTES, (unsigned)bmin * frame,
	                                         (unsigned)bmax * frame)) < 0)
		return e;
	return snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_PERIODS, 2, 1024);
}

static int relay_new(relay **out, snd_config_t *conf)
{
	snd_config_iterator_t i, next;
	const char *slave = NULL, *format = NULL;
	long rate = 48000, channels = 2;
	relay *r;

	snd_config_for_each(i, next, conf) {
		snd_config_t *n = snd_config_iterator_entry(i), *v;
		const char *id;

		if (snd_config_get_id(n, &id) < 0) continue;
		if (!strcmp(id, "comment") || !strcmp(id, "type") || !strcmp(id, "hint")) continue;
		if (!strcmp(id, "slave") && snd_config_search(n, "pcm", &v) >= 0 && snd_config_get_string(v, &slave) >= 0)
			continue;
		if (!strcmp(id, "rate") && snd_config_get_integer(n, &rate) >= 0) continue;
		if (!strcmp(id, "channels") && snd_config_get_integer(n, &channels) >= 0) continue;
		if (!strcmp(id, "format") && snd_config_get_string(n, &format) >= 0) continue;
		SNDERR("zyrelay: %s not known", id);
		return -EINVAL;
	}
	if (!slave || rate <= 0 || channels <= 0) return -EINVAL;
	if (!(r = calloc(1, sizeof *r))) return -ENOMEM;
	r->ep = r->kick = -1;
	r->rate = (unsigned)rate;
	r->channels = (unsigned)channels;
	r->format = format ? snd_pcm_format_value(format) : SND_PCM_FORMAT_S16_LE;
	if (r->format == SND_PCM_FORMAT_UNKNOWN) {
		relay_free(r);
		return -EINVAL;
	}
	r->name = strdup(slave);
	r->ep = epoll_create1(EPOLL_CLOEXEC);
	r->kick = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	if (!r->name || r->ep < 0 || r->kick < 0 ||
	    epoll_ctl(r->ep, EPOLL_CTL_ADD, r->kick, &(struct epoll_event){ .events = EPOLLIN }) < 0) {
		relay_free(r);
		return -ENOMEM;
	}
	*out = r;
	return 0;
}

SND_PCM_PLUGIN_DEFINE_FUNC(zyrelay)
{
	relay *r;
	int e;

	(void)root;
	if (stream != SND_PCM_STREAM_PLAYBACK) return -EINVAL;  /* as the mix: it only plays */
	if ((e = relay_new(&r, conf)) < 0) return e;
	r->io.version = SND_PCM_IOPLUG_VERSION;
	r->io.name = "ZyperOS sound relay";
	r->io.flags = SND_PCM_IOPLUG_FLAG_BOUNDARY_WA;
	r->io.callback = &CALLBACK;
	r->io.private_data = r;
	r->io.poll_fd = r->ep;
	r->io.poll_events = POLLIN;
	join_gate();
	enter();
	if ((e = slave_open(r)) < 0 || (e = snd_pcm_ioplug_create(&r->io, name, stream, mode)) < 0) {
		slave_close(r);
		leave();
		relay_free(r);
		return e;
	}
	r->next = all;
	all = r;
	e = limits(r);
	leave();
	if (e < 0) {
		snd_pcm_ioplug_delete(&r->io);          /* and r_close */
		return e;
	}
	*pcmp = r->io.pcm;
	return 0;
}

SND_PCM_PLUGIN_SYMBOL(zyrelay);
