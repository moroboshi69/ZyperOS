/* SPDX-License-Identifier: GPL-3.0-only */
/* Two mGBA boards and one native SIO cable per peer. Every retro_run
 * consumes the same two masks in the same order. Only presentation depends
 * on the local seat. Nothing opens a ROM or a save by name. */
#include "libretro.h"
#include "libretro-audio.h"

#include <strings.h>
#include <mgba/core/core.h>
#include <mgba/core/log.h>
#include <mgba/internal/sm83/sm83.h>
#include <mgba/gb/core.h>
#include <mgba/internal/gb/gb.h>
#include <mgba/internal/gb/sio/lockstep.h>
#include <mgba/gba/core.h>
#include <mgba/gba/interface.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/sio/lockstep.h>
#include <mgba-util/audio-buffer.h>
#include <mgba-util/vfs.h>

enum { WIDTH = 240, HEIGHT = 160, RAM = GBA_SIZE_EWRAM + GBA_SIZE_IWRAM };

typedef struct {
	struct mLockstepUser user;
	struct GBASIOLockstepDriver driver;
	struct GBSIOLockstepNode node;
	struct LibretroAudioConverter converter;
	struct mCore *core;
	bool asleep;
	uint8_t *rom;
	uint8_t save[GBA_SIZE_FLASH1M];
	mColor pixels[WIDTH * HEIGHT];
} console;

static struct {
	console board[2];
	struct GBASIOLockstepCoordinator cable;
	struct GBSIOLockstep serial;
	void (*guest_audio)(const int16_t *, size_t);
	unsigned seat, width, height;
	bool gb;
	uint32_t gb_until;
	uint8_t ram[2 * RAM];
	bool active;
} pair;

static retro_environment_t env;
static retro_video_refresh_t video;
static retro_audio_sample_batch_t audio;
static retro_input_poll_t poll_pad;
static retro_input_state_t button;

void retro_set_environment(retro_environment_t cb) { env = cb; }
void retro_set_video_refresh(retro_video_refresh_t cb) { video = cb; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio = cb; }
void retro_set_audio_sample(retro_audio_sample_t cb) { (void)cb; }
void retro_set_input_poll(retro_input_poll_t cb) { poll_pad = cb; }
void retro_set_input_state(retro_input_state_t cb) { button = cb; }
void retro_set_controller_port_device(unsigned port, unsigned device) { (void)port; (void)device; }
unsigned retro_api_version(void) { return RETRO_API_VERSION; }
unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }

void retro_get_system_info(struct retro_system_info *info)
{
	*info = (struct retro_system_info){
		.library_name = "mGBA ZyperNet", .library_version = "2-e31759b",
		.valid_extensions = "gb|dmg|gbc|cgb|gba|agb"
	};
}

void retro_get_system_av_info(struct retro_system_av_info *info)
{
	unsigned w = pair.active ? pair.width : WIDTH;
	unsigned h = pair.active ? pair.height : HEIGHT;
	*info = (struct retro_system_av_info){
		.geometry = { w, h, WIDTH, HEIGHT, (float)w / h },
		.timing = { 16777216.0 / VIDEO_TOTAL_LENGTH, GBA_OUTPUT_RATE }
	};
}

static void sleep_board(struct mLockstepUser *u) { ((console *)u)->asleep = true; }
static void wake_board(struct mLockstepUser *u) { ((console *)u)->asleep = false; }
static int player(struct mLockstepUser *u) { return u == &pair.board[1].user; }

/* GB clock ownership follows the cartridge's SC writes. The lockstep
 * driver's node IDs swap with it, but the input and screen ports never do.
 * These callbacks implement mLockstep's cycle credit on this one thread. */
static console *gb_player(int id)
{
	return pair.serial.players[id] == &pair.board[0].node ? &pair.board[0] : &pair.board[1];
}

static bool gb_wait(struct mLockstep *link, unsigned mask)
{
	(void)link;
	(void)mask; /* exactly one other console */
	gb_player(0)->asleep = true;
	return true;
}

static bool gb_signal(struct mLockstep *link, unsigned mask)
{
	(void)link;
	(void)mask;
	gb_player(0)->asleep = false;
	return true;
}

/* Both CPUs run on this thread. Their clocks give the exact cycle credit.
 * Accumulating both idle grants would count the same time twice and make
 * the boards drift apart on each change of serial clock ownership. */
static int32_t gb_credit(void)
{
	uint32_t master = mTimingCurrentTime(gb_player(0)->core->timing);
	uint32_t other = mTimingCurrentTime(gb_player(1)->core->timing);
	return (int32_t)(master - other);
}

