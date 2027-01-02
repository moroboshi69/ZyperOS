CHECKS += check-match-menu
#@ slots: 1
#| the menu over a match, row by row, on two launchers in desk mode's dummy window, a Pixel 2 and a
#| Brick that has no game of the system, and on one that plays Take Turns
#| (`tools/zypernet/match-menu-desk.py`, which keeps every line that a launcher sends to its Diatom):
#| every tab is there, the cursor goes round the rows a match can use and past the others, and no
#| line of a match saves, loads or resets the game of two handhelds or sets its core, while Take
#| Turns has its Disc and its Reset. Display, Shader, On-Screen Stats, a button and Volume send theirs, and the
#| same game started alone has them. Quick Settings opens on SELECT, and its Multiplayer denies. When
#| the other handheld quits, a question, a list and the sheet close with no key, and the panel says
#| why next

# Diatom, its stub and the broker built first. Skipped without SDL2 or OpenSSL.
check-match-menu: native
	@if [ -n "$(ZN_TLS)" ] && pkg-config --exists sdl2 2>/dev/null; then \
		$(MAKE) --no-print-directory $(ZN_OUT)/zypernet >/dev/null && \
		$(MAKE) --no-print-directory -C diatom $(NATIVE_J) all stub >/dev/null && \
		python3 -B tools/zypernet/match-menu-desk.py; \
	else echo "check-match-menu: skipped, no SDL2 or no OpenSSL"; fi
