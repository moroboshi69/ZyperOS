/* SPDX-License-Identifier: GPL-3.0-only */
/* The desktop lab's local display, sound and controls. */
#include "play.h"
#include "libretro.h"
#include <SDL.h>
#include <limits.h>
#include <stdio.h>

static SDL_Window *window;
static SDL_Surface *surface;
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static SDL_GameController *controller;
static SDL_AudioDeviceID audio;
static unsigned tex_w, tex_h, tex_format, audio_limit;
static double period_ms, next_ms, ms_per_tick;
static bool failed;

void play_close(void)
{
	if (audio) SDL_CloseAudioDevice(audio);
	if (controller) SDL_GameControllerClose(controller);
	if (texture) SDL_DestroyTexture(texture);
	if (renderer) SDL_DestroyRenderer(renderer);
	if (surface) SDL_FreeSurface(surface);
	if (window) SDL_DestroyWindow(window);
	SDL_Quit();
	audio = 0;
	controller = NULL;
	texture = NULL;
	renderer = NULL;
	window = NULL;
	surface = NULL;
}

bool play_open(double fps, double sample_rate, bool headless)
{
	if (renderer || !(fps >= 1 && fps <= 1000 && sample_rate >= 0 && sample_rate <= 384000))
		return false;
	if (SDL_Init(SDL_INIT_GAMECONTROLLER | (headless ? 0 : SDL_INIT_VIDEO))) goto error;
	if (headless) {
		/* Handheld builds have KMSDRM only. Exercise the same texture,
		 * render and audio path without opening a display. */
		surface = SDL_CreateRGBSurfaceWithFormat(0, 768, 576, 32, SDL_PIXELFORMAT_ARGB8888);
		if (!surface || !(renderer = SDL_CreateSoftwareRenderer(surface))) goto error;
	} else {
		window = SDL_CreateWindow("ZyperNet", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
		                          768, 576, SDL_WINDOW_RESIZABLE);
		if (!window || !(renderer = SDL_CreateRenderer(window, -1, 0))) goto error;
	}
	if (SDL_RenderSetLogicalSize(renderer, 768, 576)) goto error;
	if (SDL_IsGameController(0)) controller = SDL_GameControllerOpen(0);
	if (sample_rate >= 1) {
		SDL_AudioSpec want = { .freq = (int)(sample_rate + 0.5), .format = AUDIO_S16SYS,
		                       .channels = 2, .samples = 512 };
		if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
			audio = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
		if (audio) {
			audio_limit = 4u * (unsigned)want.freq / 10; /* 100 ms of stereo */
			SDL_PauseAudioDevice(audio, 0);
		} else fprintf(stderr, "ZyperNet: no audio device (%s)\n", SDL_GetError());
	}
	ms_per_tick = 1000.0 / (double)SDL_GetPerformanceFrequency();
	period_ms = 1000.0 / fps;
	next_ms = 0;
	failed = false;
	return true;
error:
	fprintf(stderr, "ZyperNet: SDL startup failed (%s)\n", SDL_GetError());
	play_close();
	return false;
}

/* Match Diatom's desktop keys and the physical positions on a RetroPad. */
static const struct { SDL_Scancode key; SDL_GameControllerButton button; } map[] = {
	[RETRO_DEVICE_ID_JOYPAD_B]      = { SDL_SCANCODE_Z, SDL_CONTROLLER_BUTTON_A },
	[RETRO_DEVICE_ID_JOYPAD_Y]      = { SDL_SCANCODE_A, SDL_CONTROLLER_BUTTON_X },
	[RETRO_DEVICE_ID_JOYPAD_SELECT] = { SDL_SCANCODE_RSHIFT, SDL_CONTROLLER_BUTTON_BACK },
	[RETRO_DEVICE_ID_JOYPAD_START]  = { SDL_SCANCODE_RETURN, SDL_CONTROLLER_BUTTON_START },
	[RETRO_DEVICE_ID_JOYPAD_UP]     = { SDL_SCANCODE_UP, SDL_CONTROLLER_BUTTON_DPAD_UP },
	[RETRO_DEVICE_ID_JOYPAD_DOWN]   = { SDL_SCANCODE_DOWN, SDL_CONTROLLER_BUTTON_DPAD_DOWN },
	[RETRO_DEVICE_ID_JOYPAD_LEFT]   = { SDL_SCANCODE_LEFT, SDL_CONTROLLER_BUTTON_DPAD_LEFT },
	[RETRO_DEVICE_ID_JOYPAD_RIGHT]  = { SDL_SCANCODE_RIGHT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT },
	[RETRO_DEVICE_ID_JOYPAD_A]      = { SDL_SCANCODE_X, SDL_CONTROLLER_BUTTON_B },
	[RETRO_DEVICE_ID_JOYPAD_X]      = { SDL_SCANCODE_S, SDL_CONTROLLER_BUTTON_Y },
	[RETRO_DEVICE_ID_JOYPAD_L]      = { SDL_SCANCODE_Q, SDL_CONTROLLER_BUTTON_LEFTSHOULDER },
	[RETRO_DEVICE_ID_JOYPAD_R]      = { SDL_SCANCODE_W, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER }
};

