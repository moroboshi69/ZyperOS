/* SPDX-License-Identifier: GPL-3.0-only
 * The GKD Pixel 2's facts for zystart.c: the same words that launch.sh and the
 * Pixel 2's device.sh (sd/pixel2/device.sh) give the launcher; zystart-check
 * compares them. */
#define DEV "pixel2"
#define CARD_DISK "mmcblk0"
#define CARD_PART CARD_DISK "p"
#define CARD_MAJOR 179
#define GAMES_PART 3
/* The RK817, on the first I2C bus: why it went on, and why off before that */
#define CHIP_BUS "/dev/i2c-0"
#define CHIP_ADDR 0x20
#define CHIP_ON 0xf5
#define CHIP_OFF 0xf6
#define SATURATION "/sys/devices/platform/ff460000.vop/saturation"
#define FIRST_LIGHT "160"
static const char *const dev_words[][2] = {
	{ "ZYPEROS_SDL_PAD", "190043d2010000000221000000010000,gkd_pixel2_joypad," },
	{ "ZYPEROS_SDL_PAD_CRC", "d243" },
	{ "ZYPEROS_SDL_PAD_DPAD", "10" },
};
