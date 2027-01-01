CHECKS += check-private-pictures
#@ slots: 1
#| no picture of a recording holds a secret (src/private.h), looked for in what was drawn: a library
#| before the launcher (tools/private-watch.c) follows each secret from its text, through every texture
#| and copy, to the frame. Every pose there is with a capture listening, each name and code in it from
#| `src/posename.h` with one odd word in front, each QR code read (`tools/qrread.h`), and a frame with
#| the word has to be hidden before it is up; then recordings in desk mode by the real capture and
#| encoder over the
#| launcher's own frames: the keyboard typed on and left, locked over, Quick Settings over what it
#| found, and the launcher killed with it up, every
#| picture of the file read back, and the same with a capture that hides nothing, which has to show it
#| (tools/private-pictures.py). Skipped without FFmpeg and x264
.PHONY: check-private-pictures
check-private-pictures:
	@if pkg-config --exists $(ZYREC_PKGS) zlib 2> /dev/null && command -v ffmpeg > /dev/null; then \
		$(MAKE) -s native build-native/zyrec build-native/private-panel build-native/private-watch.so && \
		python3 tools/private-pictures.py; \
	else \
		no=; for p in $(ZYREC_PKGS) zlib; do pkg-config --exists $$p 2> /dev/null || no="$$no $$p"; done; \
		command -v ffmpeg > /dev/null || no="$$no the program ffmpeg"; \
		echo "check-private-pictures: skipped, not here:$$no"; \
	fi

build-native/private-watch.so: tools/private-watch.c tools/private-panel.h tools/qrread.h src/qr.c src/qr.h
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -O1 -g -fPIC -shared $$(pkg-config --cflags sdl2 SDL2_ttf) -o $@ \
	      tools/private-watch.c $$(pkg-config --libs sdl2 SDL2_ttf) -ldl

build-native/private-panel: tools/private-panel.c tools/private-panel.h src/zycap/zycap.c src/capshare.h \
                            $(wildcard src/zycap/*.c) $(wildcard src/zycap/*.h)
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O2 -g -o $@ tools/private-panel.c src/zycap/zycap.c \
	      $(ZYCAP_PLAIN) -lpthread -lm
