CHECKS += check-appmoves
#| the launcher's work with the list of an app's moves (`src/appmoves.h`), with the real fold,
#| proof and moved-path call under it, on a card made in a scratch place: the three steps of one
#| move and what is true after each (the start counted, the note before the list goes, nobody
#| told before the list is gone, the go said once); the power cut between the note and the list's
#| going, with a swap, which is said once and never from the list; an id left in the note with
#| no list; a run with no end and a list begun three times, of which nothing is said; a pair
#| that the card does not prove left out; a go of 150 moves said a part a call; a listener that
#| cannot write, whose go waits for the next start

check-appmoves: build-native/appmoves-check
	@./build-native/appmoves-check build-native/appmoves-scratch

build-native/appmoves-check: tools/appmoves-check.c src/appmoves.c src/appmoves.h src/movedlist.c src/movedlist.h \
                             src/movedfold.c src/movedfold.h src/sendask.c src/sendask.h src/cardask.c src/cardask.h \
                             src/cardown.h src/cardruns.h src/zyrun.h src/pathmove.c src/pathmove.h src/atomic.c \
                             src/pathat.c src/pathat.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O1 -g -fsanitize=undefined -fno-sanitize-recover=all -Isrc \
	      -o $@ tools/appmoves-check.c src/appmoves.c src/movedlist.c src/movedfold.c src/sendask.c src/cardask.c \
	      src/pathmove.c src/atomic.c src/pathat.c
