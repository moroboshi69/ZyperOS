CHECKS += check-vidjump
#@ skips: linux
#@ slots: 1
#| the picture after a jump, with the daemon's own picture thread (src/mp4d/vid.c) and a film with a full picture
#| every 250 only: a jump that another follows ends its work, one a little forward decodes nothing twice, held keys
#| keep the picture moving, a long way there shows its pictures while it plays, and each picture shown is the film's own at its time; paused, near the end, back,
#| closed in the middle, and a file with no index (skipped with a message without FFmpeg and its headers)

check-vidjump:
	@if ! command -v ffmpeg >/dev/null || ! pkg-config --exists libavformat libavcodec libavutil libswscale; then \
		echo "check-vidjump: skipped, no FFmpeg with its headers"; exit 0; fi; \
	mkdir -p build-native && \
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -fsanitize=address,undefined \
	      `pkg-config --cflags libavformat libavcodec libavutil libswscale` \
	      -o build-native/vidjump-check tools/vidjump-check.c src/mp4d/far.c src/subs.c \
	      `pkg-config --libs libavformat libavcodec libavutil libswscale` -lm -lpthread && \
	ffmpeg -v fatal -y -f lavfi -i testsrc2=d=20:s=640x360:r=30 -c:v mpeg4 -q:v 5 -g 250 -bf 2 -sc_threshold 1000000000 \
	       build-native/vidjump.mp4 && \
	ffmpeg -v fatal -y -i build-native/vidjump.mp4 -c copy -f matroska - | cat > build-native/vidjump-noindex.mkv && \
	./build-native/vidjump-check build-native/vidjump.mp4 build-native/vidjump-noindex.mkv
