CHECKS += check-mp4dplace
#@ slots: 1
#| where a PLAY begins: the daemon's own player thread (src/mp4d/mp4d.c) on a stand-in decoder and output. A place
#| past the file's end, kept from a longer one that had its name, plays it from its start, once; a card that cannot
#| be read, a file with nothing in it and a seek past the end start none over

check-mp4dplace: build-native/mp4dplace-check
	@./build-native/mp4dplace-check

build-native/mp4dplace-check: tools/mp4dplace-check.c src/mp4d/mp4d.c src/mp4d/dec.h src/mp4d/pcm.h src/mp4d/vid.h \
                              src/mp4d/index.h src/eqdsp.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/mp4dplace-check.c -lm -lpthread