static void gb_post(struct mLockstep *link, int id, int32_t cycles)
{
	(void)link;
	(void)cycles;
	if (!id) gb_player(1)->asleep = false;
}

static int32_t gb_spend(struct mLockstep *link, int id, int32_t cycles)
{
	(void)link;
	(void)cycles;
	int32_t left = gb_credit();
	if (left <= 0) gb_player(id)->asleep = true;
	return left > 0 ? left : 0;
}

static int32_t gb_remaining(struct mLockstep *link, int id)
{
	(void)link;
	/* mGBA tests this amount before charging the current event. */
	return gb_credit() + gb_player(id)->node.eventDiff;
}

static void gb_end(struct mLockstep *link, int id)
{
	/* Both boards always stop together. */
	(void)link;
	(void)id;
}

static void gb_link(void)
{
	struct mLockstep *l = &pair.serial.d;
	mLockstepInit(l);
	GBSIOLockstepInit(&pair.serial);
	l->signal = gb_signal;
	l->wait = gb_wait;
	l->addCycles = gb_post;
	l->useCycles = gb_spend;
	l->unusedCycles = gb_remaining;
	l->unload = gb_end;
}

/* Local presentation only. The guest callback always hears board two,
 * even if a wired player has selected that board on the main display. */
RETRO_API const void *retro_zypernet_screen(unsigned port, unsigned *w, unsigned *h, size_t *pitch)
{
	if (!pair.active || port >= 2) return NULL;
	if (w) *w = pair.width;
	if (h) *h = pair.height;
	if (pitch) *pitch = pair.width * sizeof(mColor);
	return pair.board[port].pixels;
}

RETRO_API void retro_zypernet_listen(unsigned port)
{
	if (pair.active && port < 2) pair.seat = port;
}

RETRO_API void retro_zypernet_audio(void (*cb)(const int16_t *, size_t))
{
	pair.guest_audio = cb;
}

void retro_unload_game(void)
{
	if (!pair.active) return;
	for (int i = 1; i >= 0; i--) {
		console *g = &pair.board[i];
		struct mCore *c = g->core;

		if (g->node.p) {
			GBSIOSetDriver(&((struct GB *)c->board)->sio, NULL);
			GBSIOLockstepDetachNode(&pair.serial, &g->node);
		}
		if (g->driver.coordinator) {
			c->setPeripheral(c, mPERIPH_GBA_LINK_PORT, NULL);
			GBASIOLockstepCoordinatorDetach(&pair.cable, &g->driver);
		}
		if (c) {
			mCoreConfigDeinit(&c->config);
			c->deinit(c);
		}
		free(g->rom);
	}
	if (pair.gb) mLockstepDeinit(&pair.serial.d);
	else GBASIOLockstepCoordinatorDeinit(&pair.cable);
	memset(&pair, 0, sizeof pair);
}

/* Do not print the SIO debug trace for each transferred word. */
static void log_core(struct mLogger *logger, int category, enum mLogLevel level, const char *fmt, va_list args)
{
	(void)logger;
	(void)category;
	if (level != mLOG_ERROR && level != mLOG_FATAL) return;
	vfprintf(stderr, fmt, args);
	fputc('\n', stderr);
}

void retro_init(void)
{
	static struct mLogger logger = { .log = log_core };
	mLogSetDefaultLogger(&logger);
}

void retro_deinit(void)
{
	retro_unload_game();
	mLogSetDefaultLogger(NULL);
}

