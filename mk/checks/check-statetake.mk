CHECKS += check-statetake
#| a state that Diatom wrote whole as the power went, before it had its name (src/statetake.h):
#| `<state>.tmp`, made by Diatom's own code, beside an older state. A whole one is taken, with its
#| time, and so is a game's first; one a byte short, half, empty, or of its whole length with 4 KB
#| of it not written is not (its sum, `diatom/include/diatom_statesum.h`), nor one from before the
#| sum, nor one older than the state there; what is not taken stays, and so does the state

check-statetake: build-native/statetake-check
	@./build-native/statetake-check

build-native/statetake-check: tools/statetake-check.c src/statetake.c src/statetake.h src/safemove.h \
                              src/atomic.c src/atomic.h diatom/src/statefile.c diatom/src/statefile.h \
                              diatom/include/diatom_statesum.h diatom/vendor/lz4/lz4.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g -Idiatom/vendor/lz4 \
	      -o $@ tools/statetake-check.c src/statetake.c src/atomic.c diatom/src/statefile.c diatom/vendor/lz4/lz4.c
