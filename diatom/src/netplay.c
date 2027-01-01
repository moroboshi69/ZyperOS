/* SPDX-License-Identifier: GPL-3.0-only */
/* One match on two machines. The launcher owns pairing and transfer.
 * Only its local, private broker speaks to the remote device. */
#include "netplay.h"
#include "warmup.h"
#include "../../src/zypernet/zypernet.h"
#include "../../src/zypernet/n64.h"
#include "../../src/cableid.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

enum { SETUP_MS = 120000, PLAY_MS = 5000, INPUT_MS = 16 };
static int fd = -1, timeout = SETUP_MS;
static diatom_core *core;
static const volatile sig_atomic_t *stopping;
static zn_pad pads[ZN_PORTS];
static bool leaving, replaying, warming;
static uint32_t held;
static unsigned ticks;

static int64_t now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* Input remains live even when a peer stopped sending. Only the exit
 * decision uses extra polls. A frame's controller words never change. */
static bool stop_now(void)
{
	uint32_t home = DIATOM_BIT(DIATOM_BTN_MENU) | DIATOM_BIT(DIATOM_BTN_START);
	uint32_t down = diatom_env_input_state();
	held &= down;
	if (*stopping || diatom_port_should_quit() ||
	    diatom_net_home((down & ~held & home) == home))
		leaving = true;
	return leaving;
}

static bool transfer(const uint8_t *src, uint8_t *dst, size_t n)
{
	int64_t end = now_ms() + timeout;
	while (n && !*stopping) {
		int64_t left = end - now_ms();
		if (left <= 0) return false;
		ssize_t got = src ? send(fd, src, n, MSG_NOSIGNAL | MSG_DONTWAIT)
		                  : recv(fd, dst, n, MSG_DONTWAIT);
		if (got > 0) {
			n -= (size_t)got;
			if (src) src += got;
			else dst += got;
			continue;
		}
		if (!got) return false;
		if (errno == EINTR) continue;
		if (errno != EAGAIN && errno != EWOULDBLOCK) return false;
		struct pollfd p = { fd, src ? POLLOUT : POLLIN, 0 };
		int ready = poll(&p, 1, (int)(left > INPUT_MS ? INPUT_MS : left));
		if (ready < 0 && errno != EINTR) return false;
		if (!ready) {
			diatom_env_input_poll();
			if (stop_now()) return false;
		}
	}
	return !n;
}

static bool send_bytes(const void *p, size_t n) { return transfer(p, NULL, n); }
static bool recv_bytes(void *p, size_t n) { return transfer(NULL, p, n); }

static bool readable(size_t n)
{
	int bytes;
	return !ioctl(fd, FIONREAD, &bytes) && bytes >= 0 && (size_t)bytes >= n;
}

static bool connect_broker(const char *path)
{
	struct sockaddr_un address = { .sun_family = AF_UNIX };
	if (!*path || strlen(path) >= sizeof address.sun_path) return false;
	strcpy(address.sun_path, path);
	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	return fd >= 0 && !fcntl(fd, F_SETFD, FD_CLOEXEC) &&
	       !connect(fd, (struct sockaddr *)&address, sizeof address);
}

/* The DS transport preserves individual packets. This is a separate
 * client of the broker and does not enter the frame lockstep protocol. */
bool diatom_radio_attach(diatom_core *c, const char *path, unsigned seat)
{
	struct sockaddr_un addr = { .sun_family = AF_UNIX };
	struct stat st;
	if (!c || !c->zn_radio || !c->zn_radio_alive || seat > 1 || !path || *path != '/' ||
	    strlen(path) >= sizeof addr.sun_path) return false;
	strcpy(addr.sun_path, path);
	char *slash = strrchr(addr.sun_path, '/');
	*slash = 0;
	if (lstat(addr.sun_path, &st) || !S_ISDIR(st.st_mode) ||
	    st.st_uid != geteuid() || (st.st_mode & 077)) return false;
	*slash = '/';
	if (lstat(path, &st) || !S_ISSOCK(st.st_mode) ||
	    st.st_uid != geteuid() || (st.st_mode & 077)) return false;
	int radio = socket(AF_UNIX, SOCK_SEQPACKET, 0);
	if (radio < 0) return false;
	if (fcntl(radio, F_SETFD, FD_CLOEXEC) || fcntl(radio, F_SETFL, O_NONBLOCK) ||
	    connect(radio, (struct sockaddr *)&addr, sizeof addr) || !c->zn_radio(radio, seat)) {
		close(radio);
		return false;
	}
	return c->zn_radio_alive();
}

/* The core sees only the pad samples chosen by the frame synchronizer. This
 * includes repeated polls, individual bits, and corrected frames. */
