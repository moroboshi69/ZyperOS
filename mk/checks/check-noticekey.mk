CHECKS += check-noticekey
#@ handhelds
#| "A friend can play" over a game (DESIGN.md 11.43), on every handheld: the key that opens the
#| menu, its own or each one the player can choose, drawn for the notice as `ui_button` draws it
#| on a screen, in both themes; the line whole beside it in every language; and no key for the
#| d-pad, the volume keys or a chord (skipped where there is no SDL2)
.PHONY: check-noticekey
check-noticekey: src/i18n_tables.c
	@if pkg-config --exists sdl2 SDL2_ttf SDL2_image sqlite3; then \
		mkdir -p build-native; \
		$(CC) -std=gnu11 -D_GNU_SOURCE -O1 -g -Wall -Wextra \
		  $$(pkg-config --cflags sdl2 SDL2_ttf SDL2_image sqlite3) -Isrc \
		  -DZYPEROS_PROFILES_ALL -DZYPEROS_PROFILE=device_profile_desktop \
		  -o build-native/noticekey-check tools/noticekey-check.c src/notice.c src/noticeart.c src/toast.c src/toastart.c src/status.c \
		  src/menubutton.c src/profile.c src/config.c src/thermal.c src/atomic.c src/ui.c src/canvas.c \
		  src/ds/glyph.c src/ds/button.c src/folderart.c src/roundrect.c src/theme.c src/themefile.c src/look.c \
		  src/linebreak.c src/blur.c src/private.c src/capsay.c src/mp4look.c src/cardgen.c src/cardart.c src/cardart_draw.c src/sysmark.c src/tour.c \
		  src/powerhold.c src/menukeys.c src/hotkeys.c src/tourdraw.c src/tourdevice.c src/zyperrig.c \
		  src/osdbar.c src/db.c $(I18N_SRC) $(DEVICE_PROFILES) \
		  $$(pkg-config --libs sdl2 SDL2_ttf SDL2_image sqlite3) -lm && \
		ZYPEROS_HEADLESS=1 SDL_VIDEODRIVER=dummy SDL_RENDER_DRIVER=software ./build-native/noticekey-check; \
	else echo "skipped: no SDL2 for the notice's key"; fi