static bool start(console *g, const struct retro_game_info *game)
{
	struct mCoreOptions opts = { .skipBios = true, .volume = 0x100 };
	struct mCore *c = pair.gb ? GBCoreCreate() : GBACoreCreate();
	struct VFile *rom, *save;

	if (!c) return false;
	mCoreInitConfig(c, NULL);
	if (!c->init(c)) {
		mCoreConfigDeinit(&c->config);
		free(c);
		return false;
	}
	g->core = c;
	mCoreConfigLoadDefaults(&c->config, &opts);
	if (pair.gb) {
		/* A cartridge with Super Game Boy enhancements still runs on
		 * handheld hardware, with no TV border or different clock. */
		mCoreConfigSetDefaultValue(&c->config, "sgb.model", "DMG");
		mCoreConfigSetDefaultValue(&c->config, "cgb.sgbModel", "CGB");
		mCoreConfigSetDefaultIntValue(&c->config, "sgb.borders", 0);
	}
	mCoreLoadForeignConfig(c, &c->config);
	c->rtc.override = RTC_FAKE_EPOCH;
	c->rtc.value = 946684800000LL;   /* 2000-01-01 UTC plus emulated frames */
	c->setVideoBuffer(c, g->pixels, pair.width);
	/* GPIO writes can change the emulated cartridge mapping. */
	g->rom = malloc(game->size);
	if (!g->rom) return false;
	memcpy(g->rom, game->data, game->size);
	rom = VFileFromMemory(g->rom, game->size);
	if (!rom) return false;
	if (!c->isROM(rom) || !c->loadROM(c, rom)) {
		rom->close(rom);
		return false;
	}
	c->reset(c);
	if (pair.gb) {
		/* GB allocates the cartridge's own RAM when there is no save
		 * file. This also covers MBCs with nonstandard sizes. */
		struct GB *gb = c->board;
		GBSIOLockstepNodeCreate(&g->node);
		if (!GBSIOLockstepAttachNode(&pair.serial, &g->node)) return false;
		GBSIOSetDriver(&gb->sio, &g->node.d);
		return gb->sio.driver == &g->node.d;
	}
	memset(g->save, 0xff, sizeof g->save);
	save = VFileFromMemory(g->save, sizeof g->save);
	if (!save) return false;
	if (!c->loadSave(c, save)) {
		save->close(save);
		return false;
	}
	g->user = (struct mLockstepUser){ .sleep = sleep_board, .wake = wake_board, .requestedId = player };
	GBASIOLockstepDriverCreate(&g->driver, &g->user);
	GBASIOLockstepCoordinatorAttach(&pair.cable, &g->driver);
	c->setPeripheral(c, mPERIPH_GBA_LINK_PORT, &g->driver.d);
	return g->driver.lockstepId != 0;
}

bool retro_load_game(const struct retro_game_info *game)
{
	enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_RGB565;

	if (pair.active || !game || !game->data || game->size < 0xc0 || game->size > GBA_SIZE_ROM0 ||
	    !env || !env(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt)) return false;
	const char *ext = game->path ? strrchr(game->path, '.') : NULL;
	pair.gb = ext && (!strcasecmp(ext, ".gb") || !strcasecmp(ext, ".dmg") ||
	                  !strcasecmp(ext, ".gbc") || !strcasecmp(ext, ".cgb"));
	if (pair.gb && (game->size < 0x200 || game->size > GB_SIZE_CART_MAX)) return false;
	pair.width = pair.gb ? 160 : WIDTH;
	pair.height = pair.gb ? 144 : HEIGHT;
	pair.seat = game->meta && !strcmp(game->meta, "zypernet:2");
	if (pair.gb) gb_link();
	else GBASIOLockstepCoordinatorInit(&pair.cable);
	pair.active = true;
	if (!start(&pair.board[0], game) || !start(&pair.board[1], game) ||
	    (pair.gb ? pair.serial.d.attached != 2 : GBASIOLockstepCoordinatorAttached(&pair.cable) != 2)) {
		retro_unload_game();
		return false;
	}
	return true;
}

/* A GB game can turn off its LCD or switch serial clock owner. The
 * physical frame boundaries need not line up. Give both schedulers the
 * same deadline on mGBA's 8 MHz clock, including CGB double speed.
 * A board waiting for the other at this boundary resumes next tick. */
static bool advance_gb(void)
{
	pair.gb_until += 2 * GB_VIDEO_TOTAL_LENGTH;
	for (unsigned turn = 0; turn < 4 * GB_VIDEO_TOTAL_LENGTH; turn++) {
		bool ran = false;
		for (unsigned i = 0; i < 2; i++) {
			console *g = &pair.board[i];
			uint32_t now = (uint32_t)mTimingCurrentTime(g->core->timing);
			if (g->asleep || (int32_t)(now - pair.gb_until) >= 0) continue;
			/* Finishing an entire instruction can overrun the CGB fast
			 * clock's next handshake. During a transfer yield every M-cycle. */
			if (pair.serial.d.transferActive != TRANSFER_IDLE) SM83Tick(g->core->cpu);
			else g->core->runLoop(g->core);
			ran = true;
		}
		if (!ran) return !pair.board[0].asleep || !pair.board[1].asleep;
	}
	return false;
}

/* runLoop returns at an emulated hardware event. mGBA's cable interrupts
 * the CPU when it must wait for its peer. Keep an awake board running
 * across VBlank when the other board still needs it for a rendezvous. */
