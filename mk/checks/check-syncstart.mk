CHECKS += check-syncstart
#| A game's start with Sync on, its wait as the launcher runs it (`src/syncstart.c`), against a
#| stand-in supplicant: a drop of Wi-Fi just before A, which neither the shelf's last answer nor the
#| way out as last read knows of, is waited for, and the newer save it brings after it; B plays
#| without; a join that does not come is given up after 20 s, and no part of them are an answer that
#| came late, a question whose answer is no join, and an earlier join that came; no wait when the
#| supplicant does not come back, with another way out, with no radio, or connected with nothing on
#| its way

check-syncstart: build-native/syncstart-check
	@./build-native/syncstart-check

build-native/syncstart-check: tools/syncstart-check.c src/syncstart.c src/syncstart.h src/wifinow.c src/wifinow.h \
                              src/spawnread.c src/spawnread.h src/spawn.c src/spawn.h src/keyhints.c src/private.c src/private.h src/capsay.c src/capsay.h src/app.h src/panel.h \
                              $(I18N_SRC) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -Dclock_gettime=held_clock -O1 -g -Isrc $$(pkg-config --cflags sdl2) \
	      -o $@ tools/syncstart-check.c src/syncstart.c src/wifinow.c src/spawnread.c src/spawn.c \
	      src/keyhints.c src/private.c src/capsay.c $(I18N_SRC)
