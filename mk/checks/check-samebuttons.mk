CHECKS += check-samebuttons
#@ handhelds
#| Same Buttons end to end (DESIGN.md 11.43): the real launcher in desk mode's dummy window with
#| Diatom's desktop build and its stub core as the SNES's, as every handheld desk mode runs (the
#| Pixel 2, the Brick, the R36S). An SNES game's Game tab has the Multiplayer row; Right and Left on it
#| turn Same Buttons on and off at once (Diatom puts port 1 on port 0); A, and Take Turns on
#| Multiplayer's page, open the Player 2 page on Same Buttons, Left and Right go round its choices (Phone among them where `src/p2.c`'s list has
#| the core and the handheld's profile says `.player2`), A takes one, B goes back to the row;
#| Continue says Player 2 over Same Buttons (and over Off) in the pop-up; the game started again has
#| it off (this play only); and a Genesis game, with no
#| Multiplayer and a core not in that list, has the Player 2 row, its page on Off, and no Phone

# Same Buttons end to end (tools/samebuttons-check.py): Diatom and its stub
# built first. Skipped without SDL2.
check-samebuttons: native
	@if pkg-config --exists sdl2 2>/dev/null; then \
		$(MAKE) --no-print-directory -C diatom $(NATIVE_J) all stub >/dev/null && \
		python3 tools/samebuttons-check.py; \
	else echo "check-samebuttons: skipped, no SDL2"; fi
