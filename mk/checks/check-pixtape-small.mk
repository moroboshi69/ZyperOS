CHECKS += check-pixtape-small
#| the small tape of Quick Settings' song tile (src/pixtape_small.h), its cells alone: seven styles,
#| each with a whole outline that reads on a raised and on an accent tile in both themes, each another
#| picture, Cover Band the cover's color and no other style, two hubs that go round in four steps and
#| change nothing else, and the tape inside the tile's box at every screen's scale

check-pixtape-small: build-native/pixtape-small-check
	@./build-native/pixtape-small-check

build-native/pixtape-small-check: tools/pixtape-small-check.c src/pixtape_small.c src/pixtape_small.h \
                                  src/pixtape_mat.c src/pixtape_mat.h src/design.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -Isrc \
	      -o $@ tools/pixtape-small-check.c src/pixtape_small.c src/pixtape_mat.c -lm
