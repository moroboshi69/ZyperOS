/* SPDX-License-Identifier: GPL-3.0-only */
/* Two independent libretro processes. This developer tool has no launcher,
 * library scanning, resume files, cheats, achievements or save writes. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#ifdef __linux__
#include <sys/mman.h>
#endif
#include "zypernet.h"
#include "n64.h"
#include "cableid.h"
#include "diatom.h"
#include "peer.h"
#ifdef ZN_SDL
#include "play.h"
#endif

#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define FUNCTIONS(X) X(init) X(deinit) X(load_game) X(unload_game) X(run) \
	X(serialize_size) X(serialize) X(unserialize) X(get_memory_size) X(get_memory_data) \
	X(set_environment) X(set_video_refresh) X(set_audio_sample) X(set_audio_sample_batch) \
	X(set_input_poll) X(set_input_state) X(set_controller_port_device) X(get_system_av_info) \
	X(get_system_info) X(api_version)

static struct {
#define DECLARE(f) __typeof__(&retro_##f) f;
	FUNCTIONS(DECLARE)
#undef DECLARE
} core;
static zn_pad pads[ZN_PORTS];
static bool n64, pictured;
static bool replaying, live, quit;
static unsigned format = RETRO_PIXEL_FORMAT_0RGB1555;
static uint32_t ticks, checks;
static bool measuring;
static const char *local_name;
static size_t input_bytes;
static uint8_t last_hash[32];
static char folder[PATH_MAX] = "/tmp/zypernet-XXXXXX";

static bool environment(unsigned cmd, void *data)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		struct retro_variable *v = data;
		if (!n64 || !v || !v->key) return false;
#define OPTION(key_, value_) if (!strcmp(v->key, key_)) { v->value = value_; return true; }
		ZN_N64_OPTIONS(OPTION)
#undef OPTION
		v->value = NULL;
		return false;
	}
	case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return true;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)data = true; return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		format = *(enum retro_pixel_format *)data;
		return format <= RETRO_PIXEL_FORMAT_RGB565;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = folder; return true;
	case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE: *(int *)data = 3; return true;
	case RETRO_ENVIRONMENT_SHUTDOWN: quit = true; return true;
	default: return false;
	}
}

static void video(const void *data, unsigned w, unsigned h, size_t pitch)
{
	if (n64 && data) {
		if (data == RETRO_HW_FRAME_BUFFER_VALID || !w || !h || pitch < w * 4u) quit = true;
		else pictured = true;
	}
#ifdef ZN_SDL
	if (live && !replaying && data) play_video(data, w, h, pitch, format);
#else
	(void)data; (void)w; (void)h; (void)pitch;
#endif
}

static size_t audio(const int16_t *data, size_t frames)
{
#ifdef ZN_SDL
	if (live && !replaying && data) play_audio(data, frames);
#else
	(void)data;
#endif
	return frames;
}

static void sample(int16_t l, int16_t r) { audio((int16_t[]){ l, r }, 1); }
static void poll_input(void) { } /* repeated polls see the same two complete pads */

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

static bool run(const zn_pad inputs[ZN_PORTS], bool replay)
{
	memcpy(pads, inputs, sizeof pads);
	replaying = replay;
	core.run();
	if (!replay) ticks++;
	return !quit;
}

/* The test cartridges write both ports into the first page of system RAM.
 * Vary each separately. Observe stable holds, well after the input delay. */
static zn_pad script(unsigned port, uint32_t frame)
{
	static const uint16_t holds[][2] = { { 4, 8 }, { 4, 0 }, { 0, 8 } };
	if (frame < ZN_WINDOW) return (zn_pad){0};
	unsigned phase = frame / ZN_INTERVAL % 3;
	if (n64) {
		/* A+Z and B+Z with opposite C diagonals. Then separately
		 * exercise the C modifier and negative stick deflections. */
		static const zn_pad sample[][2] = {
			{ { 0x1001, 32767, 0, -32767, 32767 }, { 0x1002, 0, 32767, 32767, -32767 } },
			{ { 0x2300, -32767, 0, 0, 0 }, {0} },
			{ {0}, { 0x2003, 0, -32767, 0, 0 } },
		};
		return sample[phase][port];
	}
	return (zn_pad){ .buttons = holds[phase][port] };
}

