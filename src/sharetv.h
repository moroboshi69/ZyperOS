/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_SHARETV_H
#define ZYPEROS_SHARETV_H
/* Share Screen on a TV, the launcher's side: starts and stops zycast
 * (src/zycast/main.c) for the TV the player picked, and says how it goes.
 *
 * As a share to browsers (screenshare.h), a share to a TV never outlives the
 * launcher that started it: zycast has the read end of a pipe that this
 * process holds the other end of, and a launcher that starts never takes a
 * share back, but ends one that it finds. zycast keeps its state in
 * SHARETV_STATE. The handheld's own address at the start is kept here, by
 * which a change of network is seen: the share ends then.
 *
 * A TV's address comes from the search on the network (src/zycast/
 * castfind.h). The caller gives one here only when it is in the handheld's
 * own subnet: nothing is ever started toward an address a packet named that
 * is somewhere else.
 *
 * No SDL and no system calls of its own: everything goes through screenshare_ops
 * (screenshare.h), which tools/sharetv-check.c fills with fakes. */
#include <stdbool.h>

#include "screenshare.h"

#define SHARETV_STATE "/tmp/zyperos-sharetv.state"

typedef enum {
	TV_OFF,
	TV_ASKING,       /* zycast runs, and the TV has not taken the picture yet */
	TV_ON,           /* the TV shows the handheld */
	TV_FAILED,       /* it ended by itself: sharetv_why says how, until sharetv_seen */
} tv_state;

typedef enum {
	TV_WHY_NONE,     /* stopped by the player, or with the screen */
	TV_WHY_CANNOT,   /* the TV cannot show a handheld's screen, or refused */
	TV_WHY_GONE,     /* the TV or the network went away */
	TV_WHY_TAKEN,    /* somebody started something else on the TV */
	TV_WHY_NO_PICTURE, /* the capture had no picture to give: nothing of the TV's, so no TV_FAILED */
} tv_why;

/* Where zycast is, the capture's socket, and the interface TVs are found on
 * (zycast holds its sockets to it; NULL on a computer's test); what this
 * process knew is forgotten. Until it is called, and on an image with no
 * zycast it never is (screenshare_tv_here, src/shareview_screen.c), the rest
 * here does nothing: no file is opened, and no share starts. */
void sharetv_use(const screenshare_ops *ops, const char *bin, const char *capture, const char *ifname);
/* Starts a share to the TV `name` at addr:port; one that runs is ended
 * first. `heavy` as screenshare_start's. False when zycast did not start. */
bool sharetv_start(const char *name, const char *addr, int port, bool heavy);
void sharetv_stop(void);
/* The same with no wait for zycast to be gone (it says goodbye to the TV for
 * up to half a second): for a moment that may not wait, as
 * screenshare_stop_now. One that still lives later is ended for good. */
void sharetv_stop_now(void);
/* As screenshare_settle: before the launcher leaves, a zycast that was told
 * to end and still lives is ended for good */
void sharetv_settle(void);
/* Looks at the share, at most four times a second: ends one that is not this
 * launcher's, and tells how this one's goes and ends (ops->notice:
 * SCREENSHARE_TV_ON, SCREENSHARE_TV_STOPPED) */
void sharetv_tick(unsigned now_ms);
tv_state sharetv_state(void);
tv_why sharetv_why(void);
/* The failure was shown: TV_FAILED becomes TV_OFF */
void sharetv_seen(void);
/* The TV's name, "" while off; and whether the TV is too far behind to play on now */
const char *sharetv_name(void);
bool sharetv_slow(void);
/* Sound goes out to the TV that shows the handheld. False in a share's first
 * moments too, until the first of it went out. */
bool sharetv_sound(void);

#endif
