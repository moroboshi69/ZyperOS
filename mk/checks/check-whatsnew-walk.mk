CHECKS += check-whatsnew-walk
#| A on every row of MENU > Help > What's New shows something (tools/whatsnew-walk-check.py), in the
#| real launcher in desk mode's dummy window on a card where nothing is there yet: no app, no song,
#| no sign-in, no Wi-Fi. A row of MENU is landed on by its name, a page or a message is drawn, B
#| leads back, and a row with nothing to open stays (builds the host launcher)

check-whatsnew-walk: native
	@python3 tools/whatsnew-walk-check.py
