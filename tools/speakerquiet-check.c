/* SPDX-License-Identifier: GPL-3.0-only */
/* When the handheld's own speaker is silent because a TV plays its sound
 * (src/speakerquiet.h), on a computer: every combination of the level, the
 * mute, the quiet, whether the jack can be read and is known now, and where the sound goes; what counts as a TV that watches,
 * from zycast's state file and whether its program lives; and that the quiet
 * ends by itself when it does not.
 *
 * It includes src/sharetv.h too, whose SHARETV_STATE is the same file: two
 * names that differ stop this build. The share's own state is made in a
 * scratch file, never in the real one. No sound, no codec. */
#include "../src/sharetv.h"
#include "../src/speakerquiet.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

static int fails;

static void ck(bool ok, const char *what)
{
	if (!ok) { printf("  FAIL %s\n", what); fails++; }
}

static void decision(void)
{
	printf("the cut, in every combination:\n");
	for (int level = 0; level <= 20; level++)
		for (int bits = 0; bits < 96; bits++) {
			const bool muted = bits & 1, quiet = bits & 2, dac = bits & 4, bt = bits & 8, all = bits & 16;
			const int jack = bits / 32 - 1;                 /* not known, none in, a plug in */
			const bool speaker = jack == 0 && !dac && !bt;
			const bool cut = spkquiet_cut(level, muted, spkquiet_cuts(quiet, all, jack, dac, bt));

			if (level == 0 || muted) ck(cut, "position 0 and the mute cut every output, as ever");
			else if (!quiet) ck(!cut, "no TV: the level is heard");
			else if (speaker) ck(cut, "a TV plays: the speaker is silent");
			else if (dac || bt) ck(!cut, "a TV plays: a DAC and a headset go on, the jack read or not");
			else if (all) ck(cut, "a TV plays, no jack read: headphones are silent with the speaker, whatever its line says");
			else if (jack < 0) ck(!cut, "a TV plays, the jack should be read and is not known: nothing is cut");
			else ck(!cut, "a TV plays, the jack read: headphones go on");
		}
}

static void state_file(void)
{
	printf("zycast's state:\n");
	ck(sharetv_watching_pid("pid 412\nstate watching\nwhy -\nslow 0\nrtt 9\nwaiting 2\nsound 1\nbeat 30\n") == 412, "watching with sound, and its pid");
	ck(!sharetv_watching_pid("pid 412\nstate watching\nwhy -\nslow 0\nrtt 9\nwaiting 2\nsound 0\nbeat 30\n"), "a picture and no sound: the TV plays nothing");
	ck(!sharetv_watching_pid("pid 412\nstate watching\nwhy -\n"), "no word on the sound is no sound");
	ck(!sharetv_watching_pid("pid 412\nstate connecting\nwhy -\nsound 1\n"), "connecting: the TV plays nothing yet");
	ck(!sharetv_watching_pid("pid 412\nstate ended\nwhy silent\nsound 1\n"), "ended");
	ck(!sharetv_watching_pid("pid 412\nsound 1\nstate watching"), "a line cut short");
	ck(!sharetv_watching_pid("pid 412\nstate watchingx\nsound 1\n"), "another word");
	ck(!sharetv_watching_pid("pid 1\nstate watching\nsound 1\n") && !sharetv_watching_pid("pid 0\nstate watching\nsound 1\n") &&
	   !sharetv_watching_pid("pid -5\nstate watching\nsound 1\n"), "no pid that kill() reads as something else");
	ck(!sharetv_watching_pid("") && !sharetv_watching_pid("state watching\nsound 1\n"), "no pid at all");
	ck(sharetv_beat("pid 412\nstate watching\nsound 1\nbeat 30\n") == 30 && !sharetv_beat("pid 412\nstate watching\n"), "its beat, 0 for none");
}

static void put(const char *file, long pid, const char *state)
{
	FILE *f = fopen(file, "w");

	if (!f) { ck(false, "a scratch file"); return; }
	fprintf(f, "pid %ld\nstate %s\nwhy -\nslow 0\nrtt 0\nwaiting 0\nsound 1\nbeat 4\n", pid, state);
	fclose(f);
}

