/* SPDX-License-Identifier: GPL-3.0-only */
/* A row of what an app asks for (src/ds/askrow.h) */
#include "ds/askrow.h"

#include "design.h"
#include "ds/layout.h"
#include "home.h"         /* page_font: support */
#include "linebreak.h"
#include "theme.h"
#include "ui.h"

#include <string.h>

/* One row wherever a thing is listed: the page's and a question's are the
 * same height and have the same box for the picture */
_Static_assert(DS_APP_ASK_ROW == DS_CONFIRM_ASK_ROW && DS_APP_ASK_ART == DS_CONFIRM_ASK_ART,
               "a row of what an app asks for is one row on the page and in a question");

#define ASK_LINES 2
/* The sentence under the rows: the longest of the ten languages takes three
 * lines of a question's column on the narrowest canvas */
#define ASK_NOTE_LINES 5

typedef struct {
	int name_x, name_w, tag_w;
	bool under;                       /* the reason under the name */
	char lines[ASK_LINES][LB_LINE];
	int nlines, reason_w;
} ask_lay;

static void lay(const ds_ask_row *row, int w, int art, ask_lay *l)
{
	TTF_Font *fm = ui_font(UI_F_META), *fs = page_font(PAGE_ACTION);
	const char *reason = row->reason ? row->reason : "";

	memset(l, 0, sizeof *l);
	l->name_x = art > 0 ? art + DS_CONFIRM_ASK_GAP : 0;
	l->name_w = ui_text_width(fm, row->name ? row->name : "");
	l->tag_w = row->tag && *row->tag ? DS_HINT_GAP + ui_text_width(fs, row->tag) : 0;
	if (!*reason) return;
	l->reason_w = ui_text_width(fs, reason);
	l->under = true;
	l->nlines = ui_fill_lines(fs, reason, w - l->name_x, ASK_LINES, l->lines);
	if (l->nlines < 1) l->nlines = 1;
}

/* The lines of **support** a row has room for under its name: its reason's,
 * and one beside a picture whatever the reason, so every row with a picture
 * is the same height */
static int lines_under(const ask_lay *l, int art)
{
	return art > 0 && l->nlines < 1 ? 1 : l->nlines;
}

int ds_ask_row_height(const ds_ask_row *row, int w, int row_h, int art)
{
	ask_lay l;

	lay(row, w, art, &l);
	return row_h + lines_under(&l, art) * DS_LINE_SUPPORT;
}

void ds_ask_row_draw(SDL_Renderer *r, const ds_ask_row *row, int x, int y, int w, int row_h, int art)
{
	TTF_Font *fm = ui_font(UI_F_META), *fs = page_font(PAGE_ACTION);
	ask_lay l;
	int h, mid;

	lay(row, w, art, &l);
	h = row_h + lines_under(&l, art) * DS_LINE_SUPPORT;
	/* The name on its own line over the reason; with no reason, in the
	 * row's middle, where the picture's is */
	mid = l.under ? y + row_h / 2 : y + h / 2;
	if (art > 0) ds_pixel_draw(r, row->art, x, y + h / 2, art, 255);
	ui_text(r, fm, row->name ? row->name : "", x + l.name_x, ui_cap_y(fm, mid), -1, row->soft ? UI_TEXT_SOFT : UI_TEXT);
	if (l.tag_w)
		ui_text(r, fs, row->tag, x + l.name_x + l.name_w + DS_HINT_GAP, ui_cap_y(fs, mid), -1,
		        ui_col(theme()->accent_ink, 255));
	if (!row->reason || !*row->reason) return;
	/* Under the name, from the name's left; said whole to the host's check
	 * where it took two lines */
	if (l.nlines > 1) ui_fit_drawn(row->reason);
	for (int i = 0; i < l.nlines; i++)
		ui_text(r, fs, l.lines[i], x + l.name_x, ui_cap_y(fs, y + row_h + i * DS_LINE_SUPPORT + DS_LINE_SUPPORT / 2 - DS_RELATED),
		        -1, UI_TEXT_DIM);
}

int ds_ask_note_height(const char *note, int w)
{
	char lines[ASK_NOTE_LINES][LB_LINE];
	int n;

	if (!note || !*note) return 0;
	n = ui_fill_lines(page_font(PAGE_ACTION), note, w, ASK_NOTE_LINES, lines);
	return DS_RELATED + (n < 1 ? 1 : n) * DS_LINE_SUPPORT;
}

void ds_ask_note_draw(SDL_Renderer *r, const char *note, int x, int y, int w)
{
	TTF_Font *fs = page_font(PAGE_ACTION);
	char lines[ASK_NOTE_LINES][LB_LINE];
	int n;

	if (!note || !*note) return;
	n = ui_fill_lines(fs, note, w, ASK_NOTE_LINES, lines);
	/* drawn in lines, so said whole to the host's check */
	if (n > 1) ui_fit_drawn(note);
	for (int i = 0; i < n; i++)
		ui_text(r, fs, lines[i], x, ui_cap_y(fs, y + DS_RELATED + i * DS_LINE_SUPPORT + DS_LINE_SUPPORT / 2), -1, UI_TEXT_SOFT);
}
