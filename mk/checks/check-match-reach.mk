CHECKS += check-match-reach
#@ slots: 1
#@ skips: mac
#| what a stranger near two handhelds reaches on the network that the host makes for a match
#| (`tools/zypernet/reach-check.py`): the match, and nothing else of either one. Two launchers in desk
#| mode's dummy window and the stranger, each in a network namespace of its own on one bridge. Sync,
#| Share Games, Private Network and SSH over Wi-Fi are on, and answer the stranger on the home; from the
#| page that waits or looks to the match's end each socket that the network can reach is the match's,
#| or its program is stopped and gives no answer. From the shelf and from the menu of a game. Skipped
#| with no network namespace of Linux's

# Diatom, its stub and the broker built first, as check-match-desk's
check-match-reach: native
	@if [ -n "$(ZN_TLS)" ] && pkg-config --exists sdl2 2>/dev/null; then \
		$(MAKE) --no-print-directory $(ZN_OUT)/zypernet >/dev/null && \
		$(MAKE) --no-print-directory -C diatom $(NATIVE_J) all stub >/dev/null && \
		python3 -B tools/zypernet/reach-check.py; \
	else echo "check-match-reach: skipped, no SDL2 or no OpenSSL"; fi
