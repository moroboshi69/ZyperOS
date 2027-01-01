CHECKS += check-film-next
#@ slots: 1
#| L1 and R1 on a playing film, on the real launcher in desk mode's dummy window against check-pico8-mp4's
#| stand-in daemon: opened from Films, Continue Watching, Recently Added and Search, R1 plays that list's next
#| film, each from its own place and at its own speed, and nothing after the last; L1 goes back; a film's end
#| starts no other and shows no next card, and the list is on the film the player reached

check-film-next: native
	@python3 tools/film-next-check.py