static bool digest(uint8_t out[32])
{
	uint8_t hashes[64] = {0};
	for (int i = 0; i < 2; i++) {
		unsigned id = i ? RETRO_MEMORY_SAVE_RAM : RETRO_MEMORY_SYSTEM_RAM;
		size_t n = core.get_memory_size(id);
		const uint8_t *p = core.get_memory_data(id);
		if (i && !n) continue;
		if (!n || !p) return false;
		if (!live && !i && ticks && ticks % ZN_INTERVAL == 0) {
			if (n < (n64 ? 24u : 0x15u)) return false;
			if (n64) {
				/* ParallelN64 stores each 32-bit MIPS word in host byte
				 * order. These are the cartridge's two real PIF replies. */
				static const uint32_t expected[][2] = {
					{ 0xa0065000, 0x600900b0 }, { 0x0009b000, 0 }, { 0, 0x00060050 }
				};
				if (!pictured || memcmp(p + 16, expected[(ticks - 1) / ZN_INTERVAL % 3], 8)) {
					fprintf(stderr, "tick %u: N64 picture or controller response differs\n", ticks);
					return false;
				}
			} else {
				for (unsigned j = 0; j < ZN_PORTS; j++) {
					unsigned got = p[16 + j * 2] | (unsigned)p[17 + j * 2] << 8;
					unsigned expected = script(j, ticks - 1).buttons;
					if (got != expected) {
						fprintf(stderr, "tick %u P%u read %x, expected %x\n", ticks, j + 1, got, expected);
						return false;
					}
				}
			}
		}
		cableid_sha256(p, n, hashes + 32 * i);
	}
	cableid_sha256(hashes, sizeof hashes, out);
	memcpy(last_hash, out, sizeof last_hash);
	return true;
}

static void print_hash(FILE *f, const uint8_t *hash)
{
	for (unsigned i = 0; i < 32; i++) fprintf(f, "%02x", hash[i]);
}

static bool approve(bool host, size_t n, const uint8_t hash[32])
{
	char reply[16];
	if (host) {
		fprintf(stderr, "Local game ");
		for (const unsigned char *p = (const unsigned char *)local_name; *p; p++)
			fputc(*p < 32 || *p == 127 ? '?' : *p, stderr);
		fputc('\n', stderr);
	}
	fprintf(stderr, "SHA-256 ");
	print_hash(stderr, hash);
	fprintf(stderr, "\n%s %zu ROM bytes for this game only? Type yes to approve.\n",
	        host ? "Send" : "Receive", n);
	return fgets(reply, sizeof reply, stdin) && !strcmp(reply, "yes\n");
}

static bool send_bytes(const void *data, size_t n)
{
	if (!peer_send(data, n)) return false;
	size_t input_len = n64 ? 16 : 8;
	if (measuring && (n == input_len || n == input_len + 32)) {
		input_bytes += input_len;
		if (n == input_len + 32) checks++;
	}
	if (measuring && n == 37) checks++; /* final check */
	return true;
}

static void *read_file(const char *path, size_t max, size_t *size)
{
	FILE *f = fopen(path, "rb");
	struct stat st;
	void *bytes = NULL;
	if (!f) return NULL;
	if (!fstat(fileno(f), &st) && S_ISREG(st.st_mode) && st.st_size > 0 && (uint64_t)st.st_size <= max) {
		*size = (size_t)st.st_size;
		bytes = malloc(*size);
		if (bytes && fread(bytes, 1, *size, f) != *size) {
			free(bytes);
			bytes = NULL;
		}
	}
	fclose(f);
	return bytes;
}

/* FCEUmm needs a file path. Give Linux an anonymous RAM file and keep
 * the fallback inside the process's empty, private working directory. */
static bool load_rom(struct retro_game_info game, bool path_only)
{
	if (!path_only) return core.load_game(&game);
#ifdef __linux__
	char path[64];
	int fd = memfd_create(game.path, MFD_CLOEXEC);
	if (fd < 0) return false;
	FILE *file = fdopen(fd, "wb");
	if (!file) { close(fd); return false; }
	snprintf(path, sizeof path, "/proc/self/fd/%d", fd);
	game.path = path;
#else
	FILE *file = fopen(game.path, "wbx");
	if (!file) return false;
#endif
	bool written = fwrite(game.data, 1, game.size, file) == game.size && !fflush(file);
	game.data = NULL;
	game.size = 0;
	bool loaded = written && core.load_game(&game);
	bool clean = fclose(file) == 0;
#ifndef __linux__
	if (unlink(game.path)) clean = false;
#endif
	if (loaded && !clean) core.unload_game();
	return loaded && clean;
}

