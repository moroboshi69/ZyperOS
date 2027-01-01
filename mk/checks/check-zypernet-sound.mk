CHECKS += check-zypernet-sound
#| the game's sound for player 2's phone, with no browser: ZyperNet's packer (`src/zypernet/sound.c`) on a
#| tone, a quiet one, noise and full steps in pieces of every length, a quarter of the bytes and as
#| far over what it adds as it is meant to be, and what is no message refused; then the page's own
#| reader and queue (`res/web/play/sound.js`) on the same messages: every sample ZyperNet's, pieces that
#| follow each other on whole samples and are one tone at 44100 and 48000, no gap for pieces up to
#| 40 ms late or a clock a part in a thousand off, one gap for half a second of nothing, and never
#| more than a third of a second behind the game (needs node; says so and skips without it)

check-zypernet-sound: build-native/zn-sound-check
	@mkdir -p build-native/zn-sound && ./build-native/zn-sound-check build-native/zn-sound
	@if ! command -v node > /dev/null 2>&1; then \
		echo "check-zypernet-sound: the page's half skipped (needs node)"; \
	else \
		node tools/zypernet/sound-check.js build-native/zn-sound; \
	fi

build-native/zn-sound-check: tools/zypernet/sound-check.c src/zypernet/sound.c src/zypernet/sound.h
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O2 -g -o $@ tools/zypernet/sound-check.c src/zypernet/sound.c -lm
