/* SPDX-License-Identifier: GPL-3.0-only */
/* Two mGBA boards and one native SIO cable per peer. Every retro_run
 * consumes the same two masks in the same order. Only presentation depends
 * on the local seat. Nothing opens a ROM or a save by name.
 *
 * Two GBA boards run at the same time, on two threads, and every handheld
 * still reaches the same state (see "The GBA cable"). Two GB boards share
 * one thread: they meet too often for two, and they are light. */
#include "libretro.h"
#include "libretro-audio.h"

#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdatomic.h>
#include <strings.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <mgba/core/core.h>
#include <mgba/core/log.h>
#include <mgba/internal/sm83/sm83.h>
#include <mgba/gb/core.h>
#include <mgba/internal/gb/gb.h>
#include <mgba/internal/gb/sio/lockstep.h>
#include <mgba/gba/core.h>
#include <mgba/gba/interface.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/io.h>
#include <mgba/internal/gba/sio.h>
#include <mgba-util/audio-buffer.h>
#include <mgba-util/memory.h>
#include <mgba-util/vfs.h>

enum { WIDTH = 240, HEIGHT = 160, RAM = GBA_SIZE_EWRAM + GBA_SIZE_IWRAM };

/* What a GBA board says to the other one, and when on the clock they share */
enum { MODE, START, REST };
typedef struct {
	int32_t when, end;
	uint32_t data;
	uint16_t what, mode, answer;
} word;

enum {
	MEET = 4096,                     /* cycles between two looks at the other, mGBA's own */
	STEP = 1024,                     /* and for board two, which waits for board one */
	LAG = 8192,                      /* cycles until board one sees a new mode of board two */
	WORDS = 8192                     /* (LAG + MEET) cycles and two for a write: never full */
};

/* Something moves here, and one thread at most waits for it */
typedef struct { _Atomic uint32_t moves, watched; } bell;

typedef struct {
	struct GBASIODriver d;
	struct mTimingEvent event;
	int32_t zero;                    /* this board's clock when the cable went in */
	enum GBASIOMode mode, theirs;
	uint32_t multi, normal;          /* board two: what board one sent last */
	uint16_t sent;                   /* and what board two answered */
	uint32_t last;                   /* board one: the word of its last transfer */
	bool rest;

	bell bell;
	_Atomic int32_t passed;          /* every word before this time is said */
	_Atomic uint32_t said, answered;
	uint32_t taken;
	word words[WORDS];
} plug;

typedef struct {
	plug plug;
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
	struct GBSIOLockstep serial;
	void (*guest_audio)(const int16_t *, size_t);
	unsigned seat, width, height;
	bool gb, match;
	uint32_t gb_until;
	uint8_t *ram;                    /* both GBA boards, one after the other */
	uint8_t gb_ram[2 * GB_SIZE_WORKING_RAM];
	bool active;

	/* The second thread */
	pthread_t thread;
	console *mine, *other;           /* the caller runs mine, the thread the other */
	bool threaded, quit, one_cpu;
	bell turn;
	_Atomic uint32_t begun, ended;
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

/* Waiting for the other thread. It moves again within a part of a
 * millisecond while it runs, and a thread that sleeps in the kernel comes
 * back later than that, so this one looks a while first. That needs a second
 * CPU. Nothing in a game depends on how long a wait takes. */
static void ring(bell *b)
{
	atomic_fetch_add(&b->moves, 1);
	if (atomic_load(&b->watched)) syscall(SYS_futex, &b->moves, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0);
}

static long long now_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000000000LL + t.tv_nsec;
}

static void wait_until(bool (*ready)(uint32_t), uint32_t what, bell *b, bool soon)
{
	if (ready(what)) return;
	for (long long end = soon && !pair.one_cpu ? now_ns() + 250000 : 0; end && now_ns() < end;)
		for (int i = 0; i < 64; i++) {
			if (ready(what)) return;
			__asm__ volatile("yield");
		}
	atomic_store(&b->watched, 1);
	for (;;) {
		uint32_t seen = atomic_load(&b->moves);
		if (ready(what)) break;
		syscall(SYS_futex, &b->moves, FUTEX_WAIT_PRIVATE, seen, NULL, NULL, 0);
	}
	atomic_store(&b->watched, 0);
}

