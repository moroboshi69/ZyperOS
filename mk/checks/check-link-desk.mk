#@ skips: linux
CHECKS += check-link-desk
#| the Link Cable whole, and what is on each card after it: two launchers in desk mode's dummy
#| window, each with its own Diatom, Gambatte, card and ZyperNet program, over loopback
#| (`tools/zypernet/link-desk.py`), the cable's page from MENU, Host on one and Join on the other.
#| Two games with two battery saves of two sizes (`tools/gblink-rom.py`), each filled with bytes
#| from an earlier day: each game writes each byte that the link gives it to its cartridge, and
#| `tools/gblink-save.c` in front of the core tells what the game has there after each frame. MENU
#| on one shows its menu there and "This game goes on when that one does." on the other one, no
#| game runs under either, and the level keys work on both pages and on "Link Lost". The link ends
#| by Quit in the menu, by X on the one that is held, by POWER, by Diatom gone on one, by the whole
#| handheld gone, and by the cable out in a transfer whose answer is lost, twice, each time with
#| Link Again on both; the other one is held and its Keep Playing and Quit are tried. After each
#| the save on the card is the game's own to the last byte, as long as before, with each byte that
#| the other game sent once and in its order, and nothing else of it touched; the one on the
#| crashed handheld's card is whole and one that its game had. The connection cut in each part of
#| the meeting (at once, in the joiner's word, as its last byte goes, and before the host's word is
#| back) is made again with nothing in either save. Skips without the core, SDL2 or OpenSSL

check-link-desk: native
	@if [ -z "$(GBLINK_CORE_FILE)" ]; then \
		echo "check-link-desk: skipped, no Gambatte built for this computer (tools/gblink-core.sh)"; \
	elif [ -z "$(ZN_TLS)" ] || ! pkg-config --exists sdl2 2>/dev/null; then \
		echo "check-link-desk: skipped, no SDL2 or no OpenSSL"; \
	else \
		$(MAKE) --no-print-directory $(ZN_OUT)/zypernet >/dev/null && \
		$(MAKE) --no-print-directory -C diatom $(NATIVE_J) all >/dev/null && \
		$(CC) -O2 -shared -fPIC -Idiatom/src -o build-native/gblink-save.so tools/gblink-save.c -ldl && \
		GBLINK_CORE=$(GBLINK_CORE_FILE) python3 -B tools/zypernet/link-desk.py; \
	fi
