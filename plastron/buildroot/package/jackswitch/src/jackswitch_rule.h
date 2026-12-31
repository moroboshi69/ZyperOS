/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef JACKSWITCH_RULE_H
#define JACKSWITCH_RULE_H

/* jackswitch's rule for a card whose speaker is a pin of its own: which
 * cards those are, by the controls a card has, and what the pin is set to
 * for a state of the jack. No ALSA and no Linux header: jackswitch.c runs
 * it on the handheld, and ZyperOS's tools/rg35xxsp-features-check.c holds
 * its answers on any computer.
 *
 * The card: the Allwinner H616's own codec (mainline's sun4i-codec.c,
 * sun50i_h616_card_controls). It has no "Playback Mux". Its line out feeds
 * the board's speaker amplifier and its headphone jack alike, the kernel's
 * jack switch turns only the card's "Headphone" pin on and off, and the
 * speaker is the card's "Speaker" pin, "Speaker Switch" to ALSA: on, the
 * driver powers the amplifier; off, it does not, and with headphones in the
 * line out stays powered for the "Headphone" pin. alsa-ucm-conf moves the
 * sound on this card with that one switch (ucm2/Allwinner/sun4i-h616/
 * HiFi.conf: the Speaker device's EnableSequence sets it on and its
 * DisableSequence off, and the Headphones device, which conflicts with it,
 * sets nothing), and so does this. */

#include <string.h>

#define JS_SPEAKER_SWITCH "Speaker Switch"

/* Whether the speaker's pin is what moves the sound: a card with a "Speaker
 * Switch" and no "Playback Mux". A card with the mux is the RK817's, moved
 * by its mux, whatever else it has. */
static inline int js_speaker_pin_card(int has_playback_mux, int has_speaker_switch)
{
	return !has_playback_mux && has_speaker_switch;
}

/* The pin for a state of the jack: 1 connected (the speaker plays), 0 not.
 * `fixed` is one output for good, "SPK" or "HP" (zyaudio= on the kernel's
 * line or OUTPUT= in /etc/default/jackswitch), and NULL follows the jack:
 * the speaker off while headphones are in. Only with a `proven` jack
 * (jackswitch.c's JACK_PROVEN), as on the R36S's clones: a switch read the
 * wrong way round would leave the speaker silent with nothing in the jack. */
static inline int js_speaker_switch(const char *fixed, int proven, int headphones)
{
	if (fixed)
		return !strcmp(fixed, "SPK");
	return !(proven && headphones);
}

#endif
