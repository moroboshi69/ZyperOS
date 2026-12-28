/* SPDX-License-Identifier: GPL-3.0-only */
/* How long a sound waits between a program and the sound card, on a handheld:
 * the delay of the system's mix, for the SDK's page on sound (sdk/docs/sound.md).
 *
 *   mixdelay [PCM] [SECONDS]      "default" and 3
 *
 * It opens the PCM as SDL2's ALSA output does for a program that asks for N
 * samples (a period near N, two periods, all of it filled), at 48000 Hz and
 * two channels, for N of 2048, 1024, 512 and 256, and plays silence. After
 * each write it asks how many frames are ahead of the next one
 * (snd_pcm_delay: every step between here and the card, the mix's own queue
 * too; the card's converter, about a millisecond, is not in it). Run it with
 * an app's ALSA_CONFIG_PATH for an app's chain, the equalizer and the boost
 * in it (sd/zyperos/eq-port.sh).
 *
 * A line an N: what was given, then the milliseconds a sound made now waits,
 * the least, the middle and the most, and how often the output ran dry. */
#include <alsa/asoundlib.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE 48000
#define READS 8192

static int by_size(const void *a, const void *b)
{
	const long x = *(const long *)a, y = *(const long *)b;

	return (x > y) - (x < y);
}

static int measure(const char *name, unsigned want, int seconds)
{
	static short quiet[2 * 16384];
	static long delay[READS];
	snd_pcm_hw_params_t *hw;
	snd_pcm_sw_params_t *sw;
	snd_pcm_uframes_t period = want, buffer = 0;
	snd_pcm_sframes_t ahead;
	unsigned rate = RATE, periods = 2;
	int err, n = 0, dry = 0, i, writes, skip;
	snd_pcm_t *pcm;

	if ((err = snd_pcm_open(&pcm, name, SND_PCM_STREAM_PLAYBACK, 0)) < 0) {
		fprintf(stderr, "mixdelay: %s: %s\n", name, snd_strerror(err));
		return 1;
	}
	snd_pcm_hw_params_alloca(&hw);
	snd_pcm_sw_params_alloca(&sw);
	if ((err = snd_pcm_hw_params_any(pcm, hw)) < 0 ||
	    (err = snd_pcm_hw_params_set_access(pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED)) < 0 ||
	    (err = snd_pcm_hw_params_set_format(pcm, hw, SND_PCM_FORMAT_S16_LE)) < 0 ||
	    (err = snd_pcm_hw_params_set_channels(pcm, hw, 2)) < 0 ||
	    (err = snd_pcm_hw_params_set_rate_near(pcm, hw, &rate, NULL)) < 0 ||
	    (err = snd_pcm_hw_params_set_period_size_near(pcm, hw, &period, NULL)) < 0 ||
	    (err = snd_pcm_hw_params_set_periods_min(pcm, hw, &periods, NULL)) < 0 ||
	    (err = snd_pcm_hw_params_set_periods_first(pcm, hw, &periods, NULL)) < 0 || (err = snd_pcm_hw_params(pcm, hw)) < 0 ||
	    (err = snd_pcm_hw_params_get_buffer_size(hw, &buffer)) < 0 || (err = snd_pcm_sw_params_current(pcm, sw)) < 0 ||
	    (err = snd_pcm_sw_params_set_avail_min(pcm, sw, period)) < 0 ||
	    (err = snd_pcm_sw_params_set_start_threshold(pcm, sw, 1)) < 0 || (err = snd_pcm_sw_params(pcm, sw)) < 0) {
		printf("  %4u asked: refused, %s\n", want, snd_strerror(err));
		snd_pcm_close(pcm);
		return 0;
	}
	if (period > sizeof quiet / sizeof *quiet / 2) period = sizeof quiet / sizeof *quiet / 2;
	writes = (int)(rate * (unsigned)seconds / period);
	/* The first quarter second fills what is empty at the start */
	skip = (int)(rate / 4 / period);
	for (i = 0; i < writes; i++) {
		if ((err = (int)snd_pcm_writei(pcm, quiet, period)) < 0) {
			dry++;
			if (snd_pcm_recover(pcm, err, 1) < 0) break;
			continue;
		}
		if (i >= skip && n < READS && snd_pcm_delay(pcm, &ahead) == 0) delay[n++] = ahead;
	}
	snd_pcm_drop(pcm);
	snd_pcm_close(pcm);
	if (!n) {
		printf("  %4u asked: no delay was given\n", want);
		return 0;
	}
	qsort(delay, (size_t)n, sizeof *delay, by_size);
	printf("  %4u asked: period %lu, buffer %lu, %u Hz: %.1f / %.1f / %.1f ms, ran dry %d times\n", want, (unsigned long)period,
	       (unsigned long)buffer, rate, delay[0] * 1000.0 / rate, delay[n / 2] * 1000.0 / rate, delay[n - 1] * 1000.0 / rate, dry);
	return 0;
}

int main(int argc, char **argv)
{
	static const unsigned N[] = { 2048, 1024, 512, 256 };
	const char *name = argc > 1 ? argv[1] : "default";
	const int seconds = argc > 2 && atoi(argv[2]) > 0 ? atoi(argv[2]) : 3;
	size_t i;

	printf("%s, %d s each: least / middle / most\n", name, seconds);
	for (i = 0; i < sizeof N / sizeof *N; i++)
		if (measure(name, N[i], seconds)) return 1;
	return 0;
}