int play_pad(zn_pad *pad, bool n64)
{
	if (!pad || !renderer || failed) return -1;
	double now = SDL_GetPerformanceCounter() * ms_per_tick;
	if (next_ms > now) {
		SDL_Delay((Uint32)(next_ms - now + 0.999));
		now = SDL_GetPerformanceCounter() * ms_per_tick;
	}
	/* Keep fractional frame times. Do not race to catch up after a stall. */
	if (now > next_ms + period_ms) next_ms = now;
	next_ms += period_ms;
	SDL_Event e;
	while (SDL_PollEvent(&e)) {
		if (e.type == SDL_QUIT || (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE) ||
		    (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_ESCAPE)) return false;
		if (e.type == SDL_CONTROLLERDEVICEREMOVED && controller && !SDL_GameControllerGetAttached(controller)) {
			SDL_GameControllerClose(controller);
			controller = NULL;
		}
		if (e.type == SDL_CONTROLLERDEVICEADDED && !controller && e.cdevice.which == 0)
			controller = SDL_GameControllerOpen(0);
	}
	const Uint8 *keys = SDL_GetKeyboardState(NULL);
	if (!keys || keys[SDL_SCANCODE_ESCAPE]) return false;
	*pad = (zn_pad){0};
	uint16_t *mask = &pad->buttons;
	for (unsigned i = 0; i < sizeof map / sizeof *map; i++)
		if (keys[map[i].key] || (controller && SDL_GameControllerGetButton(controller, map[i].button)))
			*mask |= 1u << i;
	if (keys[SDL_SCANCODE_BACKSPACE]) *mask |= 1u << RETRO_DEVICE_ID_JOYPAD_SELECT;
	if (keys[SDL_SCANCODE_KP_ENTER]) *mask |= 1u << RETRO_DEVICE_ID_JOYPAD_START;
	if (n64) {
		/* Z/A = A/B, E = Z, I/J/K/L = C up/left/down/right.
		 * Shift or controller Back selects D-pad and C-button mode. */
		if (controller) {
			pad->x = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
			pad->y = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
			pad->rx = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_RIGHTX);
			pad->ry = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_RIGHTY);
		}
		if (keys[SDL_SCANCODE_E] || (controller && SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16384))
			*mask |= 1u << RETRO_DEVICE_ID_JOYPAD_L2;
		if (keys[SDL_SCANCODE_LSHIFT] || (*mask & (1u << RETRO_DEVICE_ID_JOYPAD_SELECT)))
			*mask |= 1u << RETRO_DEVICE_ID_JOYPAD_R2;
		else if (*mask & 0xf0) {
			int dx = !!(*mask & 128) - !!(*mask & 64), dy = !!(*mask & 32) - !!(*mask & 16);
			int span = dx && dy ? 23170 : 32767;
			pad->x = dx * span;
			pad->y = dy * span;
			*mask &= ~0xf0u;
		}
		if (keys[SDL_SCANCODE_L] || keys[SDL_SCANCODE_J]) pad->rx = 32767 * (keys[SDL_SCANCODE_L] - keys[SDL_SCANCODE_J]);
		if (keys[SDL_SCANCODE_K] || keys[SDL_SCANCODE_I]) pad->ry = 32767 * (keys[SDL_SCANCODE_K] - keys[SDL_SCANCODE_I]);
	}
	return true;
}

void play_video(const void *data, unsigned w, unsigned h, size_t pitch, unsigned format)
{
	if (!renderer || !data || failed) return; /* NULL repeats the last picture */
	Uint32 pixel;
	switch (format) {
	case RETRO_PIXEL_FORMAT_0RGB1555: pixel = SDL_PIXELFORMAT_RGB555; break;
	case RETRO_PIXEL_FORMAT_XRGB8888: pixel = SDL_PIXELFORMAT_RGB888; break;
	case RETRO_PIXEL_FORMAT_RGB565:   pixel = SDL_PIXELFORMAT_RGB565; break;
	default: pixel = 0;
	}
	if (!pixel || data == RETRO_HW_FRAME_BUFFER_VALID || !w || !h || w > 4096 || h > 4096 ||
	    pitch > INT_MAX || pitch < w * SDL_BYTESPERPIXEL(pixel)) {
		fprintf(stderr, "ZyperNet: invalid video frame\n");
		failed = true;
		return;
	}
	if (!texture || tex_w != w || tex_h != h || tex_format != format) {
		if (texture) SDL_DestroyTexture(texture);
		texture = SDL_CreateTexture(renderer, pixel, SDL_TEXTUREACCESS_STREAMING, (int)w, (int)h);
		tex_w = w;
		tex_h = h;
		tex_format = format;
	}
	if (!texture || SDL_UpdateTexture(texture, NULL, data, (int)pitch) ||
	    SDL_RenderClear(renderer) || SDL_RenderCopy(renderer, texture, NULL, NULL)) {
		fprintf(stderr, "ZyperNet: display failed (%s)\n", SDL_GetError());
		failed = true;
		return;
	}
	SDL_RenderPresent(renderer);
}

void play_audio(const int16_t *data, size_t frames)
{
	if (!audio || !data || !frames || frames > audio_limit / 4) return;
	Uint32 bytes = (Uint32)frames * 4;
	if (SDL_GetQueuedAudioSize(audio) > audio_limit - bytes) return;
	if (SDL_QueueAudio(audio, data, bytes)) {
		fprintf(stderr, "ZyperNet: audio stopped (%s)\n", SDL_GetError());
		SDL_CloseAudioDevice(audio);
		audio = 0;
	}
}
