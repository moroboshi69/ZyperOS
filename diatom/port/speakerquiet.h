/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* Vendored from ZyperOS src/speakerquiet.h, which is where it is changed: the
 * launcher, this port and portkeys cut the speaker by the same rule. Copy it
 * back here whole, below this note, when it changes there: make check fails
 * while the two differ (tools/check-copies.py). */
#ifndef ZYPEROS_SPEAKERQUIET_H
#define ZYPEROS_SPEAKERQUIET_H

/* The handheld's own speaker silent while a TV plays its sound (Share Screen
 * on a TV, src/sharetv.h). The TV is about a quarter of a second behind, so
 * the two together are an echo in the room.
 *
 * Whoever writes the codec's level goes by this file: the launcher
 * (src/device/), Diatom in a game (diatom/port/speakerquiet.h, a copy of this
 * one) and portkeys over a port. The speaker is cut as position 0 cuts it,
 * by the codec's own controls. The share reads the sound before those, where
 * all programs are mixed, so the TV's sound stays whole. The player's level
 * is not touched, and comes back by itself.
 *
 * Only the speaker. Headphones in the jack, a USB-C DAC and a Bluetooth
 * headset go on playing: the room does not hear them. A handheld whose jack
 * cannot be read (the R36S's) does not know its headphones from its speaker,
 * so there the codec is cut whole, headphones too (`all`; the profile's
 * SPEAKER_QUIET_ALL), and the DAC and the headset still go on. A DAC's level
 * is never moved for this: the share takes the DAC's software volume off
 * again, and at position 0 there is nothing left to take it off.
 *
 * It ends by itself. Being asked for is not enough: the quiet holds while
 * the share's program lives, says that the TV is watching and that sound
 * goes out to it, and works, looked at again once a second by whoever has
 * the level. So a TV that went away or that takes no sound, or a share or a
 * launcher that crashed or hangs, never leaves a handheld without sound.
 *
 * Over a port there is no share, so no quiet either: the launcher ends one,
 * and gives the speaker back, before it leaves for a port
 * (src/shareview_screen.h, screenshare_leave). portkeys, which alone has the
 * level there, goes by this file all the same: if a share is ever found over
 * a port, the speaker is still given back when the TV goes away.
 *
 * Nothing of it is a setting: two files in /tmp, gone at a restart. */

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

/* zycast's state (src/zycast/main.c), the same name as in src/sharetv.h */
#define SHARETV_STATE "/tmp/zyperos-sharetv.state"
/* Here while the launcher asks for the quiet. A file, because the launcher
 * makes way for a port, and portkeys, which has the level then, has nobody to
 * ask. A launcher that starts takes it away before its first write of the
 * level (screenshare_sound_start): the share it was for is over. */
#define SPKQUIET_FILE "/tmp/zyperos-share.quiet"
/* How often the share is looked at while the quiet is asked for */
#define SPKQUIET_LOOK_MS 1000u
/* zycast's beat goes up once a second. One that stood still this long is a
 * zycast that hangs, and says "watching" for ever: five looks. In time and
 * not in looks, as a held volume key looks at every step */
#define SPKQUIET_BEAT_MS 5000u

/* ---- the decision ---------------------------------------------------------- */

/* Whether the quiet cuts the output now: never a USB-C DAC (`dac`) or a
 * Bluetooth headset (`bt`), and headphones in the jack only where the jack
 * cannot be read (`all`), whatever its line says there. `jack` is what the
 * jack's switch says: 1 a plug in, 0 none, -1 not known (its input node was
 * not found, or a read of it failed). Where it should be read and is not
 * known, nothing is cut: an echo in the room is better than headphones that
 * are silent for no reason the player can see. */
static inline bool spkquiet_cuts(bool quiet, bool all, int jack, bool dac, bool bt)
{
	return quiet && (all || jack == 0) && !dac && !bt;
}

/* Whether the codec's output is cut: position 0 or the mute (`muted`), which
 * cut the headphones too, or the quiet speaker (`cuts`, spkquiet_cuts) */
static inline bool spkquiet_cut(int level, bool muted, bool cuts)
{
	return level <= 0 || muted || cuts;
}

/* ---- whether a TV is watching ---------------------------------------------- */

/* The pid in zycast's state `text` when it says the TV is watching and that
 * sound goes out to it, else 0. "watching" alone is the picture: with the
 * speaker cut for a TV that plays no sound, nothing would be heard at all */
static inline long sharetv_watching_pid(const char *text)
{
	const char *state = strstr(text, "\nstate ");
	long pid = 0;

	if (sscanf(text, "pid %ld\n", &pid) != 1 || pid <= 1) return 0;
	return state && !strncmp(state + 7, "watching\n", 9) && strstr(text, "\nsound 1\n") ? pid : 0;
}

