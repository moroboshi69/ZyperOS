#@ skips: linux
CHECKS += check-gb-cores
#| one save on both Game Boy cores, the two real ones in Diatom (`tools/gbcores-check.py`): what
#| mGBA leaves on the card is what the game reads on Gambatte, and back, since a game on mGBA is
#| linked with another handheld on Gambatte. The test's own cartridge counts its frames on its
#| battery, reads its clock, writes down what it read and then leaves its save alone: an MBC1's 8 KiB, an MBC5's 32 KiB and an
#| MBC3's 32 KiB with its clock go on over six starts on the two in turn with every other byte as it
#| was, the clock is one on both, on day 3 and on day 300, and one that the game sets on either is
#| the one it reads on the other. Skips without both built for this computer
#| (`tools/gblink-core.sh`, `tools/mgba-core.sh`) or SDL2

check-gb-cores:
	@if [ -z "$(GBLINK_CORE_FILE)" ] || [ -z "$(MGBA_CORE_FILE)" ]; then \
		echo "check-gb-cores: skipped, not both cores built for this computer (tools/gblink-core.sh, tools/mgba-core.sh)"; \
	elif ! pkg-config --exists sdl2 2>/dev/null && ! command -v sdl2-config > /dev/null; then \
		echo "check-gb-cores: skipped, no SDL2"; \
	else \
		$(MAKE) --no-print-directory -C diatom $(NATIVE_J) all > /dev/null && \
		GBLINK_CORE=$(GBLINK_CORE_FILE) MGBA_CORE=$(MGBA_CORE_FILE) python3 -B tools/gbcores-check.py; \
	fi

MGBA_CORE_FILE = $(shell sh tools/mgba-core.sh --path)
