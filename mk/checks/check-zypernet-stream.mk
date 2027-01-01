CHECKS += check-zypernet-stream
#| A browser as the second player of a running game (`src/zypernet/stream.c`), on the host against a feed of frames over
#| real sockets: no picture before the page asks; frames 30 a second and more while acked, never more than 2 unacked; the
#| first guest told it is player 2 with the NES's buttons (509) or the share's (`zn-feed --buttons`), its pad those
#| buttons only, let go after a second of silence and when it leaves; a second told it is taken while the first plays on;
#| with `--players 3` two browsers as players 2 and 3, each its own pad, bit in `guests` and frames (unpacked to the feed's
#| picture), a third taken, a freed port the next newcomer's; frames with moves and WIDE ones, each to the pixel what the
#| feed drew; a guest silent 5 s with a frame unacked dropped and one that acks kept; a page opened twice on one phone; a
#| game that stands still dropping nobody; pings answered, a message the page never sends closing it; the share removed,
#| its magic cleared, a SIGTERM or the launcher gone, the guest told the game ended or stopped and the program gone within
#| a second, and after 5 s with no share; sound and pictures asked for apart by each guest; the Nintendo 64's axes, quick
#| taps and picture; `zn-feed`'s buttons, players and `--rgba` frames; some 20 wakeups a second with nobody there.

check-zypernet-stream: $(if $(ZN_TLS),$(ZN_OUT)/zypernet $(ZN_OUT)/zn-feed)
	@if [ -n "$(ZN_TLS)" ]; then python3 -B $(ZN_LAB)/stream-check.py; \
	else echo "skipped: the browser's picture and sound, OpenSSL and liblzma required"; fi
