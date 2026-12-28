CHECKS += check-recsign
#| the place of the pill on the launcher's own screens (src/recsign.c, src/corner.c), at three
#| panels' scales: left of the marks each frame has, moved with the frame a mark comes in, at the
#| bar's end with the first frame that has none and in a running game, left alone by a frame drawn
#| over the last, over the marks only while its words need the room, and put up again by nothing
#| but a change
check-recsign: build-native/recsign-check
	@./build-native/recsign-check

RECSIGN_SRC := src/recsign.c src/corner.c src/recpill.c
build-native/recsign-check: tools/recsign-check.c $(RECSIGN_SRC) $(RECSIGN_SRC:.c=.h) src/sharesign.h src/sysrec.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -Isrc $$(pkg-config --cflags sdl2 SDL2_image SDL2_ttf) \
	      -o $@ tools/recsign-check.c src/corner.c src/recpill.c $$(pkg-config --libs sdl2) -lm
