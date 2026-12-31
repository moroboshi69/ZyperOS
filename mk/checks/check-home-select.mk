CHECKS += check-home-select
#| the home's foot names SELECT, Quick Settings, on every card: Spotlight and Grid, light and dark,
#| with no music and with a song, and the empty home; in every language whole, clear of the place
#| beside it and ending at the margin

check-home-select: native
	@'$(PYIMG)' tools/home-select-check.py
