CHECKS += check-farvid
#@ skips: linux
#@ slots: 1
#| a server's video through the launcher's window (src/farvid.c) into the player's reader (src/mp4d/far.c),
#| against a server of the check's own: the same packets as the file has, its index first or last, larger than
#| the window, with a network that stops, is slow, or a reader that jumps; and a server with no parts, a
#| refusal, a STOP and a late PLAY end as they are to (skipped with a message without FFmpeg and its headers)

check-farvid:
	@if ! command -v ffmpeg >/dev/null || ! pkg-config --exists libavformat libavutil; then \
		echo "check-farvid: skipped, no FFmpeg with its headers"; exit 0; fi; \
	mkdir -p build-native && \
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -fsanitize=address,undefined -DZYPEROS_VERSION='"check"' \
	      -DFAR_PATH="\"/tmp/zyperos-far-check-$$$$\"" -DNET_QUIET_S=2 `pkg-config --cflags libavformat libavutil` \
	      -o build-native/farvid-check tools/farvid-check.c src/farvid.c src/net.c src/urlenc.c src/mp4d/far.c \
	      `pkg-config --libs libavformat libavutil` -lpthread && \
	python3 tools/farvid-check.py build-native/farvid-check
