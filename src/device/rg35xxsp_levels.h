/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_RG35XXSP_LEVELS_H
#define ZYPEROS_RG35XXSP_LEVELS_H

#include <stdbool.h>
#include <unistd.h>

/* The Anbernic RG35XX SP's backlight rungs and its dim floor, its default
 * brightness and the first position of its volume; and its codec's controls.
 * Read by src/device/rg35xxsp.c, Diatom's port for it
 * (diatom/port/rg35xxsp.c) and tools/devices-check.c
 * (tools/rg35xxsp-features-check.c holds the numbers below). No SDL. */

/* The default brightness is 8% of the panel, the design's figure, on the
 * rung nearest it: 2499 * 8 / 100 is 199.9, between rung 2 (167, 6.7%) and
 * rung 3 (225, 9.0%), and 225 is the nearer in ratio (1.13x against 0.84x)
 * and still under the design's 10% ceiling. The Pixel 2's middle rung, 412,
 * is 16.5% of this panel and too bright to start at. */
#define RG35XXSP_BRIGHT_DEFAULT 3

/* The codec's playback control. The H616's sound is the SoC's own
 * allwinner,sun50i-h616-codec, mainline's sun4i-codec, not the Pixel 2's
 * RK817: it has no "Master Playback Volume". Its playback controls, from
 * sound/soc/sunxi/sun4i-codec.c (sun50i_h616_codec_codec_controls and
 * sun50i_h616_card_controls):
 *
 *   "DAC Playback Volume"      0..63, -73.08..0 dB, 1.16 dB a step,
 *                              inverted in the register but not to ALSA:
 *                              63 is 0 dB and 0 is -73.08 dB;
 *   "Line Out Playback Volume" 0..31, -43.5..0 dB, 1.5 dB a step, 31 is 0 dB;
 *   "Line Out Playback Switch" on/off;
 *   "Speaker Switch"           on/off (the card's SOC_DAPM_PIN_SWITCH): the
 *                              speaker's amplifier. Not written here:
 *                              plastron's jackswitch owns it (below).
 *
 * The DAC's digital volume is the player's level: it has the finest steps
 * (1.16 dB) and the widest range of the two, and the line out is held at
 * 0 dB (31), where the board's own firmware has it (below, at
 * RG35XXSP_LINEOUT_VOL), so the level is the DAC's alone. The window's
 * bottom is 39 attenuation units, muOS's own range of this control on this
 * board (its volume keys moved "digital volume" between 24 and 63, with the
 * line out at 31). Walked by ear on a unit by its owner (2026-12-24), the
 * speaker and headphones alike, at positions 1 and 20: right at both ends,
 * with the line out at 31.
 *
 * THE JACK. The window used while the codec's jack switch says headphones
 * (hp-det-gpios on PI3, plastron's board/rg35xxsp/dts; read by
 * src/device/rg35xxsp.c and Diatom's port). The same numbers as the
 * speaker's:
 *
 * - the codec has one output and one level for both. The board gives its
 *   line out to the speaker's amplifier and to the jack alike (mainline's
 *   sun50i-h700-anbernic-rg35xx-2024.dts routes "Speaker" and "Headphone"
 *   both from LINEOUT), and the H616 codec has no headphone gain of its
 *   own, so nothing but this window can tell the two apart;
 * - the firmwares that read the jack on this board give headphones the
 *   speaker's range of the same control. alsa-ucm-conf's sun4i-h616
 *   HiFi.conf, which ROCKNIX runs, names "Line Out" as the volume of the
 *   Speaker and of the Headphones device alike; muOS remembers a level for
 *   each output, on the one scale (its headphone.sh).
 *
 * So a plug in or out leaves the level where it was. A change of the line
 * out's gain (RG35XXSP_LINEOUT_VOL) moves headphones by as much as the
 * speaker: a new walk by ear is of both. */
#define RG35XXSP_GAIN_CTL       "DAC Playback Volume"
#define RG35XXSP_GAIN_RAW_MAX   63
#define RG35XXSP_SPK_ATT_TOP    0
#define RG35XXSP_SPK_ATT_BOTTOM 39
#define RG35XXSP_HP_ATT_TOP     0
#define RG35XXSP_HP_ATT_BOTTOM  39

