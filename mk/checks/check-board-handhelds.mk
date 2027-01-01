CHECKS += check-board-handhelds
#@ handhelds
#| the ZyperOS Board (`portal/`) knows every handheld in `config/handhelds`: by the id its codes carry (MENU > Help >
#| Report a Bug and Test This Build, `src/reportlink.h`), as a row in `site/devices.json` or on the card of one that
#| has it, and by its name in the title of a release's test (`NAMED` in `portal/src/runs.js`). Python alone; the
#| Board's own tests (`make check-board`) open the pages for each

check-board-handhelds:
	@python3 tools/board-handhelds-check.py
