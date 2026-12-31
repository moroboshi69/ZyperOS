/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_MP4HELP_H
#define ZYPEROS_MP4HELP_H

/* Help in the media app (DESIGN.md 11.93): each section has its own, opened
 * from that section's menu and from every Details, as a list of pages, and Y
 * on a row of either opens the page the row is told of on. A page's parts
 * are one string each (res/strings/help.txt): a line is a sentence, a step
 * ("1. ") or, where it starts with buttons, those and what they do in two
 * columns. */
#include "app.h"

typedef enum {
	HELP_NONE, HELP_HOME, HELP_SEARCH, HELP_VIDEOS, HELP_MUSIC, HELP_BOOKS, HELP_CAPTURES, HELP_PHOTOS, HELP_CLIPS, HELP_SECTIONS
} help_section;

/* Its row's word in the section's menu: "Videos Help" */
const char *help_name(help_section s);
/* Whether the section tells of the row that reads `word` */
bool help_has(help_section s, const char *word);

/* One that is open, for a screen with a loop of its own */
typedef struct {
	help_section s;
	int  page, part;       /* the page, and the part to stand on once it is laid out; -1 for its top */
	bool open, listed;     /* a page, and not the list; and the list is behind it */
	float y, from;         /* how far a long page is scrolled, on its way from `from` since y_at */
	int  to, most;
	unsigned y_at, turn_at, in_at, out_at;
	struct { bool open; int page; float y; } was;   /* what the turn at turn_at is from */
	bool tape;             /* on the video tape with the picture (src/vidtape.h) */
} help;

/* At the row that reads `word`, or the list with NULL */
void help_open(help *h, help_section s, const char *word, bool tape);
/* This pass's keys: false once it is to go */
bool help_keys(help *h, app *a);
/* It goes down: true when it is gone */
bool help_gone(const help *h);
bool help_moves(const help *h);
/* Over what is drawn, or, on a tape, into what vidtape_draw draws next */
void help_draw(help *h, app *a);

/* All of it over one of MP4's screens, `under`: BOTTOM_CLOSED, or BOTTOM_GONE
 * when MP4 is to close (src/mpage.h) */
int help_run(app *a, help_section s, const char *word, void (*under)(app *a, void *ctx), void *ctx, bool tape);

/* A page for a shot: the list with `page` -1, a part's place in it */
void help_shot(app *a, help_section s, int page, int part);
/* One on the tape that vidtape_draw draws next */
void help_shot_tape(app *a, help_section s, int page);

#endif
