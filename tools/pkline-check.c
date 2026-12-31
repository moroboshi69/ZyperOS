/* SPDX-License-Identifier: GPL-3.0-only */
/* What an app says to portkeys on its one pipe (tools/pkline.h): the rules
 * alone, on bytes and times given by hand. */
#include "pkline.h"

#include "zyrun.h"

#include <stdio.h>
#include <string.h>

static int fails;
#define CK(ok, ...) do { if (ok) printf("  ok   "); else { printf("  FAIL "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)

int main(void)
{
	static const unsigned char paused[4] = { ZYRUN_PAUSED_MARK, 0, 0, 0 };
	static const unsigned char wish[4] = { ZYRUN_RUMBLE_MARK, 80, 200, 0 };
	unsigned char buf[PK_LINE_READ * 2];
	pk_rumble r;
	pk_pause p;
	int reads;

	printf("the word \"the pause is taken\"\n");
	CK(ZYRUN_PAUSED_MARK != ZYRUN_RUMBLE_MARK && sizeof paused == ZYRUN_RUMBLE_RECORD,
	   "it is a record of the pipe's own size, with a mark that is not the motor's");
	CK(pk_line_paused(paused, 4), "the mark and three zero bytes: the word");
	memcpy(buf, wish, 4);
	memcpy(buf + 4, paused, 4);
	CK(pk_line_paused(buf, 8), "after a wish for the motor in the same read: the word");
	CK(!pk_line_paused(wish, 4), "a wish for the motor alone is no such word");
	CK(!pk_line_paused(paused, 3) && !pk_line_paused(paused, 0) && !pk_line_paused(NULL, 4),
	   "three of its four bytes, nothing, no bytes at all: not the word");
	memcpy(buf, paused, 4);
	buf[4] = ZYRUN_PAUSED_MARK;
	CK(!pk_line_paused(buf, 5), "the word and one byte more: no whole number of records, so nothing of the read is taken");
	memcpy(buf, paused, 4);
	buf[1] = 1;
	CK(!pk_line_paused(buf, 4), "the mark with another byte after it: not the word");
	buf[1] = 0;
	buf[3] = 0x80;
	CK(!pk_line_paused(buf, 4), "or with its last byte set");
	memset(buf, ZYRUN_PAUSED_MARK, sizeof buf);
	CK(!pk_line_paused(buf, PK_LINE_READ), "a read full of the mark alone is not the word either");

	printf("the motor's wish, by what launch.sh said of the app\n");
	CK(pk_line_motor_word("motor") && !pk_line_motor_word(NULL) && !pk_line_motor_word("") &&
	   !pk_line_motor_word("Motor") && !pk_line_motor_word("motor ") && !pk_line_motor_word("yes") && !pk_line_motor_word("1"),
	   "allowed is the one word \"motor\": no word, an empty one, other capitals, a space after it, \"yes\" and \"1\" are all no");
	pk_rumble_init(&r, 1000);
	pk_line_motor(&r, false, wish, 4, 1000);
	CK(!pk_rumble_wishes(&r) && pk_rumble_step(&r, 1000, 100).what == PK_RUMBLE_KEEP && !r.took,
	   "an app that was NOT allowed the motor writes a true wish: it is dropped, and the motor is told nothing");
	CK(!pk_rumble_reads(&r, 1000 + PK_RUMBLE_READ_MS - 1) && pk_rumble_reads(&r, 1000 + PK_RUMBLE_READ_MS),
	   "and its pipe is read no more often for it: once in %d ms, as an allowed app's", PK_RUMBLE_READ_MS);
	pk_line_motor(&r, pk_line_motor_word("moto"), wish, 4, 1001);
	CK(!pk_rumble_wishes(&r), "and so with a word that is not clear");
	pk_line_motor(&r, pk_line_motor_word("motor"), wish, 4, 1100);
	CK(pk_rumble_wishes(&r) && pk_rumble_step(&r, 1100, 100).what == PK_RUMBLE_RUN,
	   "an app that was allowed it: the same bytes are a wish, and the motor runs");
	pk_rumble_init(&r, 2000);
	memcpy(buf, wish, 4);
	memcpy(buf + 4, paused, 4);
	pk_line_motor(&r, true, buf, 8, 2000);
	CK(pk_rumble_wishes(&r) && r.took == 1 && r.dropped == 1,
	   "the word in a read with a wish: the motor's reader takes the wish and drops the other record");

	printf("an app that closes its end of the pipe\n");
	{
		long t;
		int opened = 0;

		pk_rumble_init(&r, 3000);
		/* A second of an app that opens and closes without end: the loop
		 * looks every millisecond, and each look that asks the pipe finds
		 * it closed */
		for (t = 3000; t < 4000; t++)
			if (pk_rumble_reads(&r, t)) {
				pk_line_closed(&r, t);
				opened++;
			}
		CK(opened == 1, "in a second of an app that opens and closes it without end, the pipe is opened anew once (%d)", opened);
		CK(!pk_rumble_reads(&r, 3000 + PK_LINE_REOPEN_MS - 1) && pk_rumble_reads(&r, 3000 + PK_LINE_REOPEN_MS),
		   "and asked again %d ms after it closed, no sooner", PK_LINE_REOPEN_MS);
		CK(pk_rumble_wait(&r, 3000 + PK_LINE_REOPEN_MS + 5) < 0,
		   "with nothing running and no wish waiting, nothing makes the loop wake for the pipe: an app that is quiet costs no pass");
	}

	printf("the pipe emptied before a pause\n");
	CK(pk_line_drain_more(0, PK_LINE_READ) && pk_line_drain_more(1, PK_LINE_READ), "a full read: read once more");
	CK(!pk_line_drain_more(1, PK_LINE_READ - 1) && !pk_line_drain_more(1, 4) && !pk_line_drain_more(1, 0) && !pk_line_drain_more(1, -1),
	   "a read that was not full, an empty one, a closed pipe or an error: the pipe is empty, no more reads");
	for (reads = 0; pk_line_drain_more(reads, PK_LINE_READ); reads++) {}
	CK(reads == PK_LINE_DRAIN_READS, "an app that writes without end, every read full: %d reads and no more, %d bytes at the most",
	   PK_LINE_DRAIN_READS, PK_LINE_DRAIN_READS * PK_LINE_READ);

	printf("the wait for the word\n");
	pk_pause_begin(&p, 5000);
	CK(pk_pause_left(&p, 5000) == PK_PAUSE_MS && pk_pause_left(&p, 5040) == PK_PAUSE_MS - 40, "it lasts %d ms at the most", PK_PAUSE_MS);
	CK(!pk_pause_read(&p, wish, 4) && !pk_pause_read(&p, paused, 3) && pk_pause_left(&p, 5050) == PK_PAUSE_MS - 50,
	   "a wish for the motor and half a word change nothing: the wait goes on");
	CK(pk_pause_read(&p, paused, 4) && pk_pause_left(&p, 5051) == 0, "the word: done, at once");
	pk_pause_begin(&p, 6000);
	CK(pk_pause_left(&p, 6000 + PK_PAUSE_MS - 1) == 1 && pk_pause_left(&p, 6000 + PK_PAUSE_MS) == 0 && pk_pause_left(&p, 6000 + 5000) == 0,
	   "no word (an older library, a busy app, a closed pipe): over after %d ms, as before there was the word", PK_PAUSE_MS);
	CK(pk_pause_left(&p, 5990) == PK_PAUSE_MS, "a clock that reads earlier than its start never makes the wait longer than that");
	pk_pause_begin(&p, 7000);
	memset(buf, 0xff, sizeof buf);
	CK(!pk_pause_read(&p, buf, PK_LINE_READ) && !pk_pause_read(&p, buf, 7) && !p.done,
	   "an app that writes anything else without end: never the word, and the wait still ends at its time");
	pk_pause_begin(&p, 8000);
	CK(!p.done && pk_pause_left(&p, 8000) == PK_PAUSE_MS, "a word of an earlier pause does not stand for the next: each wait starts with none");

	printf("pkline: %d failed\n", fails);
	return fails != 0;
}
