/* SPDX-License-Identifier: MPL-2.0 */
/* The guest players' share: see guest.h, and gameshare.h for the file. */
#include "guest.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "diatom.h"
#include "pixrow.h"

/* Five of ZyperNet's beats missed */
#define GUEST_BEAT_MS 500u

static char     g_path[512];
static void    *g_base;        /* the mapping, NULL while off */
static char     g_id[ZN_SHARE_ID + 1];
static uint32_t g_beat;        /* the beat as last seen */
static unsigned g_beat_ms;     /* and when it last changed */
static bool     g_beat_seen;   /* it has changed since the file was made */
/* The header's, kept here too: ZyperNet writes the same page, and what a guest
 * may press is Diatom's to say, never a word ZyperNet could have changed */
static uint32_t g_buttons;
static unsigned g_players;
static bool g_hardware, g_stream;
static uint32_t g_stick[ZN_SHARE_GUESTS];

void guest_hardware(bool active) { g_hardware = active; }

static uint32_t interval(void *target)
{
	zn_share_head *hd = target;

	if (!(__atomic_load_n(&hd->demand, __ATOMIC_ACQUIRE) & ZN_SHARE_VIDEO)) return UINT32_MAX;
	return __atomic_load_n(&hd->video_interval_us, __ATOMIC_RELAXED);
}

/* One producer only. The worker writes straight into the next seqlocked
 * slot. Nothing goes through the emulator's own video callback. */
static void game_picture(void *target, const uint8_t *rgba, int w, int h)
{
	zn_share_head *hd = target;

	if (!rgba) {
		__atomic_store_n(&hd->flags, ZN_SHARE_NO_PICTURE, __ATOMIC_RELEASE);
		return;
	}
	if (interval(target) == UINT32_MAX) return;
	const int s = zn_share_begin(hd);
	uint32_t *out = (uint32_t *)(void *)zn_share_slot_data(hd, s);
	for (int y = 0; y < h; y++)
		pixrow_8888_rgba(out + y * w, rgba + y * w * 4, w);
	zn_share_commit(hd, s, (unsigned)w, (unsigned)h);
}

uint32_t guest_stick(unsigned k) { return g_base && k < ZN_SHARE_GUESTS ? g_stick[k] : 0; }

static void fail(const char *what)
{
	char msg[640];

	snprintf(msg, sizeof msg, "guest: %s %s: %s", what, g_path, strerror(errno));
	diatom_port_log(DIATOM_LOG_WARN, msg);
}

/* The file at the share's size, its pages taken now. ftruncate alone makes
 * a sparse file: on a /tmp with no page left, the first frame written into
 * the mapping is a SIGBUS on the game's thread, and the game crashes. Taken
 * here, a full /tmp is a refusal instead (GUEST on=0). posix_fallocate is
 * the devices' (Linux); macOS, the desktop build, has none and keeps
 * ftruncate, as does a file system that cannot take the call at all. */
static bool size_share(int fd)
{
#if defined(__linux__)
	int r = posix_fallocate(fd, 0, ZN_SHARE_SIZE);

	if (r == 0) return true;
	if (r != EOPNOTSUPP && r != EINVAL) {
		errno = r;
		fail("posix_fallocate");
		return false;
	}
#endif
	if (ftruncate(fd, ZN_SHARE_SIZE) != 0) {
		fail("ftruncate");
		return false;
	}
	return true;
}

