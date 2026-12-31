/* SPDX-License-Identifier: MIT */
/* The system's sounds, for an app: the short sounds of the system's own
 * screens (its design's section on sound), in the voice the player chose.
 *
 * The system says where they are and how loud:
 *
 *   ZY_SOUNDS=FOLDER      the chosen voice's folder of WAV files, one a
 *                         sound: move.wav, accept.wav, back.wav, deny.wav,
 *                         edge.wav, reward.wav
 *   ZY_SOUND_LEVEL=0..100 how loud they are, of what the files are
 *
 * With either not set, or a level of 0, there are no sounds and nothing is
 * opened: a computer, or MENU > UI Sounds turned Off.
 *
 * They play on an SDL audio device of their own, opened beside whatever the
 * app plays itself: the system's output mixes the two, as it mixes every
 * program's. Into that device a few sounds at once are mixed here, each
 * from its start, the newest taking the oldest's place when all are in use.
 * The files are the system's: 48000 Hz, 16 bits, one channel, sent to both
 * sides. A file of another shape is turned into that as it is read.
 *
 * No call waits. Opening an output and reading the files takes some
 * milliseconds, so the first zy_sound starts a thread that does it and
 * returns; the sound asked for last is played once the thread is done, and
 * from then on a sound starts in the output's next buffer. */
#include "internal.h"

#include <SDL.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE   48000
#define VOICES 4

enum { NONE, OPENING, OPEN, FAILED };

static const char *const FILES[ZY_SOUNDS] = {
	[ZY_SOUND_MOVE] = "move.wav", [ZY_SOUND_ACCEPT] = "accept.wav", [ZY_SOUND_BACK] = "back.wav",
	[ZY_SOUND_DENY] = "deny.wav", [ZY_SOUND_EDGE] = "edge.wav", [ZY_SOUND_REWARD] = "reward.wav",
};

struct clip {
	Sint16 *pcm;       /* one channel at RATE */
	int     frames;
};

struct voice {
	const struct clip *clip;   /* NULL for one not in use */
	int      at;
	unsigned order;            /* when it started, for the oldest */
};

static struct {
	SDL_atomic_t      state;
	SDL_atomic_t      wanted;  /* the sound to play once open, and 1; 0 for none */
	SDL_Thread       *thread;
	SDL_AudioDeviceID dev;
	bool              audio;   /* SDL's audio was started here */
	char              dir[512];
	int               gain;    /* of 256 */
	struct clip       clip[ZY_SOUNDS];
	struct voice      voice[VOICES];
	unsigned          order;
} snd;

/* What sounds now into `frames` frames of two channels */
static int mixed(short *out, int frames)
{
	int v, i, playing = 0;

	memset(out, 0, (size_t)frames * 2 * sizeof *out);
	for (v = 0; v < VOICES; v++) {
		struct voice *p = &snd.voice[v];
		int n;

		if (!p->clip) continue;
		n = p->clip->frames - p->at < frames ? p->clip->frames - p->at : frames;
		for (i = 0; i < n; i++) {
			const int s = p->clip->pcm[p->at + i] * snd.gain / 256, l = out[2 * i] + s, r = out[2 * i + 1] + s;

			out[2 * i] = (short)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
			out[2 * i + 1] = (short)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
		}
		p->at += n;
		if (p->at >= p->clip->frames) p->clip = NULL;
		else playing++;
	}
	return playing;
}

static void on_audio(void *user, Uint8 *stream, int len)
{
	(void)user;
	mixed((short *)(void *)stream, len / 4);
}

int zy__sound_mix(short *out, int frames)
{
	int playing;

	if (SDL_AtomicGet(&snd.state) != OPEN) return 0;
	/* Not while the output's own thread mixes */
	SDL_LockAudioDevice(snd.dev);
	playing = mixed(out, frames);
	SDL_UnlockAudioDevice(snd.dev);
	return playing;
}

/* A sound from its start, in a voice not in use or in the oldest's place.
 * The output's thread is held off meanwhile. */
static void start(zy_sound_id sound)
{
	struct voice *to = &snd.voice[0];
	int v;

	if (!snd.clip[sound].pcm) return;
	SDL_LockAudioDevice(snd.dev);
	for (v = 0; v < VOICES; v++) {
		if (!snd.voice[v].clip) {
			to = &snd.voice[v];
			break;
		}
		if (snd.voice[v].order < to->order) to = &snd.voice[v];
	}
	to->clip = &snd.clip[sound];
	to->at = 0;
	to->order = ++snd.order;
	SDL_UnlockAudioDevice(snd.dev);
}

