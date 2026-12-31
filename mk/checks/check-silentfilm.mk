CHECKS += check-silentfilm
#@ slots: 1
#| a film with no sound (src/mp4d/dec.c), on the daemon's own decoder and a real file made by `ffmpeg`:
#| silence for as long as the card gives the file, to its end and from a place in it, and a failure, never the
#| film's end, where the card stops giving it (skipped with a message without FFmpeg and its headers)

SILENT_LIBS := libavformat libavcodec libavfilter libavutil

check-silentfilm:
	@if ! command -v ffmpeg >/dev/null || ! pkg-config --exists $(SILENT_LIBS); then \
		echo "check-silentfilm: skipped, no FFmpeg with its headers"; exit 0; fi; \
	mkdir -p build-native && \
	ffmpeg -v error -y -f lavfi -i testsrc=d=20:s=64x48:r=10 -c:v mpeg4 -g 20 build-native/silentfilm.mp4 && \
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -fsanitize=address,undefined -Isrc \
	      `pkg-config --cflags $(SILENT_LIBS)` -o build-native/silentfilm-check tools/silentfilm-check.c src/mp4d/far.c \
	      `pkg-config --libs $(SILENT_LIBS)` -lm && \
	./build-native/silentfilm-check build-native/silentfilm.mp4
