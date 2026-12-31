CHECKS += check-files-about
#| The buttons Files' store text names (`apps/files/about.txt`), held to its manifest's `control`
#| lines (`apps/files/check/about-check.py`): a button the text names is one the manifest gives a
#| control, and one sentence that names it says the manifest's word for it (X is Details, Y
#| selects, START is Options), so the page a player reads before the app is installed and the keys
#| the system draws for it never say two things. And the same for the text in each of the ten
#| other languages (`apps/files/i18n/<language>.about.txt`), the manifest's word looked up in the
#| app's own words of that language and then in ZyperOS's, with all ten there. No compiler

check-files-about:
	@python3 apps/files/check/about-check.py apps/files/zyper.manifest apps/files/about.txt
	@for l in de es fr it ja ko pt-BR vi zh-Hans ru; do \
		python3 apps/files/check/about-check.py apps/files/zyper.manifest apps/files/i18n/$$l.about.txt $$l || exit 1; \
	done
