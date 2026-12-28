/* SPDX-License-Identifier: GPL-3.0-only */
/* make check-zyrun's second half, an SDL program in the box: what SDL's own
 * joystick code makes of a pad it can read and not write
 * (tools/zyrun-check.sh, with the pad tools/zyrun-probe.c --pad makes).
 *
 *   zyrun-sdlpad NAME
 *
 * SDL opens a joystick's node for both ways first, "so we can do rumble",
 * and for reading alone when that fails (SDL_sysjoystick.c,
 * PrepareJoystickHwdata), so a node with no write bit is a joystick all the
 * same. Its haptic code opens for both ways and nothing else
 * (SDL_syshaptic.c, MaybeAddDevice), so the pad is no haptic device. Here:
 * the pad named NAME is among SDL's joysticks and opens, with its buttons
 * and its axes; its rumble says it failed and ends nothing; no haptic
 * device is listed, and none opens for the pad; and a press made outside
 * the box, once /data/pad-ready is there, comes as SDL's button event.
 *
 * The joysticks are found without udev (SDL_JOYSTICK_DISABLE_UDEV), by
 * SDL's own look at /dev/input, which is how plastron's SDL finds them: it
 * is built with no libudev. An SDL built with it asks udev over a netlink
 * socket, which the box refuses; its haptic code then does not start at
 * all, which is taken here as no haptic device too.
 *
 * Its status is 0 when all of it held. */
#include <SDL.h>

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int fails;

static void check(int ok, const char *what)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok) fails++;
}

int main(int argc, char **argv)
{
	const char *name = argc > 1 ? argv[1] : "";
	SDL_Joystick *pad = NULL;
	SDL_Event ev;
	Uint32 t0;
	int i, n, pressed = 0, fd;

	printf("SDL %d.%d.%d in the box\n", SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_PATCHLEVEL);
	SDL_SetHint("SDL_JOYSTICK_DISABLE_UDEV", "1");
	check(SDL_Init(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) == 0,
	      "SDL starts with its joysticks and game controllers");
	n = SDL_NumJoysticks();
	for (i = 0; i < n && !pad; i++) {
		const char *is = SDL_JoystickNameForIndex(i);

		if (is && strcmp(is, name) == 0) pad = SDL_JoystickOpen(i);
	}
	if (!pad) printf("       %d joystick(s), none of them \"%s\" opened: %s\n", n, name, SDL_GetError());
	check(pad != NULL, "the pad is among SDL's joysticks and opens, its node read only");
	check(pad && SDL_JoystickNumButtons(pad) >= 1 && SDL_JoystickNumAxes(pad) >= 2,
	      "with its buttons and its stick's two axes");
	check(pad && SDL_JoystickRumble(pad, 0xffff, 0xffff, 100) != 0,
	      "its rumble says it failed: the motor is not an app's from inside its box");
	check(SDL_InitSubSystem(SDL_INIT_HAPTIC) != 0 ||
	      (SDL_NumHaptics() == 0 && (!pad || !SDL_HapticOpenFromJoystick(pad))),
	      "SDL's haptic code lists no device and opens none for the pad");
	/* To the script: press now */
	fd = open("/data/pad-ready", O_CREAT | O_TRUNC | O_WRONLY, 0644);
	if (fd >= 0) close(fd);
	t0 = SDL_GetTicks();
	while (pad && !pressed && SDL_GetTicks() - t0 < 5000) {
		while (SDL_PollEvent(&ev))
			if (ev.type == SDL_JOYBUTTONDOWN && ev.jbutton.which == SDL_JoystickInstanceID(pad)) pressed = 1;
		SDL_Delay(10);
	}
	check(pressed, "a press made on the pad outside comes as SDL's button event");
	if (pad) SDL_JoystickClose(pad);
	SDL_Quit();
	printf("  SDL in the box: %d failed\n", fails);
	return fails != 0;
}
