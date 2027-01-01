CHECKS += check-levelkeys
#| the volume and the brightness keys on every page (`src/levels.h`): each loop in `src` that reads the
#| buttons calls `levels_keys()` once a pass, itself or through the function that is its pass, and draws
#| the bar on the frame it puts up; the few that leave it out are in the check's list with the reason
#| (a handheld that is off, the button test, a wait that draws nothing). Then the check against itself:
#| each page's call taken out of a copy of the source, and a planted page with no call, with no bar and
#| with only a question of its own in the loop, and each must come out red; and one whose read is sixty
#| calls down, two ways at each, which must end

check-levelkeys:
	@python3 tools/levelkeys-check.py
	@python3 tools/levelkeys-check.py --prove
