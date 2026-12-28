CHECKS += check-capture
#| the recorder's side of the screen's capture (src/zyrec/capture.h) against one made here: four seconds
#| of waiting for the card lose none of the sound, and what comes is of its place
check-capture: build-native/capture-check
	@./build-native/capture-check

build-native/capture-check: tools/capture-check.c src/zyrec/capture.c src/zyrec/capture.h src/capshare.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O2 -g -o $@ tools/capture-check.c src/zyrec/capture.c -lpthread