/* Routing, set once as the sound starts (rg35xxsp.c's sp_audio_route): the
 * DAC switch and the line out on, the line out at 0 dB. Without
 * them the card's reset state can leave the DAC's mixer switch open or the
 * line out muted, and the volume keys would move a level nothing hears.
 *
 * The speaker's pin, "Speaker Switch", is not part of it. It is connected
 * from the card's start with nothing written (a DAPM pin is no register:
 * the kernel makes every widget connected, and the reading below has it
 * on), and plastron's jackswitch is its one owner: off while headphones
 * are in the jack, on otherwise (package/jackswitch, as alsa-ucm-conf's
 * sun4i-h616 HiFi.conf does it). A write of on from the launcher or Diatom,
 * at each start, would turn the speaker back on over headphones.
 *
 * The unit's mixer at boot, read with `amixer -c 0 contents` on the unit
 * itself (2026-11-30, kernel 7.2.0): DAC Playback Switch
 * on,on; DAC Reversed Playback Switch off,off; DAC Playback Volume 63 (0
 * dB); Line Out Playback Volume 18 (-19.5 dB); Line Out Playback Switch
 * on,on; Speaker Switch on; Headphone Jack off; Line Out Source Stereo.
 * That 18 is nobody's choice: no firmware for this board sets it. The
 * board's own tree has lineout-vol = <0x1f> (Anbernic's, as muOS and Knulli
 * ship it), muOS's saved mixer state has "lineout volume" 31, and ROCKNIX,
 * on this same mainline driver, uses the line out as its volume with 31 at
 * the top. Held at 18 the unit played 19.5 dB under all of them at every
 * position (register 0x310 read 0x0015e812 on a unit, 2026-12-24: 0x12 in
 * bits 4:0). So the line out is written to 31 (0 dB) and the DAC volume is
 * the level. The DAC switch is written because it is a register-backed DAPM
 * mixer switch (0x314) the driver does not initialise: it read on here, but
 * a reset state of 0 would silence the speaker however the volume moved. */
#define RG35XXSP_DAC_SWITCH_CTL      "DAC Playback Switch"
#define RG35XXSP_DAC_SWITCH_EN       1
#define RG35XXSP_LINEOUT_CTL         "Line Out Playback Volume"
#define RG35XXSP_LINEOUT_VOL         31
#define RG35XXSP_LINEOUT_SWITCH_CTL  "Line Out Playback Switch"
#define RG35XXSP_LINEOUT_EN          1

/* A volume kept while the line out was held at 18 and the window ended at 29
 * (1.1.2, 1.1.3-rc.1), as the nearest step that is not louder now, moved once
 * (rg35xxsp_volume.h). Steps 1 to 5 have none: the bottom step is 2 to 9 dB
 * over them, and still near -43 dB. tools/rg35xxsp-volume-check.c holds each
 * against both windows. */
#define RG35XXSP_VOL_FROM_OLD { 0, 1, 1, 1, 1, 1, 1, 1, 2, 3, 3, 4, 5, 6, 6, 7, 8, 9, 10, 11, 11 }

/* A USB-C DAC's software volume, as on the Pixel 2: the same control name
 * and scale, so the launcher's and Diatom's arithmetic and the ALSA
 * softvol in the SP's own asound.conf agree. The SP's port can be a host
 * on the ID pin (plastron's usbrole), so a DAC is reachable here. */
#define RG35XXSP_USB_CTL        "USB Playback Volume"
#define RG35XXSP_USB_RAW_MAX    255
#define RG35XXSP_USB_ATT_TOP    11
#define RG35XXSP_USB_ATT_BOTTOM 188

/* A new card starts at the middle of the volume, not at -73 dB or at the
 * codec's reset, so the first sound is heard and the first press moves from
 * a known place. */
#define RG35XXSP_VOL_DEFAULT    10

/* 2 dB down entering Diatom's audio, as the RK817 is: that figure was
 * measured against its speaker amplifier's clipping, not this codec's, so it
 * is a conservative start here and not a measurement. */
#define RG35XXSP_HEADROOM       0.7943f

/* The AXP717's charger, the power supply the SP's kernel registers for its
 * USB-C input (axp20x_usb_power.c's "axp20x-usb"). The Pixel 2's rk817
 * charger is not on this board. */
#define RG35XXSP_CHARGER_ONLINE "/sys/class/power_supply/axp20x-usb/online"

/* The backlight: 0..2499 (plastron/buildroot/board/rg35xxsp/dts's
 * brightness-levels, interpolated to that top). The twelve rungs are the
 * Pixel 2's geometric ladder (src/device/pixel2_levels.h) scaled to it: the
 * same ratios, the panel's top at 2499 and the floor at 88 (3.5% of it),
 * where this PWM's light is still plainly on.
 *
 * PANELGAMMA_FLOOR (17) is a rung of the Pixel 2's 0..255 backlight; used as
 * this device's dim floor it would be 0.7% of the panel, a black screen. */
#define RG35XXSP_BRIGHT_LADDER { 88, 127, 167, 225, 304, 412, 559, 755, 1010, 1372, 1853, 2499 }
#define RG35XXSP_BRIGHT_FLOOR 88
#define RG35XXSP_BRIGHT_TOP   2499

#endif
