CHECKS += check-recrate
#@ quiet
#| a game being recorded runs at its rate, within 3 %, with an encoder that takes four frames a second
#| and with one that takes nothing until the recording has long ended (`diatom/test/rec.py --rate`): on
#| the clock, so apart from Diatom's suite, which has by events that the game never waits (skips without SDL2)
.PHONY: check-recrate
check-recrate:
	@if pkg-config --exists sdl2 2>/dev/null || command -v sdl2-config > /dev/null; then \
		$(MAKE) --no-print-directory -C diatom check-recrate; \
	else \
		echo "check-recrate: skipped, no SDL2"; \
	fi