static void no_poll(void) { }
static int16_t input(unsigned port, unsigned device, unsigned index, unsigned id)
{
	if (port >= ZN_PORTS) return 0;
	const zn_pad *p = &pads[port];
	if (device == RETRO_DEVICE_ANALOG && index <= RETRO_DEVICE_INDEX_ANALOG_RIGHT) {
		if (id == RETRO_DEVICE_ID_ANALOG_X) return index ? p->rx : p->x;
		if (id == RETRO_DEVICE_ID_ANALOG_Y) return index ? p->ry : p->y;
		return 0;
	}
	if (device != RETRO_DEVICE_JOYPAD || index) return 0;
	if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)p->buttons;
	return id < 16 && (p->buttons & (1u << id));
}

static void video(const void *data, unsigned w, unsigned h, size_t pitch)
{
	if (!replaying) diatom_on_video(data, w, h, pitch);
}

static size_t audio(const int16_t *data, size_t n)
{
	if (!replaying && !warming) diatom_on_audio_batch_store(data, n);
	return n;
}

static void sample(int16_t l, int16_t r) { audio((int16_t[]){ l, r }, 1); }

static bool run(const zn_pad inputs[ZN_PORTS], bool replay)
{
	memcpy(pads, inputs, sizeof pads);
	replaying = replay;
	core->run();
	if (!replay) ticks++;
	if (diatom_env_core_quit()) leaving = true;
	return !leaving;
}

/* Match the lab's RAM check. Serialized states may contain addresses.
 * They stay inside this process, and only rollback needs them. */
static bool digest(uint8_t out[32])
{
	uint8_t hash[64] = {0};
	for (int i = 0; i < 2; i++) {
		unsigned id = i ? RETRO_MEMORY_SAVE_RAM : RETRO_MEMORY_SYSTEM_RAM;
		size_t n = core->get_memory_size(id);
		if (i && !n) continue;
		const void *p = core->get_memory_data(id);
		if (!n || !p) return false;
		cableid_sha256(p, n, hash + 32 * i);
	}
	cableid_sha256(hash, sizeof hash, out);
	return true;
}

static int play(const zn_config *cfg, zn_session *session, long limit)
{
	struct retro_system_av_info av = {0};
	for (unsigned i = 0; i < ZN_PORTS; i++) core->set_controller_port_device(i, RETRO_DEVICE_JOYPAD);
	if (cfg->system == ZN_N64)
		for (unsigned i = ZN_PORTS; i < 4; i++) core->set_controller_port_device(i, RETRO_DEVICE_NONE);
	core->get_system_av_info(&av);
	if (!(av.timing.fps >= 1 && av.timing.fps <= 1000 &&
	      av.timing.sample_rate >= 0 && av.timing.sample_rate <= 384000) ||
	    !av.geometry.base_width || !av.geometry.base_height || diatom_hw_active()) return 4;
	diatom_net_display(core, &av);
	zn_core ops = { run, digest, cfg->mode == ZN_ROLLBACK ? core->serialize_size() : 0,
	                core->serialize, core->unserialize };
	enum zn_result r = zn_ready(session, &ops, (uint32_t)llround(av.timing.fps * 1000000));
	timeout = PLAY_MS;
	double period = 1000000.0 / av.timing.fps, next = 0;
	uint16_t allowed = zn_buttons(cfg->system);
	while (r == ZN_OK && !stop_now()) {
		if (limit && ticks >= (unsigned long)limit + WARMUP_FRAMES) {
			r = zn_finish(session);
			break;
		}
		warming = ticks < WARMUP_FRAMES;
		if (!warming) {
			double now = (double)diatom_port_now_us();
			if (next > now) diatom_port_sleep_us(next - now);
			else if (now - next > period) next = now;
			next += period;
		}
		diatom_env_frame_begin();
		diatom_env_suppress(held);
		zn_pad local = {0};
		local.buttons = cfg->system == ZN_N64
			? diatom_env_local_controls(&local.x, &local.y, &local.rx, &local.ry)
			: diatom_env_local_pad();
		local.buttons &= allowed;
		if (stop_now()) break;
		if (diatom_env_input_state() & DIATOM_BIT(DIATOM_BTN_MENU))
			local.buttons &= ~(1u << RETRO_DEVICE_ID_JOYPAD_START);
		r = zn_step_pad(session, warming ? (zn_pad){0} : local);
		if (r == ZN_OK) diatom_net_present();
	}
	diatom_port_audio_discard();
	if (leaving || *stopping) return 0;
	if (r != ZN_OK) {
		fprintf(stderr, "diatom: ZyperNet %s at tick %u\n", zn_message(r), ticks);
		return r == ZN_IO ? 5 : r == ZN_CORE_ERROR ? 4 : 6;
	}
	printf("diatom: ZyperNet ticks=%u corrections=%u\n", ticks, zn_corrections(session));
	return 0;
}

/* Keep one read-only mapping of the agreed cartridge until unload. For
 * FCEUmm on Linux use that same open file, including if the broker exits. */
static void *map_file(int file, size_t max, size_t *n)
{
	struct stat st;
	if (file < 0 || fstat(file, &st) || !S_ISREG(st.st_mode) ||
	    st.st_size <= 0 || (uint64_t)st.st_size > max) return MAP_FAILED;
	*n = (size_t)st.st_size;
	return mmap(NULL, *n, PROT_READ, MAP_PRIVATE, file, 0);
}

