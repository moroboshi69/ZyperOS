CHECKS += check-details-power
#@ slots: 1
#| POWER in the MP4 that SELECT opens over Game Details, over its Achievements and over one
#| achievement's card turns the handheld off: the real launcher in desk mode's dummy window, on the
#| README's media card with a set of two for the PlayStation game, ends each time. Achievements'
#| pages went on with the screen dark (`src/ingame_screen.c`)

check-details-power: native
	@python3 tools/details-power-check.py