/* The GBA cable
 *
 * mGBA's own driver (src/gba/sio/lockstep.c) puts a board to sleep until the
 * other one answers, and whoever comes first takes its lock. On two threads
 * that order is the scheduler's, and two handhelds drift apart. This driver
 * gives a game the same answers at the same cycles, and its boards share
 * nothing but what they say to each other, each word with its time on the
 * clock that both boards count from zero.
 *
 * Board one says each new serial mode and each transfer that it starts.
 * Board two waits until all that board one said up to the next STEP is here,
 * so it is always behind, and it takes each word at its exact cycle. Board
 * one needs two things back: what board two sent, which it waits for at the
 * end of the transfer, and board two's mode, which it takes LAG cycles late,
 * in its look at every MEET cycles. mGBA's driver is 4096 to 12288 late there.
 *
 * So each board is a function of its own state and of the words of the other
 * in their order, and it never looks whether a word is there, it waits for
 * it. Two such boards come to one result at any speed of either thread
 * (G. Kahn, 1974). A wait also always ends. Board one waits only while board
 * two is more than LAG behind, or has not reached the start of a transfer.
 * Board two waits only while board one is less than STEP before it and has
 * said nothing that it has not taken. Both cannot be true. */
#define FIRST (&pair.board[0].plug)
#define SECOND (&pair.board[1].plug)

static int32_t clock_of(const plug *p)
{
	return (int32_t)((uint32_t)mTimingCurrentTime(&p->d.p->p->timing) - (uint32_t)p->zero);
}

static bool reached(int32_t at, uint32_t when) { return (int32_t)((uint32_t)at - when) >= 0; }

static bool first_passed(uint32_t when)
{
	return reached(atomic_load(&FIRST->passed), when) || atomic_load(&FIRST->said) != FIRST->taken;
}

static bool second_passed(uint32_t when) { return reached(atomic_load(&SECOND->passed), when); }

static bool second_answered(uint32_t count) { return reached((int32_t)atomic_load(&FIRST->answered), count); }

static void pass(plug *p)
{
	atomic_store(&p->passed, clock_of(p));
	ring(&p->bell);
}

static void say(plug *p, word w)
{
	uint32_t n = atomic_load(&p->said);
	w.when = clock_of(p);
	p->words[n % WORDS] = w;
	atomic_store(&p->said, n + 1);
	pass(p);
}

static void show_ready(plug *p)
{
	struct GBASIO *sio = p->d.p;
	bool ready = p->mode == p->theirs;
	if (p->mode != GBA_SIO_MULTI) return;
	sio->siocnt = GBASIOMultiplayerSetReady(sio->siocnt, ready);
	sio->rcnt = GBASIORegisterRCNTSetSd(sio->rcnt, ready);
}

static uint32_t loaded(const plug *p, enum GBASIOMode mode)
{
	const uint16_t *io = p->d.p->p->memory.io;
	if (mode == GBA_SIO_MULTI) return io[GBA_REG(SIOMLT_SEND)];
	if (mode == GBA_SIO_NORMAL_8) return io[GBA_REG(SIODATA8)];
	return io[GBA_REG(SIODATA32_LO)] | (uint32_t)io[GBA_REG(SIODATA32_HI)] << 16;
}

static void set_mode(struct GBASIODriver *d, enum GBASIOMode mode)
{
	plug *p = (plug *)d;
	if (mode == p->mode) return;
	p->mode = mode;
	show_ready(p);
	say(p, (word){ .what = MODE, .mode = (uint16_t)mode });
}

static bool handles(struct GBASIODriver *d, enum GBASIOMode mode) { (void)d; (void)mode; return true; }
static int devices(struct GBASIODriver *d) { (void)d; return 1; }
static int device(struct GBASIODriver *d) { return d == &SECOND->d; }
static uint16_t write_through(struct GBASIODriver *d, uint16_t value) { (void)d; return value; }

