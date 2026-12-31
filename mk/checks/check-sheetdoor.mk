CHECKS += check-sheetdoor
#| where Quick Settings opens (src/sheetdoor.h): MP4 on SELECT until it has a door, then the sheet
#| on every screen, and over a paused game and a port only in the form that says so; the press that opened it
#| not its own and its presses not the menu's, the page it came over kept under it with its
#| private mark, POWER by the rule of what it is over,
#| in MP4 the sheet too, whose song is then Now Playing, whose POWER is MP4's and whose recording of the
#| game closes MP4, and over a port the sheet in its menu, POWER by that menu's rule;
#| the sheet gone with the launcher or the game, the menu under it left open; over a game X opens the
#| page only of a tile that says its page knows one, and a new Auto Off is told to the game; no page's
#| picture is ever under another's sheet; a frame read back (src/framegrab.h) is one surface for each
#| who asked, the screenshot, the lock and the sheet, none freed under who keeps it; and a recording begun
#| from it (src/record_begin.c), at once on a screen and with the game's first frame over a game,
#| never a second one (skips without SDL2)
check-sheetdoor:
	@if pkg-config --exists sdl2 2>/dev/null; then \
		$(MAKE) --no-print-directory build-native/sheetdoor-check && ./build-native/sheetdoor-check; \
	else \
		echo "sheetdoor: skipped, no SDL2"; \
	fi

# app.h needs SDL's headers, nothing of SDL is called
build-native/sheetdoor-check: tools/sheetdoor-check.c src/sheetdoor.c src/sheetdoor.h src/framegrab.h src/record_begin.c \
                              src/record.h src/menukeys_screen.h src/private.h src/ctl_channel.h src/app.h src/panel.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -D_GNU_SOURCE -O1 -g -Isrc $$(pkg-config --cflags sdl2) \
	      -o $@ tools/sheetdoor-check.c src/sheetdoor.c src/record_begin.c
