CHECKS += check-crashcode
#| whether a crash's code was still the card's (`src/crashcode.h`), for a handheld whose memory changes
#| by itself: on Linux, a child that crashes in a library with one wrong byte in memory and the right
#| one in its file is said to differ, with the byte, its place and what the card has; the same crash
#| with nothing wrong is said to be the card's, a crash in a game's own memory keeps nothing of it, a caller's
#| page not in memory is not read from the card, a crash with no place for the page (as root a full one
#| too) ends as fast as without it, a jump to nowhere to be in no file, a page cut short
#| says nothing; a launcher that starts, or crashes, while a slow card is read finds the names free, and each
#| crash makes one report with its own verdict; a log that takes no word holds up neither the record nor the page;
#| and the words: each single wrong bit of a page is found, a card that answers in two
#| ways and one that cannot be read are said, and a player's file is never named

check-crashcode: build-native/crashcode-check build-native/crashcode-lib.so
	@d=$$(mktemp -d "$$PWD/build-native/crashcode.XXXXXX") && \
		{ ./build-native/crashcode-check "$$PWD/build-native/crashcode-lib.so" "$$d"; rc=$$?; rm -rf "$$d"; exit $$rc; }

build-native/crashcode-check: tools/crashcode-check.c src/crashcode.c src/crashcode.h src/crashrec.c src/crashrec.h src/spawn.c src/spawn.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -DCRASHCODE_CHECK -O1 -g \
	      -o $@ tools/crashcode-check.c src/crashcode.c src/crashrec.c src/spawn.c -lpthread $(if $(filter Linux,$(shell uname -s)),-ldl)

build-native/crashcode-lib.so: tools/crashcode-lib.c FORCE
	@mkdir -p build-native
	$(CC) -O1 -fPIC -shared -o $@ tools/crashcode-lib.c
