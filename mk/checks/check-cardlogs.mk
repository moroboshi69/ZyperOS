CHECKS += check-cardlogs
#| Report a Bug's logs moved off a card's top before an app gets the card (`src/cardlogs.h`), on
#| cards made of folders here: into `ZyperOS/logs`, under the next free name where one is taken,
#| nothing written over, also where the card's driver has no rename that refuses; half a pack the
#| same way; it stays, and the app gets no card, with a Roll Back that waits (of any handheld),
#| on trial, with no ZyperOS, a link or a file in its folder's place, every name taken, a card
#| that cannot be written or that does not answer; and `tools/zyapp.c` asks it before each card
#| it puts on an app's stage

check-cardlogs: build-native/cardlogs-check
	@chmod -R u+rwx build-native/cardlogs-scratch 2> /dev/null; rm -rf build-native/cardlogs-scratch
	@./build-native/cardlogs-check build-native/cardlogs-scratch
	@awk '/keeper_logs\(/ && !/^static/ { asked = NR } \
	      /zycard_put\(/ && !/^ \*/ { puts++; if (!asked || NR - asked > 6) { bad = 1; print "  FAIL tools/zyapp.c:" NR ": a card on the stage with its saved logs not asked for" } asked = 0 } \
	      END { if (puts != 2) { bad = 1; print "  FAIL tools/zyapp.c puts a card on the stage in " puts + 0 " places, not 2" } \
	            if (!bad) print "  ok   zyapp asks for the saved logs before each of the two cards"; exit bad }' tools/zyapp.c

build-native/cardlogs-check: tools/cardlogs-check.c src/cardlogs.h src/reportcard.h src/safemove.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O1 -g -fsanitize=address,undefined \
	      -fno-sanitize-recover=undefined -Isrc -o $@ tools/cardlogs-check.c
