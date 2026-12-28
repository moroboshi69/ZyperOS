CHECKS += check-capjoin
#| a capture that hangs and is given up ends a recording and a share once, whoever was looking as its
#| time was over, a frame or the launcher's own look (src/capjoin.c over src/private.c), against the
#| stand-in capture of check-private-gate (tools/capjoin-check.c, no window). Skipped without SDL2's headers
.PHONY: check-capjoin
check-capjoin:
	@if pkg-config --exists sdl2 SDL2_ttf 2>/dev/null; then \
		$(MAKE) --no-print-directory build-native/capjoin-check && ./build-native/capjoin-check; \
	else echo "check-capjoin: skipped, no SDL2"; fi

build-native/capjoin-check: tools/capjoin-check.c tools/private-capture.h src/capjoin.c src/capjoin.h src/private.c \
                            src/private.h src/capsay.c src/capsay.h src/capshare.h src/shareview_screen.h
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -Isrc $$(pkg-config --cflags sdl2 SDL2_ttf) \
	      -o $@ tools/capjoin-check.c src/capjoin.c src/private.c src/capsay.c -lpthread