/* The beat in zycast's state `text`, 0 for none */
static inline unsigned sharetv_beat(const char *text)
{
	const char *beat = strstr(text, "\nbeat ");
	unsigned n = 0;

	return beat && sscanf(beat, "\nbeat %u\n", &n) == 1 ? n : 0;
}

/* That pid lives and is a `name`, one of the share's own programs (zycast,
 * zystream): a pid is given to another program in time */
static inline bool screenshare_alive(long pid, const char *name)
{
	if (pid <= 1 || (kill((pid_t)pid, 0) != 0 && errno != EPERM)) return false;
#ifdef __linux__
	{
		char path[48], comm[16] = "";
		ssize_t n;
		int fd;

		snprintf(path, sizeof path, "/proc/%ld/comm", pid);
		if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) return false;
		n = read(fd, comm, sizeof comm - 1);
		close(fd);
		return n > 0 && !strncmp(comm, name, strlen(name));
	}
#else
	(void)name;
	return true;
#endif
}

/* The pid of a zycast that lives and whose TV plays the sound, by its state
 * in `file`, else 0; and its beat */
static inline long sharetv_look_in(const char *file, unsigned *beat)
{
	char text[256];
	int fd = open(file, O_RDONLY | O_CLOEXEC);
	ssize_t n;
	long pid;

	*beat = 0;
	if (fd < 0) return 0;
	n = read(fd, text, sizeof text - 1);
	close(fd);
	if (n <= 0) return 0;
	text[n] = '\0';
	*beat = sharetv_beat(text);
	pid = sharetv_watching_pid(text);
	return screenshare_alive(pid, "zycast") ? pid : 0;
}

static inline bool sharetv_watching_in(const char *file)
{
	unsigned beat;

	return sharetv_look_in(file, &beat) != 0;
}

/* A TV shows the handheld now, and plays its sound */
static inline bool sharetv_watching(void) { return sharetv_watching_in(SHARETV_STATE); }

/* ---- the quiet, as each of the three keeps it ------------------------------ */

typedef struct {
	bool     asked;       /* the launcher wants the speaker quiet */
	bool     all;         /* headphones in the jack too: it cannot be read */
	bool     watching;    /* and a TV watched at the last look */
	bool     looked;
	unsigned at;          /* that look, in ms */
	long     pid;         /* the zycast of the last look that found one */
	unsigned beat, beat_at;   /* its beat, and the look that first found it so, in ms */
} spkquiet;

/* Asked for or not; the share is looked at anew. Its beat is kept: portkeys
 * asks at every write of the level, and a zycast that hangs stays one */
static inline void spkquiet_ask(spkquiet *q, bool on, bool all)
{
	q->asked = on;
	q->all = all;
	q->looked = false;
}

/* What a look at `now_ms` found: `pid` the zycast whose TV plays the sound, 0
 * for none, and its beat. A new one's first beat counts as one that moved. */
static inline void spkquiet_saw(spkquiet *q, long pid, unsigned beat, unsigned now_ms)
{
	if (pid && (pid != q->pid || beat != q->beat)) {
		q->pid = pid;
		q->beat = beat;
		q->beat_at = now_ms;
	}
	q->watching = pid && now_ms - q->beat_at < SPKQUIET_BEAT_MS;
	q->at = now_ms;
	q->looked = true;
}

/* Whether it holds now, the share looked at once a second at most */
static inline bool spkquiet_holds(spkquiet *q, unsigned now_ms)
{
	if (!q->asked) return false;
	if (!q->looked || now_ms - q->at >= SPKQUIET_LOOK_MS) {
		unsigned beat;
		const long pid = sharetv_look_in(SHARETV_STATE, &beat);

		spkquiet_saw(q, pid, beat, now_ms);
	}
	return q->watching;
}

/* The launcher's word, kept for portkeys: '1' for
 * the speaker, 'a' for all the codec plays. portkeys has no profile to ask
 * which of the two this handheld is. */
static inline void spkquiet_keep(bool on, bool all)
{
	int fd;

	if (!on) {
		unlink(SPKQUIET_FILE);
		return;
	}
	fd = open(SPKQUIET_FILE, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
	if (fd < 0 || write(fd, all ? "a\n" : "1\n", 2) != 2)
		fprintf(stderr, "audio: %s cannot be written (%s): the speaker plays over a port\n",
		        SPKQUIET_FILE, strerror(errno));
	if (fd >= 0) close(fd);
}

static inline bool spkquiet_kept(bool *all)
{
	char c = 0;
	int fd = open(SPKQUIET_FILE, O_RDONLY | O_CLOEXEC);

	*all = false;
	if (fd < 0) return false;
	if (read(fd, &c, 1) != 1) c = 0;
	close(fd);
	*all = c == 'a';
	return c == '1' || c == 'a';
}

#endif