/* A voice's file as one channel of 16 bits at RATE */
static void read_clip(struct clip *c, const char *file)
{
	char path[700];
	SDL_AudioSpec spec;
	SDL_AudioCVT cvt;
	Uint8 *wav = NULL;
	Uint32 len = 0;

	snprintf(path, sizeof path, "%s/%s", snd.dir, file);
	if (!SDL_LoadWAV(path, &spec, &wav, &len)) return;
	if (SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq, AUDIO_S16SYS, 1, RATE) >= 0 && len <= 16u * 1024 * 1024 &&
	    (cvt.buf = malloc((size_t)len * (size_t)(cvt.len_mult > 0 ? cvt.len_mult : 1) + 1))) {
		cvt.len = (int)len;
		memcpy(cvt.buf, wav, len);
		if (!cvt.needed || SDL_ConvertAudio(&cvt) == 0) {
			c->pcm = (Sint16 *)(void *)cvt.buf;
			c->frames = (cvt.needed ? cvt.len_cvt : (int)len) / 2;
		} else {
			free(cvt.buf);
		}
	}
	SDL_FreeWAV(wav);
}

static int opening(void *user)
{
	SDL_AudioSpec want, have;
	int i, any = 0, wanted;

	(void)user;
	for (i = 0; i < ZY_SOUNDS; i++) {
		read_clip(&snd.clip[i], FILES[i]);
		if (snd.clip[i].pcm) any++;
	}
	memset(&want, 0, sizeof want);
	want.freq = RATE;
	want.format = AUDIO_S16SYS;
	want.channels = 2;
	want.samples = 512;
	want.callback = on_audio;
	/* Exactly this shape: SDL turns it into the output's own */
	if (any) snd.dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
	if (!snd.dev) {
		fprintf(stderr, "libzyper: no sounds: %s\n", any ? SDL_GetError() : "no file of the voice could be read");
		SDL_AtomicSet(&snd.state, FAILED);
		return 0;
	}
	SDL_PauseAudioDevice(snd.dev, 0);
	SDL_AtomicSet(&snd.state, OPEN);
	/* What was asked for while it opened, the last of it */
	wanted = SDL_AtomicSet(&snd.wanted, 0);
	if (wanted) start((zy_sound_id)(wanted - 1));
	return 0;
}

int zy__sound_state(void)
{
	return SDL_AtomicGet(&snd.state);
}

void zy_sound(zy_app *app, zy_sound_id sound)
{
	const char *dir = getenv("ZY_SOUNDS"), *level = getenv("ZY_SOUND_LEVEL");
	int state = SDL_AtomicGet(&snd.state), percent;

	if (!app || sound < 0 || sound >= ZY_SOUNDS || state == FAILED) return;
	if (state == OPEN) {
		start(sound);
		return;
	}
	if (state == OPENING) {
		SDL_AtomicSet(&snd.wanted, (int)sound + 1);
		/* It opened just now, and may have looked before this was set */
		if (SDL_AtomicGet(&snd.state) == OPEN && SDL_AtomicSet(&snd.wanted, 0)) start(sound);
		return;
	}
	/* The first call: whether there are sounds at all */
	percent = level && *level ? atoi(level) : 0;
	if (!dir || !*dir || percent <= 0 || strlen(dir) >= sizeof snd.dir) {
		SDL_AtomicSet(&snd.state, FAILED);
		return;
	}
	if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
		fprintf(stderr, "libzyper: no sounds: %s\n", SDL_GetError());
		SDL_AtomicSet(&snd.state, FAILED);
		return;
	}
	snd.audio = true;
	snprintf(snd.dir, sizeof snd.dir, "%s", dir);
	snd.gain = (percent > 100 ? 100 : percent) * 256 / 100;
	SDL_AtomicSet(&snd.wanted, (int)sound + 1);
	SDL_AtomicSet(&snd.state, OPENING);
	snd.thread = SDL_CreateThread(opening, "zy sounds", NULL);
	if (!snd.thread) SDL_AtomicSet(&snd.state, FAILED);
}

void zy__sound_rest(bool rest)
{
	/* Only a device that is open: one that opens later starts by itself */
	if (SDL_AtomicGet(&snd.state) == OPEN && snd.dev) SDL_PauseAudioDevice(snd.dev, rest ? 1 : 0);
}

void zy__sound_close(zy_app *app)
{
	int i;

	(void)app;
	if (snd.thread) SDL_WaitThread(snd.thread, NULL);
	if (snd.dev) SDL_CloseAudioDevice(snd.dev);
	for (i = 0; i < ZY_SOUNDS; i++) free(snd.clip[i].pcm);
	if (snd.audio) SDL_QuitSubSystem(SDL_INIT_AUDIO);
	memset(&snd, 0, sizeof snd);
}
