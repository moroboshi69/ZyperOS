/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_ALBUMHELP_H
#define ZYPEROS_ALBUMHELP_H

/* Help in Album (DESIGN.md 11.68): Album's own, from its menu and from a
 * picture that is open, and a clip's, from a clip. A list of pages; Y on a row
 * of a menu opens the page that tells of that row. Up and Down go through a
 * page a line at a time, and the handheld it runs on is drawn beside the page
 * with the buttons of that line lit, turned to where they are. A page's parts
 * are one string each (res/strings/help.txt). */
#include "app.h"

typedef enum { HELP_ALBUM, HELP_CLIPS, HELP_SECTIONS } help_section;

/* Its name: "Album Help", a row of Album's menu */
const char *help_name(help_section s);
/* Whether the section tells of the row that reads `word` */
bool help_has(help_section s, const char *word);

/* One that is open, for a screen with a loop of its own */
typedef struct {
	help_section s;
	int  page, line;       /* the page, and the line in focus */
	bool open, listed;     /* a page, and not the list; and the list is behind it */
	float y, from;         /* how far a long page is scrolled, on its way from `from` since y_at */
	int  to, most;
	unsigned y_at, turn_at, in_at, out_at;
	struct { bool open; int page, line; float y; } was;   /* what the turn at turn_at is from */
	unsigned line_at;      /* when its line took the focus */
} help;

/* At the row that reads `word`, or the list with NULL */
void help_open(help *h, help_section s, const char *word);
/* This pass's keys: false once it is to go */
bool help_keys(help *h, app *a);
/* It goes down: true when it is gone */
bool help_gone(const help *h);
bool help_moves(const help *h);
/* Over what is drawn */
void help_draw(help *h, app *a);

/* All of it over one of Album's screens, `under`: BOTTOM_CLOSED, or BOTTOM_GONE
 * (src/mpage.h) where the screen is to go too */
int help_run(app *a, help_section s, const char *word, void (*under)(app *a, void *ctx), void *ctx);
/* What it drew the handheld with goes, before the renderer does */
void help_free(void);

/* A shot: the list with `page` below 0, else that page with its line `at` in focus */
void help_shot(app *a, help_section s, int page, int at);

#endif
