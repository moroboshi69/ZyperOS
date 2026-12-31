CHECKS += check-up-next
#@ slots: 1
#| Up Next's cursor stays on its song (DESIGN.md 11.92): the real launcher in desk mode's dummy window
#| on the README's media card with an album of five songs, against check-pico8-mp4's stand-in daemon.
#| A song ends while the cursor is lower in the list: the list moves up one and the cursor with its
#| song, also behind a song's Details, and A plays that song, not the one after it; the cursor on the
#| song playing stays on the first row, also when the queue goes round (Repeat All)

check-up-next: native
	@python3 tools/upnext-check.py
