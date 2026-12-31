CHECKS += check-kbsecret
#| a password's field on the on-screen keyboard (`src/kbsecret.h`), through `src/keyboard.c`'s own loop:
#| the letter just typed shows for a second or until the next one, the rest are dots, one width each,
#| the caret after them; an old text is dots alone, and a delete and the cursor show nothing; SELECT
#| alone shows it all and hides it, named under the keys, and every open and every field starts hidden;
#| the line under the keys keeps a gap between its parts and stays in the panel, however wide they are;
#| a field that is no secret stays in clear (skips without SDL2)

KBSECRET_PKG := sdl2 SDL2_ttf

check-kbsecret:
	@if pkg-config --exists $(KBSECRET_PKG) 2>/dev/null; then \
		$(MAKE) --no-print-directory build-native/kbsecret-check && ./build-native/kbsecret-check; \
	else \
		echo "check-kbsecret: skipped, no SDL2"; \
	fi

build-native/kbsecret-check: tools/kbsecret-check.c src/keyboard.c src/keyboard.h src/kbsecret.h src/kbnav.c src/kbnav.h \
                             src/kbtype.h src/tween.c src/tween.h src/ui.h src/platform.h src/uisound.h $(I18N_SRC) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g $$(pkg-config --cflags $(KBSECRET_PKG)) \
	      -o $@ tools/kbsecret-check.c src/kbnav.c src/tween.c $(I18N_SRC) $$(pkg-config --libs sdl2) -lm