int diatom_netplay(char **args, const char *library, const char *path, long limit,
                   diatom_policy *policy, diatom_port_caps *caps, const volatile sig_atomic_t *stop)
{
	zn_config cfg = {0};
	struct retro_system_info info = {0};
	struct retro_game_info game = {0};
	zn_session *session = NULL;
	const zn_link link = { send_bytes, recv_bytes, readable, NULL };
	zn_rom agreed;
	char dir[] = "/tmp/diatom-net-XXXXXX", resolved[PATH_MAX], content[PATH_MAX], profile[128];
	size_t n = 0, size = 0;
	int rc = 4;
	stopping = stop;
	if (strcmp(args[0], "host") && strcmp(args[0], "join")) return 4;
	cfg.host = !strcmp(args[0], "host");
	cfg.system = !strcmp(args[1], "nes") ? ZN_NES : !strcmp(args[1], "snes") ? ZN_SNES :
	             !strcmp(args[1], "gba") ? ZN_GBA : !strcmp(args[1], "gb") ? ZN_GB :
	             !strcmp(args[1], "gbc") ? ZN_GBC : !strcmp(args[1], "n64") ? ZN_N64 : 0;
	bool n64 = cfg.system == ZN_N64;
	bool linked = cfg.system == ZN_GBA || cfg.system == ZN_GB || cfg.system == ZN_GBC;
	cfg.mode = !strcmp(args[2], "delay") ? ZN_DELAY : !strcmp(args[2], "rollback") ? ZN_ROLLBACK : 0;
	if (!cfg.system || !cfg.mode || ((linked || n64) && cfg.mode != ZN_DELAY) ||
	    !library || !path || !realpath(library, resolved) || !realpath(path, content)) return 4;
	int binary = open(resolved, O_RDONLY | O_CLOEXEC);
	void *image = map_file(binary, 64 * 1024 * 1024, &size);
	if (binary >= 0) close(binary);
	if (image == MAP_FAILED) return 4;
	cableid_sha256(image, size, cfg.core);
	munmap(image, size);
	snprintf(profile, sizeof profile, "diatom-zn-1 %s joypad joypad cold %d %ld",
	         n64 ? "angrylion-cxd4-1" : "defaults", WARMUP_FRAMES, limit);
	cableid_sha256(profile, strlen(profile), cfg.settings);
	int file = open(content, O_RDONLY | O_CLOEXEC);
	void *bytes = map_file(file, zn_rom_limit(cfg.system), &n);
	if (bytes == MAP_FAILED || (n64 && !zn_n64_valid(bytes, n))) goto out;
	diatom_env_input_poll();
	held = diatom_env_input_state();
	if (!connect_broker(args[3])) { rc = 5; goto out; }
	enum zn_result r = zn_open(&session, &link, &cfg, (zn_rom){ bytes, n }, &agreed);
	if (r != ZN_OK) {
		fprintf(stderr, "diatom: ZyperNet %s during setup\n", zn_message(r));
		rc = r == ZN_IO ? 5 : 6;
		goto out;
	}
	if (!mkdtemp(dir)) goto out;
	policy->save_dir = policy->system_dir = dir;
	if (chdir(dir) || !(core = diatom_core_resident(resolved))) goto clean;
	core->get_system_info(&info);
	const char *expected = n64 ? "ParaLLEl N64" :
	                       cfg.system == ZN_NES ? "FCEUmm" : cfg.system == ZN_SNES ? "Snes9x 2010" : "mGBA ZyperNet";
	if (!info.library_name || strcmp(info.library_name, expected)) goto clean;
	diatom_env_bind(core, policy, caps);
	if (n64) {
		if (!diatom_input_set_map(ZN_N64_MAP)) goto clean;
		diatom_input_set_stick(true);
#define OPTION(key, value) if (!diatom_options_set(key, value)) goto clean;
		ZN_N64_OPTIONS(OPTION)
#undef OPTION
	}
	core->set_video_refresh(video);
	core->set_audio_sample_batch(audio);
	core->set_audio_sample(sample);
	core->set_input_poll(no_poll);
	core->set_input_state(input);
	game.path = content;
	if (info.need_fullpath) {
#ifdef __linux__
		snprintf(content, sizeof content, "/proc/self/fd/%d", file);
#endif
	} else {
		game.data = agreed.data;
		game.size = agreed.size;
	}
	if (linked) game.meta = cfg.host ? "zypernet:1" : "zypernet:2";
	if (!diatom_core_start_verified(core, &game)) goto clean;
	rc = play(&cfg, session, limit);
	diatom_core_stop(core);
clean:
	if (chdir("/") || rmdir(dir)) {
		perror("diatom: ZyperNet private directory");
		if (!rc) rc = 4;
	}
out:
	zn_close(session);
	if (fd >= 0) close(fd);
	if (bytes != MAP_FAILED) munmap(bytes, n);
	if (file >= 0) close(file);
	return leaving || *stopping ? 0 : rc;
}
