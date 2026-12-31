/* SPDX-License-Identifier: GPL-3.0-only */
#include "pksend.h"

#include "portmenu.h"

#include <string.h>

void pk_send_init(struct pk_send *s)
{
	s->n = 0;
	s->over = false;
}

bool pk_send_file_in(const char *dir, const char *file)
{
	const size_t d = dir ? strlen(dir) : 0, l = strlen(SENDLINK_LIST);
	size_t i;

	if (!d || dir[0] != '/' || !file || strncmp(file, dir, d) != 0 || file[d] != '/' ||
	    strncmp(file + d + 1, SENDLINK_LIST, l) != 0)
		return false;
	file += d + 1 + l;
	for (i = 0; file[i] >= '0' && file[i] <= '9'; i++) {}
	/* A number as the keeper writes one: no sign, no zero in front, and
	 * no longer than an unsigned has digits */
	return i > 0 && i <= 10 && !file[i] && file[0] != '0';
}

size_t pk_send_feed(struct pk_send *s, const char *dir, const char *bytes, size_t len, bool *got,
                    unsigned *n, char *name, size_t name_cap, char *file, size_t file_cap)
{
	size_t at;

	*got = false;
	for (at = 0; at < len; at++) {
		if (bytes[at] != '\n') {
			if (s->n < sizeof s->line - 1) s->line[s->n++] = bytes[at];
			else s->over = true;
			continue;
		}
		if (!s->over) {
			s->line[s->n] = '\0';
			*got = sendlink_ask_read(s->line, n, name, name_cap, file, file_cap) && pk_send_file_in(dir, file);
		}
		s->n = 0;
		s->over = false;
		return at + 1;
	}
	return len;
}

enum sendlink_end pk_send_end(bool shown, int exited)
{
	if (!shown) return SENDLINK_REFUSED;
	switch (exited) {
	case PORT_MENU_SEND_SENT: return SENDLINK_SENT;
	case PORT_MENU_SEND_PART: return SENDLINK_PART;
	case PORT_MENU_SEND_REFUSED: return SENDLINK_REFUSED;
	default: return SENDLINK_NONE;
	}
}