static bool advance(void)
{
	uint32_t frame[2];
	for (unsigned i = 0; i < 2; i++) {
		struct mCore *c = pair.board[i].core;
		frame[i] = c->frameCounter(c);
	}
	for (unsigned turn = 0; turn < 2 * VIDEO_TOTAL_LENGTH; turn++) {
		console *a = &pair.board[0], *b = &pair.board[1];
		bool done0 = a->core->frameCounter(a->core) != frame[0];
		bool done1 = b->core->frameCounter(b->core) != frame[1];
		if (done0 && done1) return true;
		if (a->asleep && b->asleep) return false;
		if (!a->asleep && (!done0 || b->asleep)) a->core->runLoop(a->core);
		if (!b->asleep && (!done1 || a->asleep)) b->core->runLoop(b->core);
	}
	return false;
}

void retro_run(void)
{
	static const unsigned ids[] = {
		RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_B,
		RETRO_DEVICE_ID_JOYPAD_SELECT, RETRO_DEVICE_ID_JOYPAD_START,
		RETRO_DEVICE_ID_JOYPAD_RIGHT, RETRO_DEVICE_ID_JOYPAD_LEFT,
		RETRO_DEVICE_ID_JOYPAD_UP, RETRO_DEVICE_ID_JOYPAD_DOWN,
		RETRO_DEVICE_ID_JOYPAD_R, RETRO_DEVICE_ID_JOYPAD_L
	};

	if (!pair.active) return;
	poll_pad();
	for (unsigned i = 0; i < 2; i++) {
		struct mCore *c = pair.board[i].core;
		unsigned keys = 0;
		for (unsigned k = 0; k < (pair.gb ? 8 : sizeof ids / sizeof *ids); k++)
			if (button(i, RETRO_DEVICE_JOYPAD, 0, ids[k])) keys |= 1u << k;
		c->setKeys(c, keys);
	}
	if (!(pair.gb ? advance_gb() : advance())) {
		env(RETRO_ENVIRONMENT_SHUTDOWN, NULL);
		return;
	}
	for (unsigned i = 0; i < 2; i++) {
		struct mCore *c = pair.board[i].core;
		struct mAudioBuffer *buf = c->getAudioBuffer(c);
		int16_t in[1024 * 2], out[2048 * 2];
		size_t count;
		while ((count = mAudioBufferRead(buf, in, 1024))) {
			struct LibretroAudioConverter *convert = &pair.board[i].converter;
			if (convert->inputRate != c->audioSampleRate(c))
				audioConverterReset(convert, c->audioSampleRate(c));
			size_t made = audioConverterProcess(convert, in, count, out);
			if (made && i == pair.seat && audio) audio(out, made);
			if (made && i == 1 && pair.guest_audio) pair.guest_audio(out, made);
		}
	}
	video(pair.board[pair.seat].pixels, pair.width, pair.height, pair.width * sizeof(mColor));
}

/* The host and guest hash the same bytes, irrespective of the screen shown. */
void *retro_get_memory_data(unsigned id)
{
	if (!pair.active || id != RETRO_MEMORY_SYSTEM_RAM) return NULL;
	for (unsigned i = 0; i < 2; i++) {
		if (pair.gb) {
			const struct GB *gb = pair.board[i].core->board;
			memcpy(pair.ram + i * GB_SIZE_WORKING_RAM, gb->memory.wram, GB_SIZE_WORKING_RAM);
			continue;
		}
		const struct GBA *g = pair.board[i].core->board;
		memcpy(pair.ram + i * RAM, g->memory.wram, GBA_SIZE_EWRAM);
		memcpy(pair.ram + i * RAM + GBA_SIZE_EWRAM, g->memory.iwram, GBA_SIZE_IWRAM);
	}
	return pair.ram;
}

size_t retro_get_memory_size(unsigned id)
{
	if (!pair.active || id != RETRO_MEMORY_SYSTEM_RAM) return 0;
	return pair.gb ? 2 * GB_SIZE_WORKING_RAM : sizeof pair.ram;
}

/* The pair is a cold, delay-only session. No isolated reset or save state. */
void retro_reset(void) { }
size_t retro_serialize_size(void) { return 0; }
bool retro_serialize(void *data, size_t n) { (void)data; (void)n; return false; }
bool retro_unserialize(const void *data, size_t n) { (void)data; (void)n; return false; }
void retro_cheat_reset(void) { }
void retro_cheat_set(unsigned i, bool enabled, const char *code) { (void)i; (void)enabled; (void)code; }
bool retro_load_game_special(unsigned type, const struct retro_game_info *info, size_t count)
{
	(void)type; (void)info; (void)count;
	return false;
}