bool guest_set(bool on, const char *id, uint32_t buttons, long players)
{
	zn_share_head *hd;
	void *base;
	int fd;

	if (on && (!id || strlen(id) != ZN_SHARE_ID)) return false;
	if (on && g_base && !strcmp(id, g_id)) return true;
	if (g_base) {
		hd = g_base;
		if (g_stream) {
			diatom_port_gpu_stream(NULL);
			g_stream = false;
		}
		/* Not a game's any more, for a server that still has it mapped */
		__atomic_store_n(&hd->magic, 0u, __ATOMIC_RELEASE);
		/* Off before the mapping goes: a crash signal in between runs
		 * guest_abandon, which writes through g_base */
		g_base = NULL;
		__atomic_signal_fence(__ATOMIC_SEQ_CST);
		munmap(hd, ZN_SHARE_SIZE);
		unlink(g_path);
		g_id[0] = '\0';
	}
	if (!on) return true;

	/* Read once, here, so the off removes the file the on made. Another
	 * path in the desktop build only, so a test never meets a real share;
	 * a device build has ZN_SHARE_PATH alone, where ZyperNet looks. */
	{
		const char *p = NULL;
#ifdef DIATOM_GUEST_SHARE_ENV
		p = getenv("DIATOM_GUEST_SHARE");
#endif
		snprintf(g_path, sizeof g_path, "%s", p && *p ? p : ZN_SHARE_PATH);
	}
	/* A new file, never one a Diatom that died left behind: it would hold
	 * that game's magic and frames before this one's. O_EXCL, so a name
	 * someone else made again in between is not written through. */
	unlink(g_path);
	fd = open(g_path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
	if (fd < 0) { fail("open"); return false; }
	if (!size_share(fd)) {
		close(fd);
		unlink(g_path);
		return false;
	}
	base = mmap(NULL, ZN_SHARE_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	close(fd);
	if (base == MAP_FAILED) {
		fail("mmap");
		unlink(g_path);
		return false;
	}

	/* The file is zeros: no frame yet, no pad, no beat. The session, the
	 * system's buttons and players, the version, then the magic with a release, so a
	 * reader that sees the magic sees a file it can use (gameshare.h). */
	hd = base;
	g_buttons = zn_share_buttons(buttons);
	g_players = g_buttons == ZN_SHARE_N64 ? 2 : zn_share_players(players);
	memset(g_stick, 0, sizeof g_stick);
	if (g_buttons == ZN_SHARE_N64 && g_hardware) {
		const diatom_gpu_stream stream = { hd, ZN_SHARE_MAX_W, ZN_SHARE_MAX_H, interval, game_picture };
		g_stream = diatom_port_gpu_stream(&stream);
		if (!g_stream) hd->flags = ZN_SHARE_NO_PICTURE;
	}
	memcpy(hd->id, id, sizeof hd->id);
	memcpy(g_id, id, sizeof g_id);
	__atomic_store_n(&hd->buttons, g_buttons, __ATOMIC_RELAXED);
	__atomic_store_n(&hd->players, g_players, __ATOMIC_RELAXED);
	__atomic_store_n(&hd->version, ZN_SHARE_VERSION, __ATOMIC_RELAXED);
	__atomic_store_n(&hd->magic, ZN_SHARE_MAGIC, __ATOMIC_RELEASE);
	g_beat = 0;
	g_beat_seen = false;
	g_base = base;
	return true;
}

bool guest_on(void) { return g_base != NULL; }
const char *guest_id(void) { return g_id; }
uint32_t guest_buttons(void) { return g_buttons; }
unsigned guest_players(void) { return g_players; }

void guest_frame(const void *data, unsigned w, unsigned h, size_t pitch, int fmt)
{
	if (!g_base || g_stream || !data || data == RETRO_HW_FRAME_BUFFER_VALID) return;
	/* Keep the latest picture even when all guests switch theirs off.
	 * A paused game has no next frame for a guest that switches back. */
	zn_share_write(g_base, data, w, h, pitch, fmt);
}

/* The game's sound for a guest: into the share's ring as it is made, a copy
 * and nothing else, and only while a guest listens. The rate is the core's, said once a game. */
static uint32_t g_sound_rate;

void guest_sound_rate(unsigned rate) { g_sound_rate = rate; }

void guest_sound(const int16_t *stereo, size_t frames)
{
	void *base = g_base;

	if (!base || !g_sound_rate) return;
	uint32_t demand = __atomic_load_n(&((zn_share_head *)base)->demand, __ATOMIC_ACQUIRE);
	if (!(demand & ZN_SHARE_AUDIO)) return;
	zn_share_sound_write(base, stereo, frames, g_sound_rate);
}

void guest_pads(unsigned now_ms, uint32_t pads[ZN_SHARE_GUESTS])
{
	zn_share_head *hd = g_base;
	uint32_t beat;
	bool live;

	if (hd) {
		beat = __atomic_load_n(&hd->beat, __ATOMIC_ACQUIRE);
		if (beat != g_beat) {
			g_beat = beat;
			g_beat_ms = now_ms;
			g_beat_seen = true;
		}
	}
	/* One beat for every guest: it says ZyperNet is there, not any one of them */
	live = hd && g_beat_seen && now_ms - g_beat_ms < GUEST_BEAT_MS;
	for (unsigned k = 0; k < ZN_SHARE_GUESTS; k++) {
		bool active = live && k + 1 < g_players;
		pads[k] = active ? zn_share_pad_take(hd, k) & g_buttons : 0;
		g_stick[k] = active && g_buttons == ZN_SHARE_N64
		           ? __atomic_load_n(&hd->stick[k], __ATOMIC_RELAXED) : 0;
	}
}

void guest_abandon(void)
{
	zn_share_head *hd = g_base;

	if (!hd) return;
	/* A store and unlink(), both a signal handler's to make */
	__atomic_store_n(&hd->magic, 0u, __ATOMIC_RELEASE);
	unlink(g_path);
}
