CHECKS += check-nextcard
#| The card that names the next episode (src/nextcard.h): up for a video's last 20 seconds alone, hidden to
#| its end once B hid it, back after a seek before them or on another video, and none with nothing after
.PHONY: check-nextcard
check-nextcard: build-native/nextcard-check
	@./build-native/nextcard-check

build-native/nextcard-check: tools/nextcard-check.c src/nextcard.c src/nextcard.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -O1 -g -o $@ tools/nextcard-check.c src/nextcard.c -lm