/* Only board one has the clock. Board two's transfer begins with the word. */
static bool start_transfer(struct GBASIODriver *d)
{
	plug *p = (plug *)d;
	if (p != FIRST) return false;
	p->last = atomic_load(&p->said);
	say(p, (word){ .what = START, .mode = (uint16_t)p->mode, .data = loaded(p, p->mode),
	               .end = clock_of(p) + GBASIOTransferCycles(p->mode, p->d.p->siocnt, 1) });
	return true;
}

static void finish_multi(struct GBASIODriver *d, uint16_t data[4])
{
	plug *p = (plug *)d;
	if (p == FIRST) {
		const word *w = &p->words[p->last % WORDS];
		pass(p);
		wait_until(second_answered, p->last + 1, &SECOND->bell, true);
		data[0] = (uint16_t)w->data;
		data[1] = w->answer;
	} else {
		if (p->theirs != GBA_SIO_MULTI) return;
		data[0] = (uint16_t)p->multi;
		data[1] = p->sent;
	}
	data[2] = data[3] = 0xffff;
}

/* A board hears the one before it, and nobody is before board one. */
static uint8_t finish_normal8(struct GBASIODriver *d)
{
	const plug *p = (plug *)d;
	return p == SECOND && p->theirs == GBA_SIO_NORMAL_8 ? (uint8_t)p->normal : 0xff;
}

static uint32_t finish_normal32(struct GBASIODriver *d)
{
	const plug *p = (plug *)d;
	return p == SECOND && p->theirs == GBA_SIO_NORMAL_32 ? p->normal : 0xffffffff;
}

static void first_looks(struct mTiming *timing, void *user, uint32_t late)
{
	plug *p = user;
	uint32_t until = (uint32_t)clock_of(p) - LAG;
	pass(p);
	wait_until(second_passed, until, &SECOND->bell, true);
	while (atomic_load(&SECOND->said) != SECOND->taken) {
		const word *w = &SECOND->words[SECOND->taken % WORDS];
		if (!reached((int32_t)until, (uint32_t)w->when)) break;
		p->theirs = w->mode;
		show_ready(p);
		SECOND->taken++;
	}
	mTimingSchedule(timing, &p->event, MEET - (int32_t)late);
}

static void second_looks(struct mTiming *timing, void *user, uint32_t late)
{
	plug *p = user;
	struct GBASIO *sio = p->d.p;
	int32_t now = clock_of(p), next = STEP;
	pass(p);
	while (!p->rest) {
		wait_until(first_passed, (uint32_t)now + STEP, &FIRST->bell, true);
		if (atomic_load(&FIRST->said) == FIRST->taken) break;
		word *w = &FIRST->words[FIRST->taken % WORDS];
		if (!reached(now, (uint32_t)w->when)) {
			if (w->when - now < next) next = w->when - now;
			break;
		}
		if (w->what == MODE) {
			p->theirs = w->mode;
			show_ready(p);
		} else if (w->what == START) {
			if (w->mode == GBA_SIO_MULTI) p->multi = w->data;
			else p->normal = w->data;
			w->answer = p->sent = (uint16_t)loaded(p, GBA_SIO_MULTI);
			sio->siocnt |= 0x80;
			mTimingDeschedule(timing, &sio->completeEvent);
			mTimingSchedule(timing, &sio->completeEvent, w->end - now - (int32_t)late);
			atomic_store(&FIRST->answered, FIRST->taken + 1);
			ring(&p->bell);
		} else {
			/* Board one has its picture and stands here. So does this one */
			p->rest = true;
			next = 0;
			GBAInterrupt(sio->p);
		}
		FIRST->taken++;
	}
	mTimingSchedule(timing, &p->event, next);
}

static bool plug_in(struct GBASIODriver *d)
{
	plug *p = (plug *)d;
	p->zero = mTimingCurrentTime(&d->p->p->timing);
	p->mode = d->p->mode;
	p->theirs = p == FIRST ? (enum GBASIOMode)-1 : FIRST->mode;
	p->event = (struct mTimingEvent){ .context = p, .callback = p == FIRST ? first_looks : second_looks,
	                                  .name = "ZyperNet cable", .priority = 0x80 };
	mTimingSchedule(&d->p->p->timing, &p->event, p == FIRST ? MEET : 0);
	return true;
}

