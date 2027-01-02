#@ skips: linux
CHECKS += check-game-core
#| a core of a game's own on a shelf that runs on another one, in desk mode on a card of its own
#| (tools/game-core-check.py): a Game Boy game on mgba, the shelf's, another one on its own gambatte
#| (core.GB.<file>), its details page's Core row stepping back to the shelf's (the key gone) and the game
#| on mgba again; after each quit the shelf with no screen on the way. Skips without Gambatte built for
#| this computer (tools/gblink-core.sh)

check-game-core: native
	@if [ -z "$(GBLINK_CORE_FILE)" ]; then \
		echo "check-game-core: skipped, no Gambatte built for this computer (tools/gblink-core.sh)"; \
	elif ! pkg-config --exists sdl2 2>/dev/null && ! command -v sdl2-config > /dev/null; then \
		echo "check-game-core: skipped, no SDL2"; \
	else \
		$(MAKE) --no-print-directory -C diatom $(NATIVE_J) BUILD=build/gamecore all > /dev/null && \
		GBLINK_CORE=$(GBLINK_CORE_FILE) python3 tools/game-core-check.py; \
	fi