static bool start(void *so, zn_rom game, enum zn_system system, struct retro_system_av_info *av)
{
#define LOAD(f) if (!(core.f = (__typeof__(core.f))dlsym(so, "retro_" #f))) return false;
	FUNCTIONS(LOAD)
#undef LOAD
	if (core.api_version() != RETRO_API_VERSION) return false;
	struct retro_system_info info = {0};
	core.get_system_info(&info);
	if (!info.library_name ||
	    strcmp(info.library_name, n64 ? "ParaLLEl N64" : system == ZN_NES ? "FCEUmm" : "Snes9x 2010")) {
		fprintf(stderr, "Unsupported core %s\n", info.library_name ? info.library_name : "?");
		return false;
	}
	core.set_environment(environment);
	core.set_video_refresh(video);
	core.set_audio_sample(sample);
	core.set_audio_sample_batch(audio);
	core.set_input_poll(poll_input);
	core.set_input_state(input);
	core.init();
	struct retro_game_info rom = {
		.path = n64 ? "game.z64" : system == ZN_NES ? "game.nes" : "game.sfc", .data = game.data, .size = game.size
	};
	if (!load_rom(rom, info.need_fullpath)) {
		core.deinit();
		return false;
	}
	for (unsigned i = 0; i < ZN_PORTS; i++) core.set_controller_port_device(i, RETRO_DEVICE_JOYPAD);
	if (n64) for (unsigned i = ZN_PORTS; i < 4; i++) core.set_controller_port_device(i, RETRO_DEVICE_NONE);
	core.get_system_av_info(av);
	return true;
}

/* Only the local player supplies a path. For a ZIP use Diatom's member
 * selection, never send the container or extract a peer-supplied archive. */
static void *read_rom(const char *path, enum zn_system system, size_t *size)
{
	char member[512];
	void *data = NULL;
	if (diatom_zip_is(path)) {
		if (!diatom_zip_load(path, &data, size, member, sizeof member)) return NULL;
		path = member;
	} else data = read_file(path, zn_rom_limit(system), size);
	if (!data) return NULL;
	const char *ext = strrchr(path, '.');
	bool cartridge = n64
		? ext && (!strcasecmp(ext, ".z64") || !strcasecmp(ext, ".n64") || !strcasecmp(ext, ".v64")) &&
		  zn_n64_normalize(data, *size)
		: system == ZN_NES
		? ext && !strcasecmp(ext, ".nes") && *size >= 16 && !memcmp(data, "NES\x1a", 4)
		: ext && (!strcasecmp(ext, ".sfc") || !strcasecmp(ext, ".smc")) && *size >= 32768;
	if (!cartridge || *size > zn_rom_limit(system)) {
		free(data);
		return NULL;
	}
	return data;
}

static bool number(const char *word, uint32_t *out)
{
	char *end;
	errno = 0;
	unsigned long value = strtoul(word, &end, 10);
	if (errno || *word < '0' || *word > '9' || *end || value > UINT32_MAX) return false;
	*out = (uint32_t)value;
	return true;
}

