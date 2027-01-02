CHECKS += check-tapeface
#| Album's letters with VHS Effect on (design/fonts/tape.ttf) are the ones
#| tools/tape-font.py makes of Diatom's own (diatom/src/tapefont.h)
.PHONY: check-tapeface
check-tapeface:
	@python3 tools/tape-font.py --check