static void plug_out(struct GBASIODriver *d)
{
	plug *p = (plug *)d;
	mTimingDeschedule(&d->p->p->timing, &p->event);
}

/* One picture. Board one decides where it ends, board two stops at the same
 * cycle, and both wait there for the next keys. */
static void run_board(console *g)
{
	struct mCore *c = g->core;
	plug *p = &g->plug;
	uint32_t frame = c->frameCounter(c);
	p->rest = false;
	do {
		c->runLoop(c);
		if (p == FIRST && c->frameCounter(c) != frame) {
			p->rest = true;
			say(p, (word){ .what = REST });
		} else pass(p);
	} while (!p->rest);
}

static bool begun(uint32_t n) { return reached((int32_t)atomic_load(&pair.begun), n); }
static bool ended(uint32_t n) { return reached((int32_t)atomic_load(&pair.ended), n); }

static void *second_thread(void *arg)
{
	(void)arg;
	for (uint32_t n = 1;; n++) {
		wait_until(begun, n, &pair.turn, false);
		if (pair.quit) return NULL;
		run_board(pair.other);
		atomic_store(&pair.ended, n);
		ring(&pair.other->plug.bell);
	}
}

static void begin(void)
{
	atomic_fetch_add(&pair.begun, 1);
	ring(&pair.turn);
}

static bool start_thread(void)
{
	cpu_set_t cpus;
	sigset_t all, was;
	pair.one_cpu = !sched_getaffinity(0, sizeof cpus, &cpus) && CPU_COUNT(&cpus) < 2;
	pair.mine = &pair.board[pair.seat];
	pair.other = &pair.board[!pair.seat];
	/* The player's signals stay with the threads that it knows */
	sigfillset(&all);
	pthread_sigmask(SIG_SETMASK, &all, &was);
	pair.threaded = !pthread_create(&pair.thread, NULL, second_thread, NULL);
	pthread_sigmask(SIG_SETMASK, &was, NULL);
	return pair.threaded;
}

static void stop_thread(void)
{
	if (!pair.threaded) return;
	pair.quit = true;
	begin();
	pthread_join(pair.thread, NULL);
	pair.threaded = false;
}

static void advance(void)
{
	begin();
	run_board(pair.mine);
	wait_until(ended, atomic_load(&pair.begun), &pair.other->plug.bell, true);
}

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

/* A match between two handhelds draws the local board alone. Everybody else
 * has both pictures: a browser shows board two, a USB player sees the pair. */
static bool drawn(const console *g) { return !pair.match || g == &pair.board[pair.seat]; }

/* Local presentation only. The guest callback always hears board two,
 * even if a wired player has selected that board on the main display. */
RETRO_API const void *retro_zypernet_screen(unsigned port, unsigned *w, unsigned *h, size_t *pitch)
{
	if (!pair.active || port >= 2 || !drawn(&pair.board[port])) return NULL;
	if (w) *w = pair.width;
	if (h) *h = pair.height;
	if (pitch) *pitch = pair.width * sizeof(mColor);
	return pair.board[port].pixels;
}

RETRO_API void retro_zypernet_listen(unsigned port)
{
	if (pair.active && port < 2 && !pair.match) pair.seat = port;
}

RETRO_API void retro_zypernet_audio(void (*cb)(const int16_t *, size_t))
{
	pair.guest_audio = cb;
}

