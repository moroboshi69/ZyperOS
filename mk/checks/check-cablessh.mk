CHECKS += check-cablessh
#@ slots: 1
#| a page that needs the cable to another handheld asks to turn SSH over USB off, and goes on
#| (DESIGN.md 11.36, 11.43, 11.72, 11.101): the real launcher in desk mode's dummy window as the
#| R36S, with desk mode's stand-in cable and a stand-in usbrole whose state it reads
#| (`tools/cablessh-check.py`). With no Wi-Fi and the switch on, Receive, Send To and Multiplayer's USB
#| Cable, from Connections and over a Game Boy game on Diatom's desktop build and its stub core, ask
#| Turn SSH Off, the cursor on Turn Off: B goes back with the port still kept; A turns the switch off,
#| the page is up and goes on once usbrole made the port a host, and Quick Settings' SSH tile is off
#| too. On a network Receive and Send To ask nothing and say that a cable works once the switch is
#| off; the switch off, or a port that is no host by default (the Pixel 2's), asks nothing. Every
#| wait is for an event (tools/deskwalk.py)

# The port kept for a computer gives no 5 V, so the other handheld never got
# its power: each of these pages waited for the cable for good and said nothing
check-cablessh: native
	@if [ -n "$(ZN_TLS)" ] && pkg-config --exists sdl2 2>/dev/null; then \
		$(MAKE) --no-print-directory $(ZN_OUT)/zypernet >/dev/null && \
		$(MAKE) --no-print-directory -C diatom $(NATIVE_J) all stub >/dev/null && \
		python3 tools/cablessh-check.py; \
	else echo "check-cablessh: skipped, no SDL2 or no OpenSSL"; fi
