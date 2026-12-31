CHECKS += check-limit-test
#| Limit Test (`tools/limit-test/`), the app a tester starts first on a handheld with apps, on a test
#| card and never in the catalog: it fills its box with threads, then with a program that starts
#| copies of itself, says at which number each was stopped, starts one new program after them, leaves
#| with its copies running and looks for them at its next start. Its manifest is one the handheld reads
#| and asks for nothing, it opens `/proc` alone and keeps one file, and the number it tests for is
#| `src/zyrun.h`'s; `tools/limit-test-card.sh` puts its pack on a card whose own version ends in
#| -test.N and on no other, and Books' and Files' after it, Files with the card, and plastron's `release.sh` and `release-qemu.sh` refuse an image of any
#| other version that has it; its screens driven by a script with stand-in findings on a Mac, where nothing is
#| filled: a pass, six findings that end the test, three copies left behind; on Linux the test itself:
#| with no limit it stops by itself at 1024 and says that nothing stopped it, and as root in a group
#| of 512 it passes, its copies are found by the next start while they run and not once they were ended, cleared away or not
#| (`tools/limit-test-check.sh`; it says what it skipped without root)

check-limit-test:
	@sh tools/limit-test-check.sh
