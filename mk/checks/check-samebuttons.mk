CHECKS += check-samebuttons
#@ handhelds
#| Take Turns end to end (DESIGN.md 11.43): the real launcher in desk mode's dummy window with
#| Diatom's desktop build and its stub core as the SNES's, as every handheld desk mode runs (the
#| Pixel 2, the Brick, the R36S). An SNES game's Game tab has the Multiplayer row; Right and Left on it
#| turn Take Turns on and off at once (Diatom puts port 1 on port 0); A opens the list, whose Take
#| Turns turns it on and goes on with the game; while it is on A there opens its page, where A goes on
#| and B turns it off; Continue says Multiplayer over Take Turns (and over Off) in the pop-up; the
#| game started again has it off (this play only); and a Genesis game, which no two handhelds share
#| and whose core is not in `src/zypernet/launcher/seats.c`'s list, has the row, and a list with no handheld and no browser

# Take Turns end to end (tools/samebuttons-check.py): Diatom and its stub
# built first. Skipped without SDL2.
check-samebuttons: native
	@if pkg-config --exists sdl2 2>/dev/null; then \
		$(MAKE) --no-print-directory -C diatom $(NATIVE_J) all stub >/dev/null && \
		python3 tools/samebuttons-check.py; \
	else echo "check-samebuttons: skipped, no SDL2"; fi
