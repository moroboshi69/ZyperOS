CHECKS += check-pathrows
#@ slots: 1
#| what the handheld keeps of a video and a book by its path (src/pathrows.h: a place, a watched mark, the
#| subtitles' delay, a speed) follows a file that is renamed and a folder that is moved, goes with one that is
#| deleted, and is not written over another's

check-pathrows: build-native/pathrows-check
	@./build-native/pathrows-check

build-native/pathrows-check: tools/pathrows-check.c src/pathrows.c src/pathrows.h src/pathmove.c src/pathmove.h \
                             src/mp4moved.c src/mp4moved.h src/playlist.c src/mp4plays.c src/mp4hand.c src/mp4queue.c \
                             src/pathat.c src/db.c src/db.h src/atomic.c src/strength.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -fsanitize=address,undefined -Isrc \
	      -o $@ tools/pathrows-check.c src/pathrows.c src/pathmove.c src/mp4moved.c src/playlist.c src/mp4plays.c \
	      src/mp4hand.c src/mp4queue.c src/pathat.c src/db.c src/atomic.c src/strength.c -lsqlite3 -lpthread -lm
