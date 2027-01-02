/* SPDX-License-Identifier: GPL-3.0-only */
/* See albumvhs.h */
#include "albumvhs.h"

#include "db.h"
#include "i18n.h"
#include "tapeglass.h"

#include <stdbool.h>

#define KEY "album.vhs"

/* Read once: a clip's every frame asks */
static struct { bool read, page; album_vhs_is is; album_vhs_place where; } g;

static void as_it_is(void)
{
	const album_vhs_is is = album_vhs();

	tapeglass(g.page && g.where != ALBUM_VHS_PLAYS && (is == ALBUM_VHS_ALL || (is == ALBUM_VHS_CLIPS && g.where == ALBUM_VHS_OVER)));
}

void album_vhs_page(bool open) { g.page = open; g.where = ALBUM_VHS_PAGE; as_it_is(); }
void album_vhs_at(album_vhs_place where) { g.where = where; as_it_is(); }

album_vhs_is album_vhs(void)
{
	if (!g.read) {
		const int k = db_get_int(db_dev(), KEY, ALBUM_VHS_OFF);

		g.read = true;
		g.is = k < 0 || k >= ALBUM_VHS ? ALBUM_VHS_OFF : (album_vhs_is)k;
	}
	return g.is;
}

void album_vhs_turn(int d)
{
	g.is = (album_vhs_is)(((int)album_vhs() + d + ALBUM_VHS) % ALBUM_VHS);
	db_set_int(db_dev(), KEY, (int)g.is);
	as_it_is();
}

void album_vhs_shot(album_vhs_is is) { g.read = true; g.is = is; }

const char *album_vhs_word(void)
{
	static const str_id WORD[ALBUM_VHS] = { S_MENU_OFF_TITLE, S_ALBUM_VHS_CLIPS, S_ALBUM_VHS_ALL };

	return T(WORD[album_vhs()]);
}
