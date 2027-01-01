CHECKS += check-files-moves
#@ slots: 1
#| an album moved in Files is followed by the launcher (`tools/files-moves-check.py`): the real
#| app (`apps/files`, built as check-files-app builds it, in places of its own) moves an album to
#| another artist and renames it, by its buttons, on a launcher's scratch card; what it said to
#| the system (`zy_moved`) is written as an app's keeper writes it (`src/movedlist.h`); the real
#| launcher starts on that card in desk mode's dummy window, and the playlist's lines name the
#| album's new place by the time the home is drawn. With nothing said they do not, so the check
#| starts the launcher on the same card without the list too. Skipped without SDL2 and SDL2_ttf
.PHONY: check-files-moves
check-files-moves: native
	@if [ -z "$(FILES_APP_SDL_CFLAGS)" ]; then echo "check-files-moves: skipped: no SDL2 and SDL2_ttf here"; \
	 else $(MAKE) --no-print-directory FILES_APP_SDK=build-native/files-moves-sdk FILES_APP_CHECK=build-native/files-moves-app \
	           build-native/files-moves-app && \
	      ZY_APP_DIR=$(CURDIR)/apps/files ZY_FONTS=$(CURDIR)/build-native/files-moves-sdk/fonts \
	      ZY_ART=$(CURDIR)/build-native/files-moves-sdk/art python3 tools/files-moves-check.py; fi
