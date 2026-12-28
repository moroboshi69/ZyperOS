/* SPDX-License-Identifier: GPL-3.0-only */
/* A stand-in for the Pixel 2's dmix ("mixed" in plastron's
 * /etc/asound.conf), for a computer with no sound card: an alsa-lib external
 * PCM (ioplug) with dmix's limits there and nothing else - 48 kHz, two
 * channels of S16_LE, interleaved, 512-frame periods, a buffer of two to four
 * of them (2048 frames, its buffer_size). It takes hardware parameters and
 * plays nothing, which is all tools/eqchain-check.c asks of it: whether a
 * port's ALSA chain (sd/zyperos/eq-port.sh) settles its parameters over the
 * dmix as a program asks them. Loaded as `type dmixlike` with
 * pcm_type.dmixlike's `lib` naming this file.
 *
 * With DMIXLIKE_CARD=FILE it plays, for tools/portrelay-check.sh: time takes
 * the frames, a period at a time, its timer is what a program polls, and it
 * holds what a dmix holds, a file (FILE, the card's) and SysV shared memory,
 * until it is closed. A queue that ran empty is waited for, never an
 * underrun, so a busy computer makes none. */
#include <alsa/asoundlib.h>
#include <alsa/pcm_external.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

typedef struct {
	snd_pcm_ioplug_t  io;
	int               card, timer;
	void             *shm;
	double            t0;
	snd_pcm_uframes_t avail_min;
	snd_pcm_uframes_t at;           /* played since the start */
} dl;

static double dl_now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static snd_pcm_sframes_t dl_pointer(snd_pcm_ioplug_t *io)
{
	dl *d = io->private_data;
	snd_pcm_uframes_t at;

	if (d->card < 0) return (snd_pcm_sframes_t)(io->hw_ptr % io->buffer_size);
	if (io->state != SND_PCM_STATE_RUNNING && io->state != SND_PCM_STATE_DRAINING)
		return (snd_pcm_sframes_t)io->hw_ptr;
	at = (snd_pcm_uframes_t)((dl_now() - d->t0) * 48000) / 512 * 512;
	if (at > io->appl_ptr) {
		at = io->appl_ptr;
		d->t0 = dl_now() - (double)at / 48000;
	}
	/* Never back: a stream's last piece is seldom a whole period, and rounded
	 * down after it was played, its end never came */
	if (at < d->at) at = d->at;
	d->at = at;
	return (snd_pcm_sframes_t)at;
}

static int dl_start(snd_pcm_ioplug_t *io)
{
	dl *d = io->private_data;

	d->t0 = dl_now();
	d->at = 0;
	return 0;
}

static int dl_stop(snd_pcm_ioplug_t *io) { (void)io; return 0; }

static int dl_sw_params(snd_pcm_ioplug_t *io, snd_pcm_sw_params_t *p)
{
	dl *d = io->private_data;

	return snd_pcm_sw_params_get_avail_min(p, &d->avail_min);
}

static int dl_revents(snd_pcm_ioplug_t *io, struct pollfd *p, unsigned int n, unsigned short *revents)
{
	dl *d = io->private_data;
	unsigned long long ticks;

	(void)n;
	*revents = 0;
	if (d->card < 0) return 0;
	if (!(p->revents & POLLIN) || read(d->timer, &ticks, sizeof ticks) < 0) return 0;
	if (io->buffer_size + (snd_pcm_uframes_t)dl_pointer(io) - io->appl_ptr >= d->avail_min) *revents = POLLOUT;
	return 0;
}

static int dl_close(snd_pcm_ioplug_t *io)
{
	dl *d = io->private_data;

	if (d->card >= 0) close(d->card);
	if (d->timer >= 0) close(d->timer);
	if (d->shm) shmdt(d->shm);
	free(d);
	return 0;
}

static const snd_pcm_ioplug_callback_t DL_CALLBACK = {
	.start = dl_start,
	.stop = dl_stop,
	.pointer = dl_pointer,
	.close = dl_close,
	.sw_params = dl_sw_params,
	.poll_revents = dl_revents,
};

/* What a dmix holds, and its timer: a tick a period */
static int dl_hold(dl *d, const char *card)
{
	const struct itimerspec tick = { { 0, 10666667 }, { 0, 10666667 } };
	int id;

	if ((d->card = open(card, O_RDWR | O_CREAT | O_CLOEXEC, 0600)) < 0) return -errno;
	if ((d->timer = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK)) < 0) return -errno;
	timerfd_settime(d->timer, 0, &tick, NULL);
	if ((id = shmget(IPC_PRIVATE, 4096, IPC_CREAT | 0600)) < 0) return -errno;
	d->shm = shmat(id, NULL, 0);
	shmctl(id, IPC_RMID, NULL);
	if (d->shm == (void *)-1) {
		d->shm = NULL;
		return -errno;
	}
	d->io.poll_fd = d->timer;
	d->io.poll_events = POLLIN;
	d->io.flags = SND_PCM_IOPLUG_FLAG_BOUNDARY_WA;
	return 0;
}

SND_PCM_PLUGIN_DEFINE_FUNC(dmixlike)
{
	static const unsigned int access[] = { SND_PCM_ACCESS_MMAP_INTERLEAVED, SND_PCM_ACCESS_RW_INTERLEAVED };
	static const unsigned int format[] = { SND_PCM_FORMAT_S16_LE };
	const char *card = getenv("DMIXLIKE_CARD");
	snd_pcm_ioplug_t *io;
	dl *d;
	int r;

	(void)root;
	(void)conf;
	if (stream != SND_PCM_STREAM_PLAYBACK) return -EINVAL;
	if (!(d = calloc(1, sizeof *d))) return -ENOMEM;
	io = &d->io;
	io->private_data = d;
	d->card = d->timer = -1;
	if (card && (r = dl_hold(d, card)) < 0) {
		dl_close(io);
		return r;
	}
	io->version = SND_PCM_IOPLUG_VERSION;
	io->name = "dmix stand-in";
	io->mmap_rw = 1;
	io->callback = &DL_CALLBACK;
	if ((r = snd_pcm_ioplug_create(io, name, stream, mode)) < 0) {
		dl_close(io);
		return r;
	}
	if ((r = snd_pcm_ioplug_set_param_list(io, SND_PCM_IOPLUG_HW_ACCESS, 2, access)) < 0 ||
	    (r = snd_pcm_ioplug_set_param_list(io, SND_PCM_IOPLUG_HW_FORMAT, 1, format)) < 0 ||
	    (r = snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_CHANNELS, 2, 2)) < 0 ||
	    (r = snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_RATE, 48000, 48000)) < 0 ||
	    (r = snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_PERIOD_BYTES, 512 * 4, 512 * 4)) < 0 ||
	    (r = snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_BUFFER_BYTES, 1024 * 4, 2048 * 4)) < 0 ||
	    (r = snd_pcm_ioplug_set_param_minmax(io, SND_PCM_IOPLUG_HW_PERIODS, 2, 4)) < 0) {
		snd_pcm_ioplug_delete(io);
		return r;
	}
	*pcmp = io->pcm;
	return 0;
}

SND_PCM_PLUGIN_SYMBOL(dmixlike);
