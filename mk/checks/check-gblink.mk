#@ skips: linux
CHECKS += check-gblink
#@ quiet
#| the Link Cable's core side on this computer, with Gambatte and mk/patches/gambatte-link.patch
#| built for it (`tools/gblink-core.sh`): first the pace (tools/gblink-pace.c): two cores, each
#| given its end of one connection, through a stand-in Wi-Fi of 1.5 ms each way, each run as Diatom
#| runs a game (its frame, a Brick's 6 ms present, the wait for its display, 60.235 Hz on one and
#| 60 Hz on the other), one transfer a frame, with a slave's game that waits on SC and one that
#| waits in HALT: counted, never timed, so a busy computer reads the same, no frame of the slave
#| starting on a request its game was ready for with no thread of the core's own to answer it (the
#| master's game waiting for the other's frame, not for the Wi-Fi), the slave's core at 8 system
#| calls a frame or fewer on a Mac, and each transfer made taken (frame rates said; two and three a
#| frame measured, not judged); then two cores over one connection (tools/gblink-loopback.c: bytes
#| whole both ways; a pause on one (retro_zyperos_link_pause) holding the other within half a second
#| through the core's hold, HOLD sent in the middle of a transfer, and GO letting it go within half a
#| second, both ways, no byte of either game moved; a stopped peer waited for past the old ten
#| seconds until the connection is cut, then the game held for the link lost within half a second
#| with no frame between, and a new connection on both going on where they were, no transfer lost,
#| made twice or read as 0xFF; a cut between frames held before the next frame, the other within its
#| own, and Keep Playing a Game Boy with no cable (0xFF to the side that clocks, the other waiting,
#| no frame past half a second, no hold again), a link on again after; an unloaded game holding the
#| other at once, then Quit, here and in a pause of the other one's in the middle of a transfer: not a
#| byte of the game's memory is another after it); and, a run of its own (--reply-lost), a stand-in cable that drops the
#| slave's answer as it is pulled, its game having taken the transfer: both held, linked again, the
#| master's transfer made again answered again with the slave's game taking nothing (numbered
#| transfers), both games where they were; then two of Diatom's desktop build, each handed its end
#| of a connection over its socket (SETLINK), or the one that ZyperNet's program made on
#| 127.0.0.1, running tools/gblink-rom.py's test ROM, read off each one's screen
#| (tools/gblink-diatom.py): bytes in sequence both ways on the internal and the external clock,
#| each side's count the other's; a menu open on one for 3 s holding the other (PAUSED for=link
#| within a second, LINKBACK within a second of the RESUME), no byte bad and the link going on; a
#| stand-in cable pulled holding both (PAUSED for=linklost within a second) and Link Again on both
#| going on with no byte bad; the joiner's game ended holding the host's, and Keep Playing letting
#| it run alone, never held again; a connection handed over with no game to take it closed at
#| once. Every port is a free one, so two runs at once never meet. Diatom built into
#| diatom/build/gblink (skips without the core or SDL2)

# build-native/gblink's, or the one in this user's cache that every worktree
# shares (tools/gblink-core.sh --path); check-game-core's and check-link-desk's too
GBLINK_CORE_FILE = $(shell sh tools/gblink-core.sh --path)

check-gblink:
	@if [ -z "$(GBLINK_CORE_FILE)" ]; then \
		echo "check-gblink: skipped, no Gambatte built for this computer (tools/gblink-core.sh)"; \
	elif ! pkg-config --exists sdl2 2>/dev/null && ! command -v sdl2-config > /dev/null; then \
		echo "check-gblink: skipped, no SDL2"; \
	else \
		mkdir -p build-native && \
		$(CC) -O2 -o build-native/gblink-pace tools/gblink-pace.c -Idiatom/src -ldl -lpthread && \
		./build-native/gblink-pace $(GBLINK_CORE_FILE) && \
		$(CC) -O2 -o build-native/gblink-loopback tools/gblink-loopback.c -Idiatom/src -ldl -lpthread && \
		./build-native/gblink-loopback $(GBLINK_CORE_FILE) && \
		./build-native/gblink-loopback --reply-lost $(GBLINK_CORE_FILE) && \
		$(MAKE) --no-print-directory $(ZN_OUT)/zypernet >/dev/null && \
		$(MAKE) --no-print-directory -C diatom $(NATIVE_J) BUILD=build/gblink all > /dev/null && \
		GBLINK_CORE=$(GBLINK_CORE_FILE) python3 tools/gblink-diatom.py check; \
	fi
