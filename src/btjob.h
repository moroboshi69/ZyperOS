/* SPDX-License-Identifier: GPL-3.0-only */
/* Bluetooth's slow work, off the launcher's loop.
 *
 * Turning Bluetooth on is up to 70 seconds of the system's script, a connect
 * up to 90 of bluetoothctl. All of it ran inside the frame that asked, so the
 * screen stood still. Now each is a job: this same program started again
 * beside the launcher (BTJOB_ARG, as MP4_FOLLOW_ARG), with the waits of bt.c
 * in it and nothing on the screen. It outlives the launcher, so a restart or
 * a game in the middle of a start changes nothing for it.
 *
 * The job says where it is in one small file, and the launcher reads that
 * (btjob_look): Bluetooth's page, MENU and a tile all see one state. A job
 * that dies is seen because its process is gone while its file says it is
 * running.
 *
 * And a job always ends. It is two processes: one does the work, the other
 * waits for it as long as all its steps' own bounds together (bt_work_limit),
 * then ends it, with everything it started, and says it failed.
 *
 * The system's script that starts and stops the stack is run by others too:
 * launch.sh, at boot, when Bluetooth was left on. It holds a lock while it
 * runs (BTJOB_LOCK), so its start is the same "turning on" whoever asked, for
 * as long as a start can take (BTJOB_SCRIPT_S). Past that it is a failure, and
 * the buttons work again: a new start waits for the lock and says so too.
 *
 * One job at a time. No SDL, and nothing of the device's: tools/bt-check.c
 * runs the whole of it with a stand-in for the work (btjob_work). */
#ifndef ZYPEROS_BTJOB_H
#define ZYPEROS_BTJOB_H

#include "bt.h"

#include <stdbool.h>

#define BTJOB_ARG  "--bt-job"
#define BTJOB_FILE "/tmp/zyperos_btjob"
/* /etc/init.d/bluetooth's: "start" or "stop" and the uptime it began at, in
 * seconds; after a start that failed, "failed". A system from before it
 * has none, and then only the jobs are known */
#define BTJOB_LOCK "/var/run/bluetooth.lock"
/* The script's longest: three tries at the chip, 21 s each with the power off
 * and on between, and what is before and after them */
#define BTJOB_SCRIPT_S 90

typedef enum {
	BTJOB_NONE,
	BTJOB_ON,
	BTJOB_OFF,
	BTJOB_PAIR,          /* pair `mac`, then connect it */
	BTJOB_CONNECT,
	BTJOB_DISCONNECT,
	BTJOB_FORGET,
	BTJOB_OTHERS         /* disconnect every headset but `mac` */
} btjob_kind;

typedef struct {
	long       id;           /* which job; 0 when there was none */
	btjob_kind kind;
	bool       running;
	bool       connecting;   /* BTJOB_PAIR's second half */
	bt_err     err;          /* once it ended */
	bool       told;         /* a failure somebody has shown */
	int        count;        /* BTJOB_OTHERS: how many were let go */
	char       mac[BT_MAC_MAX];
} btjob;

/* Start one and return at once. `root` and `userdata` are P_ROOT and
 * P_USERDATA. False when one is running, for an address that is not one, or
 * when it could not be started. */
bool btjob_start(btjob_kind kind, const char *mac, const char *root, const char *userdata);

/* The job that runs, or the last one that ran. Safe every frame: a small
 * read of a file in memory while one runs, and nothing once it has ended.
 * Never a fork. */
btjob btjob_look(void);

/* The line for a job that failed: its error's, and for one that died what its
 * kind failed at. "" when it did not. */
const char *btjob_why(const btjob *j);

typedef enum { BT_TURN_OFF, BT_TURN_UP, BT_TURN_ON, BT_TURN_DOWN, BT_TURN_FAILED } bt_turn_state;

/* Bluetooth's one state, for whoever shows it: off, turning on, on, turning
 * off, or a turn that failed, with its line in `why` (may be NULL), until
 * btjob_told: from then on what the adapter says. Safe
 * every frame: btjob_look, a look at the script's lock and one stat. */
bt_turn_state bt_turn_now(const char **why);

/* The last failure has been shown, a job's or the script's: it is told once,
 * wherever the player was when it happened. */
void btjob_told(void);

/* The work itself. `step` says a pair has come to its connect; `count` takes
 * BTJOB_OTHERS's. bt.c's is bt_work. */
typedef bt_err (*btjob_work)(btjob_kind kind, const char *mac, const char *root,
                             const char *userdata, void (*connecting)(void), int *count);
bt_err bt_work(btjob_kind kind, const char *mac, const char *root, const char *userdata,
               void (*connecting)(void), int *count);

int bt_work_limit(btjob_kind kind);

/* BTJOB_ARG's main, in the program started for the job; `limit` a kind's
 * longest in seconds */
int btjob_main(int argc, char *argv[], btjob_work work, int (*limit)(btjob_kind kind));

/* For the check: the state's file, the program to start, what stands for the
 * adapter and the script's lock; NULL leaves one as it is. Forgets the job known of, as a new
 * launcher does. */
void btjob_paths(const char *file, const char *program, const char *adapter,
                 const char *lock);

#endif
