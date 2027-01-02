CHECKS += check-picture-walk
#| A game played from a screenshot, end to end (tools/picture-walk-check.py): the real launcher in desk
#| mode's dummy window as the Pixel 2, with Diatom's desktop build and its stub core as the NES's. MENU
#| and L1 save a picture with the game's state; in Album, Play Game asks from where; from the picture is a
#| practice run that begins at its frame, saves to the slot that is chosen and changes nothing else of the
#| game's; where it was left is there still; and a picture of another version of the core and a damaged
#| one each say so (builds the host launcher). Skipped without SDL2
.PHONY: check-picture-walk
check-picture-walk: native
	@if pkg-config --exists sdl2 2>/dev/null; then \
		$(MAKE) --no-print-directory -C diatom $(NATIVE_J) all stub >/dev/null && \
		'$(PYIMG)' tools/picture-walk-check.py; \
	else echo "check-picture-walk: skipped, no SDL2"; fi
