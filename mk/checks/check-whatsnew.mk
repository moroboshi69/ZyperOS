CHECKS += check-whatsnew
#@ handhelds
#| each row of MENU > Help > What's New (`src/whatsnew.c`) is on the handhelds that the feature table
#| gives its feature and on no other: the table's word and what the row itself asks (a field of the
#| profile, a part of the image) are the same on every handheld, and a row that asks nothing is for a
#| thing all of them have; and what A opens on a row is in this tree, a row of MENU under that name, or it is one of those that live in a game or a list;
#| and the page's magnifier and power button (`src/siteicons.h`) are the site's icons, from the one tool that draws both

check-whatsnew:
	@python3 design/tools/site-pixel-icons.py --launcher --check
	@python3 tools/whatsnew-check.py
