CHECKS += check-twosaves
#| A pick on Two Saves (`src/syncconfl.c`, `src/syncolder.c`) ended at every step of it, in each way
#| exFAT and FAT32 can leave that step: the other one picked, this one kept, an older copy put back.
#| After each the game has a whole save, both are whole on the card, no part of one is listed as an
#| older copy and no two names are one data; the same pick again ends it with nothing left over,
#| and a pick that has no question left is ended by itself. A note of an older copy removes a part
#| alone, never a whole copy, and a save written whole that has no name yet is kept. Where any two
#| files of a game, the save, a conflict copy or an older one, are two names on one data, neither is
#| removed or replaced; a save that Sync or a game writes at each wait of a pick is kept, and
#| the pick is not said to be made then; and a full card, a removal or a read it refuses leaves both
#| saves whole and shows no part of one. The launcher asks for the save that was picked once more after
#| Sync is stopped and before the game is handed over. A save that can't be read stops no other one from
#| being picked, and is never removed or replaced
check-twosaves: build-native/twosaves-check
	@./build-native/twosaves-check
	@awk '/[^a-z_]sync_game_begin\(a\);/ { stopped = 1 } stopped && /sync_stands\(/ { asked = 1 } /plat_resident_send\(&/ { sent = 1; exit } \
	  END { if (!(stopped && asked && sent)) { print "FAIL src/launch_screen.c: the picked save is not asked for between sync_game_begin and plat_resident_send"; exit 1 } }' src/launch_screen.c

TWOSAVES_CHECK_SRC := src/syncolder.c src/syncconfl.c src/atomic.c src/resumesave.c

build-native/twosaves-check: tools/twosaves-check.c tools/twosaves-steps.h $(TWOSAVES_CHECK_SRC) src/syncolder.h src/syncconfl.h src/safemove.h src/leftover.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O1 -g $(CHECK_SAN) -include tools/twosaves-steps.h -o $@ tools/twosaves-check.c $(TWOSAVES_CHECK_SRC)
