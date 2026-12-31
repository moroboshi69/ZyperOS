CHECKS += check-p2sound
#| the game's sound for player 2's phone, with no browser: p2d's packer (`src/p2d/sound.c`) on a
#| tone, a quiet one, noise and full steps in pieces of every length, a quarter of the bytes and as
#| far over what it adds as it is meant to be, and what is no message refused; then the page's own
#| reader and queue (`res/web/play/sound.js`) on the same messages: every sample p2d's, pieces that
#| follow each other on whole samples and are one tone at 44100 and 48000, no gap for pieces up to
#| 40 ms late or a clock a part in a thousand off, one gap for half a second of nothing, and never
#| more than a third of a second behind the game (needs node; says so and skips without it)

check-p2sound: build-native/p2sound-check
	@mkdir -p build-native/p2sound && ./build-native/p2sound-check build-native/p2sound
	@if ! command -v node > /dev/null 2>&1; then \
		echo "check-p2sound: the page's half skipped (needs node)"; \
	else \
		node tools/p2sound-check.js build-native/p2sound; \
	fi

build-native/p2sound-check: tools/p2sound-check.c src/p2d/sound.c src/p2d/sound.h
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O2 -g -o $@ tools/p2sound-check.c src/p2d/sound.c -lm