int main(int argc, char **argv)
{
	zn_config cfg = {0};
	uint32_t port, frames = 0;
	if (argc != 12 || (strcmp(argv[1], "host") && strcmp(argv[1], "join")) ||
	    !number(argv[3], &port) || port > 65535 ||
	    (strcmp(argv[7], "nes") && strcmp(argv[7], "snes") && strcmp(argv[7], "n64")) ||
	    (strcmp(argv[10], "delay") && strcmp(argv[10], "rollback")) ||
	    (strcmp(argv[11], "play") && strcmp(argv[11], "smoke") &&
	     (!number(argv[11], &frames) || !frames))) {
		fprintf(stderr, "usage: %s host|join IP PORT CERT KEY PEER_CERT nes|snes|n64 CORE ROM|- delay|rollback play|smoke|PROBE_FRAMES\n", argv[0]);
		return 2;
	}
	live = !frames;
	if (!strcmp(argv[11], "smoke")) {
		frames = 65;
		if (setenv("SDL_AUDIODRIVER", "dummy", 1) || setenv("SDL_AUDIO_DRIVER", "dummy", 1)) return 2;
	}
#ifndef ZN_SDL
	if (live) { fprintf(stderr, "Live play needs the SDL build.\n"); return 2; }
#endif
	cfg.host = !strcmp(argv[1], "host");
	n64 = !strcmp(argv[7], "n64");
	cfg.system = n64 ? ZN_N64 : !strcmp(argv[7], "nes") ? ZN_NES : ZN_SNES;
	cfg.mode = !strcmp(argv[10], "delay") ? ZN_DELAY : ZN_ROLLBACK;
	if (n64 && cfg.mode != ZN_DELAY) return 2;
	/* The probe intentionally leaves two inputs in flight on both peers
	 * even when the loopback could already deliver them. */
	zn_link link = { send_bytes, peer_recv, live ? peer_readable : NULL, approve };
	zn_session *s = NULL;
	zn_rom local = {0}, game;
	void *so = NULL, *bytes = NULL;
	bool started = false, private_dir = false;
	enum zn_result r = ZN_CORE_ERROR;
	size_t size;
	char core_path[PATH_MAX];
	if (!realpath(argv[8], core_path)) goto done;
	void *image = read_file(core_path, 64 * 1024 * 1024, &size);
	if (!image) goto done;
	cableid_sha256(image, size, cfg.core);
	free(image);
	char settings[128];
	int count = snprintf(settings, sizeof settings, "zn-lab-1 %s joypad joypad cold %u %u",
	                     n64 ? "angrylion-cxd4-2" : "defaults", (unsigned)live, frames);
	cableid_sha256(settings, (size_t)count, cfg.settings);
	local_name = argv[9];
	if (strcmp(local_name, "-")) {
		bytes = read_rom(argv[9], cfg.system, &local.size);
		if (!bytes) { r = ZN_BAD_ROM; goto done; }
		local.data = bytes;
	}
	if (!(so = dlopen(core_path, RTLD_NOW | RTLD_LOCAL))) {
		fprintf(stderr, "%s\n", dlerror());
		goto done;
	}
	if (!peer_open(cfg.host, argv[2], port, argv[4], argv[5], argv[6])) { r = ZN_IO; goto done; }
	r = zn_open(&s, &link, &cfg, local, &game);
	if (r != ZN_OK) goto done;
	r = ZN_CORE_ERROR;
	if (n64 && !zn_n64_valid(game.data, game.size)) { r = ZN_BAD_ROM; goto done; }
	if (!mkdtemp(folder)) goto done;
	private_dir = true;
	if (chdir(folder)) goto done;
	struct retro_system_av_info av = {0};
	if (!start(so, game, cfg.system, &av)) goto done;
	started = true;
	if (!(av.timing.fps > 0 && av.timing.fps < 1000)) goto done;
#ifdef ZN_SDL
	if (live && !play_open(av.timing.fps, av.timing.sample_rate, frames != 0)) goto done;
#endif
	zn_core ops = { run, digest, cfg.mode == ZN_ROLLBACK ? core.serialize_size() : 0, core.serialize, core.unserialize };
	r = zn_ready(s, &ops, (uint32_t)llround(av.timing.fps * 1000000));
	if (r != ZN_OK) goto done;
	if (!peer_play()) { r = ZN_IO; goto done; }
	measuring = true;
	while (!frames || ticks < frames) {
		zn_pad local_pad = script(!cfg.host, ticks + (cfg.mode == ZN_DELAY ? ZN_WINDOW : 0));
#ifdef ZN_SDL
		if (live) {
			int result = play_pad(&local_pad, n64);
			if (result < 0) r = ZN_CORE_ERROR;
			if (result <= 0) goto done;
		}
#endif
		local_pad.buttons &= zn_buttons(cfg.system);
		r = zn_step_pad(s, local_pad);
		if (r != ZN_OK) goto done;
	}
	r = zn_finish(s);
	if (r == ZN_OK) {
		printf("ticks=%u checks=%u corrections=%u input_bytes=%zu hash=", ticks, checks,
		       zn_corrections(s), input_bytes);
		print_hash(stdout, last_hash);
		puts("");
	}
done:
	if (r != ZN_OK) fprintf(stderr, "ZyperNet: %s at tick %u\n", zn_message(r), ticks);
	peer_close();
	if (started) { core.unload_game(); core.deinit(); }
#ifdef ZN_SDL
	if (live) play_close();
#endif
	if (so) dlclose(so);
	zn_close(s);
	free(bytes);
	if (private_dir && (chdir("/") || rmdir(folder))) {
		perror(folder);
		return 1;
	}
	return r == ZN_OK ? 0 : 1;
}