void retro_unload_game(void)
{
	if (!pair.active) return;
	stop_thread();
	for (int i = 1; i >= 0; i--) {
		console *g = &pair.board[i];
		struct mCore *c = g->core;

		if (g->node.p) {
			GBSIOSetDriver(&((struct GB *)c->board)->sio, NULL);
			GBSIOLockstepDetachNode(&pair.serial, &g->node);
		}
		if (g->plug.d.p) c->setPeripheral(c, mPERIPH_GBA_LINK_PORT, NULL);
		if (c) {
			mCoreConfigDeinit(&c->config);
			c->deinit(c);
		} else if (pair.ram) mappedMemoryFree(pair.ram + i * RAM, RAM);
		free(g->rom);
	}
	if (pair.gb) mLockstepDeinit(&pair.serial.d);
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
	if (!pair.gb) {
		/* mGBA has a board's two memories in one mapping of its own. The
		 * compare reads both boards after every picture, so the boards get
		 * the halves of one mapping and nothing is copied. Each half goes
		 * with its board. */
		struct GBAMemory *m = &((struct GBA *)c->board)->memory;
		mappedMemoryFree(m->wram, RAM);
		m->wram = (uint32_t *)(pair.ram + (g - pair.board) * RAM);
		m->iwram = m->wram + (GBA_SIZE_EWRAM >> 2);
	}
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
	/* With no buffer the board keeps mGBA's renderer that draws nothing. It
	 * answers every register the same, so the game cannot tell. */
	if (drawn(g)) c->setVideoBuffer(c, g->pixels, pair.width);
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
	g->plug.d = (struct GBASIODriver){
		.init = plug_in, .deinit = plug_out, .setMode = set_mode, .handlesMode = handles,
		.connectedDevices = devices, .deviceId = device, .writeSIOCNT = write_through,
		.writeRCNT = write_through, .start = start_transfer, .finishMultiplayer = finish_multi,
		.finishNormal8 = finish_normal8, .finishNormal32 = finish_normal32
	};
	c->setPeripheral(c, mPERIPH_GBA_LINK_PORT, &g->plug.d);
	return g->plug.d.p != NULL;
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
	pair.match = game->meta && !strncmp(game->meta, "zypernet:", 9);
	pair.seat = pair.match && !strcmp(game->meta, "zypernet:2");
	if (pair.gb) gb_link();
	else if (!(pair.ram = anonymousMemoryMap(2 * RAM))) return false;
	pair.active = true;
	if (!start(&pair.board[0], game) || !start(&pair.board[1], game) ||
	    (pair.gb ? pair.serial.d.attached != 2 : !start_thread())) {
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
	if (!pair.gb) advance();
	else if (!advance_gb()) {
		env(RETRO_ENVIRONMENT_SHUTDOWN, NULL);
		return;
	}
	for (unsigned i = 0; i < 2; i++) {
		struct mCore *c = pair.board[i].core;
		struct mAudioBuffer *buf = c->getAudioBuffer(c);
		int16_t in[1024 * 2], out[2048 * 2];
		size_t count;
		bool here = i == pair.seat && audio, guest = i == 1 && pair.guest_audio;
		if (!here && !guest) {
			mAudioBufferClear(buf);
			continue;
		}
		while ((count = mAudioBufferRead(buf, in, 1024))) {
			struct LibretroAudioConverter *convert = &pair.board[i].converter;
			if (convert->inputRate != c->audioSampleRate(c))
				audioConverterReset(convert, c->audioSampleRate(c));
			size_t made = audioConverterProcess(convert, in, count, out);
			if (made && here) audio(out, made);
			if (made && guest) pair.guest_audio(out, made);
		}
	}
	video(pair.board[pair.seat].pixels, pair.width, pair.height, pair.width * sizeof(mColor));
}

/* The host and guest hash the same bytes, irrespective of the screen shown.
 * Between two calls of retro_run both boards stand at one cycle, and the
 * second thread waits for the next turn, so nobody writes here. */
void *retro_get_memory_data(unsigned id)
{
	if (!pair.active || id != RETRO_MEMORY_SYSTEM_RAM) return NULL;
	if (!pair.gb) return pair.ram;
	for (unsigned i = 0; i < 2; i++) {
		const struct GB *gb = pair.board[i].core->board;
		memcpy(pair.gb_ram + i * GB_SIZE_WORKING_RAM, gb->memory.wram, GB_SIZE_WORKING_RAM);
	}
	return pair.gb_ram;
}

size_t retro_get_memory_size(unsigned id)
{
	if (!pair.active || id != RETRO_MEMORY_SYSTEM_RAM) return 0;
	return pair.gb ? sizeof pair.gb_ram : 2 * RAM;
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
