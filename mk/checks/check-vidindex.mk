CHECKS += check-vidindex
#@ slots: 1
#| the run that reads a card's videos (src/mp4d/index.c), with a stand-in for the reader of their headers: what is
#| read is in Videos/.media/index.tsv on the way and the launcher is told, a run stopped halfway keeps what it
#| read, the next reads only the rest, and a card that did not change is neither read nor written

check-vidindex: build-native/vidindex-check
	@./build-native/vidindex-check

build-native/vidindex-check: tools/vidindex-check.c src/mp4d/index.c src/mp4d/index.h src/mp4d/tags.h src/mp4index.c \
                             src/mp4index.h src/atomic.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/vidindex-check.c src/mp4index.c src/atomic.c -lpthread
