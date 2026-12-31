CHECKS += check-syncpick
#| Two Saves and the files a core keeps itself (`src/coresave.c`), on scratch folders: an arcade game two
#| handhelds played apart is asked about by its settings memory or its high scores alone too, never by its
#| buttons; the version picked is that one in every file, with its state; a file with no copy
#| stays whoever wrote it last; the pick ended before each of its steps, and the next start asks again, of two versions that
#| are each still whole, or has the pick whole; a third handheld, other handhelds than the page's or a state
#| nobody is known to have played: none of them moved; a file Sync holds stays held by its name; and a
#| pick that can't be ended stops its own game alone. A save that is there only as a conflict copy is the
#| game's at its start, with its state, also after an end before each step of that
check-syncpick: build-native/syncpick-check
	@./build-native/syncpick-check

build-native/syncpick-check: tools/syncpick-check.c tools/saveone-step.h $(SYNCD_CHECK_SRC) src/syncd.h $(I18N_SRC) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O1 -g $(shell sdl2-config --cflags 2>/dev/null) \
	      -Drename=step_rename -Drenameat=step_renameat -Dunlink=step_unlink -Dunlinkat=step_unlinkat -include tools/saveone-step.h \
	      -o $@ tools/syncpick-check.c $(SYNCD_CHECK_SRC) $(I18N_SRC) -lsqlite3 -lpthread
