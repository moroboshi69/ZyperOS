CHECKS += check-phone-walk
#| Album's Send to Phone, end to end (tools/phone-walk-check.py): the real launcher in desk mode's dummy
#| window as the Pixel 2, its Wi-Fi the computer's loopback. The page's link gives that one picture or
#| video byte for byte, a video in parts too; another link, path or method gives nothing; a name too long for a link
#| is cut; File Transfer opened over the page has the server; the page closed, nothing listens; a clip of a rewind has no such row; and with no Wi-Fi the page says so and A opens
#| Wi-Fi (builds the host launcher). Skipped without SDL2
.PHONY: check-phone-walk
check-phone-walk: native
	@if pkg-config --exists sdl2 2>/dev/null; then \
		'$(PYIMG)' tools/phone-walk-check.py; \
	else echo "check-phone-walk: skipped, no SDL2"; fi