static void lives(void)
{
	char file[] = "/tmp/speakerquiet-check.XXXXXX";
	int fd = mkstemp(file);
	pid_t gone;

	printf("whether it lives:\n");
	if (fd < 0) { ck(false, "a scratch file"); return; }
	close(fd);
	put(file, (long)getpid(), "watching");
#ifdef __linux__
	ck(!sharetv_watching_in(file), "a live program that is no zycast: a pid given again");
	prctl(PR_SET_NAME, "zycast");
#else
	puts("  skipped: a pid given again, no /proc here");
#endif
	ck(sharetv_watching_in(file), "a live zycast that watches");
	put(file, (long)getpid(), "ended");
	ck(!sharetv_watching_in(file), "a live one that ended");
	if ((gone = fork()) == 0) _exit(0);
	waitpid(gone, NULL, 0);
	put(file, (long)gone, "watching");
	ck(!sharetv_watching_in(file), "one killed with its state left at watching");
	unlink(file);
	ck(!sharetv_watching_in(file), "no state at all, as after a restart");
}

/* The times alone: the look itself is the state file's, above */
static void looks(void)
{
	spkquiet q = { 0 };

	printf("the looks:\n");
	ck(!spkquiet_holds(&q, 5), "never asked for: not quiet, and nothing looked at");
	ck(!q.looked, "...nothing at all");
	q = (spkquiet){ .asked = true, .watching = true, .looked = true, .at = 1000 };
	ck(spkquiet_holds(&q, 1000 + SPKQUIET_LOOK_MS - 1) && q.at == 1000, "between two looks: as it was");
	spkquiet_holds(&q, 1000 + SPKQUIET_LOOK_MS);
	ck(q.at == 1000 + SPKQUIET_LOOK_MS, "a second on: looked at again");
	q = (spkquiet){ .asked = true, .watching = true, .looked = true, .at = 0xffffff00u };
	spkquiet_holds(&q, 0xffffff00u + SPKQUIET_LOOK_MS);
	ck(q.at == 0xffffff00u + SPKQUIET_LOOK_MS, "over the clock's turn too");
	spkquiet_ask(&q, false, false);
	ck(!spkquiet_holds(&q, 7), "asked no more: plays at once");
	spkquiet_ask(&q, true, false);
	ck(!q.looked && !q.all, "asked again: looked at anew, the speaker alone");
	spkquiet_ask(&q, true, true);
	ck(q.asked && q.all, "asked where no jack is read: headphones too");
}

/* A zycast that lives and hangs: its state stays at watching, its beat stands still */
static void beats(void)
{
	spkquiet q = { 0 };
	unsigned t = 0xfffff000u;           /* over the clock's turn */

	printf("the beat:\n");
	spkquiet_ask(&q, true, false);
	for (unsigned i = 1; i <= 20; i++, t += SPKQUIET_LOOK_MS) {
		spkquiet_saw(&q, 412, i, t);
		ck(q.watching, "it goes up: the TV plays");
	}
	/* Its last beat was found at t - 1 s; looked at ten times a second from
	 * here, as a held volume key does through spkquiet_ask */
	for (unsigned ms = 0; ms < SPKQUIET_BEAT_MS - SPKQUIET_LOOK_MS; ms += 100) {
		spkquiet_ask(&q, true, false);
		spkquiet_saw(&q, 412, 20, t + ms);
		ck(q.watching, "it stands still for less than five seconds: many looks are no longer time");
	}
	spkquiet_saw(&q, 412, 20, t + SPKQUIET_BEAT_MS - SPKQUIET_LOOK_MS);
	ck(!q.watching, "it stood still for five seconds: the speaker plays");
	spkquiet_ask(&q, true, false);
	spkquiet_saw(&q, 412, 20, t + SPKQUIET_BEAT_MS);
	ck(!q.watching, "asked for again, it still hangs");
	spkquiet_saw(&q, 412, 21, t + 6000);
	ck(q.watching, "it goes on: quiet again");
	spkquiet_saw(&q, 412, 90, t + 90000);
	ck(q.watching, "not looked at for a while, and it went up meanwhile");
	spkquiet_saw(&q, 0, 0, t + 91000);
	ck(!q.watching, "gone");
	spkquiet_saw(&q, 500, 90, t + 99000);
	ck(q.watching, "another zycast at the same beat is a new one");
}

int main(void)
{
	decision();
	state_file();
	lives();
	looks();
	beats();
	if (fails) { printf("speakerquiet-check: %d failed\n", fails); return 1; }
	printf("speakerquiet-check: ok\n");
	return 0;
}
