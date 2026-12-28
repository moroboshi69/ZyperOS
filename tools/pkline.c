/* SPDX-License-Identifier: GPL-3.0-only */
/* What an app says to portkeys on its one pipe. See pkline.h. */
#include "pkline.h"

#include "zyrun.h"

#include <string.h>

bool pk_line_motor_word(const char *word)
{
	return word && strcmp(word, ZYRUN_MOTOR_WORD) == 0;
}

void pk_line_motor(pk_rumble *r, bool allowed, const unsigned char *buf, size_t n, long now)
{
	if (allowed) pk_rumble_read(r, buf, n, now);
	/* Not taken, and read no more often for it: the pipe of an app that
	 * writes without end is looked at as rarely as any other's */
	else if (buf && n) r->read_next = now + PK_RUMBLE_READ_MS;
}

void pk_line_closed(pk_rumble *r, long now)
{
	r->read_next = now + PK_LINE_REOPEN_MS;
}

bool pk_line_paused(const unsigned char *buf, size_t n)
{
	size_t i;

	/* Not a whole number of records: nothing says where one begins */
	if (!buf || !n || n % ZYRUN_RUMBLE_RECORD) return false;
	for (i = 0; i < n; i += ZYRUN_RUMBLE_RECORD)
		if (buf[i] == ZYRUN_PAUSED_MARK && !buf[i + 1] && !buf[i + 2] && !buf[i + 3]) return true;
	return false;
}

bool pk_line_drain_more(int reads, long got)
{
	/* A read that was not full found the pipe's end */
	return reads < PK_LINE_DRAIN_READS && got >= PK_LINE_READ;
}

void pk_pause_begin(pk_pause *p, long now)
{
	p->t0 = now;
	p->done = false;
}

bool pk_pause_read(pk_pause *p, const unsigned char *buf, size_t n)
{
	if (pk_line_paused(buf, n)) p->done = true;
	return p->done;
}

int pk_pause_left(const pk_pause *p, long now)
{
	const long left = PK_PAUSE_MS - (now - p->t0);

	if (p->done || left <= 0) return 0;
	return left > PK_PAUSE_MS ? PK_PAUSE_MS : (int)left;
}
