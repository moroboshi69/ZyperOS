CHECKS += check-apps-shelf
#@ slots: 1
#| the Apps shelf (DESIGN.md 11.102 and 11.105, src/apps_screen.c). First the card, without a screen
#| (`tools/appshelf-check.c`, src/appshelf.h and src/appstate.h on a scratch card): the apps of
#| `Apps/` in their names' order with their manifests' words, an app with no manifest yet by its id,
#| a manifest that does not read or is another app's Broken, a pack from the cable (one that asks
#| for the whole card, the word and its reason as its manifest has them), the line under
#| each name and which of them A starts; never listed, a dot folder, a folder with no pack, a pack
#| or a folder that is a link, a capital, a space, a name of 200 letters; the store's state file
#| (`Apps/.store/state.txt`: update, stopped and left, CRLF, every line that is not one read past,
#| a stop kept whatever its text and wherever it stands beside another state of its app, a row
#| for every line of a file of its largest size, and a file that is there and cannot be read said
#| apart from a missing one); an icon's file held to its rule before anything decodes it (a PNG
#| whose header says 30000 by 30000, a JPEG named icon.png, a link and a file over its size refused);
#| Remove App taking the app's folder with its saves and only it (the app beside it, the card
#| folder it named and a file a link in its saves points at stay) and refusing everything for
#| "..", a path, a dot folder, 200 letters, a link named as an app and an Apps folder that is a
#| link. Then the real launcher in desk mode in SDL's dummy window, over its control socket
#| (`tools/apps-shelf-check.py`): no Apps on the home where the image's has line names no `apps`,
#| nor on a card with no app and no store; where that line says `apps-closed`, Apps on the home and
#| behind it the page that says so, on which only B and MENU do something, with the card's apps not
#| read and neither zyapp nor zystore run, the launcher back from an app that was not started on the
#| home and not on that shelf, and Apps with that page or the store's entry alone no game (the empty
#| home stays on a card with none, and finds one copied in; systems turned off come back); Apps right before MP4; the shelf's list, its order and
#| each line under a name as the launcher read them, the hostile folders on the card never among
#| them; A on a stopped app and on a broken one starting nothing and saying why; X's details (The
#| whole card's row on an app that asks for it) and
#| Remove App (Cancel by B and by A keep the card as it was, Remove takes the app's folder alone
#| and the shelf goes on in place); A on an app writing launch.sh's request, the play's note under
#| `APPS` and its id, and the port's return, `--port-played` closing it and the launcher coming
#| back on the app with it on Recents; an app with no manifest by its id, and with a stand-in
#| zyapp asked for its files once, off the frame, then by its name; with `store` in the has line
#| (an image with the store's engine and its key) an empty Apps with Get Apps alone, first on a shelf with apps, and A on
#| it opening the store, which says a system with no zystore has none; the same two icons refused in the launcher, a
#| plain plate in their place, and a faulty stop still Stopped. No wait of the walk is a time: a press is the button
#| down and up taken by the launcher's loop in order, and a message that goes by itself (why an app is not started,
#| Removed) is waited for until it has gone, by desk's `state`, never pressed away. `python3 tools/apps-shelf-check.py --shots DIR`
#| writes the shelf's pictures in each View, the details, the question, a stopped and a broken app
#| and the store's entry, in both themes, at 4:3, 16:9 and 1:1. Remove App whatever the depth
#| (`src/deepwalk.h`): 2000 folders one in the other with a file in each, twenty folders beside
#| the way and a link out of the tree, counted and removed with 96 files to open at the most and
#| none left open; forty folders of 255 bytes' name each (a path of ten thousand bytes) and one
#| whose name is 765 bytes where the filesystem takes it; and the walk's own memory of the way
#| keeping a name of 765 and of 4096 bytes whole

check-apps-shelf: build-native/appshelf-check native
	@./build-native/appshelf-check
	@python3 tools/apps-shelf-check.py

build-native/appshelf-check: tools/appshelf-check.c src/appshelf.c src/appshelf.h src/appstate.c \
                             src/appstate.h src/zypack.c src/zypack.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Werror -D_GNU_SOURCE -O1 -g $(CHECK_SAN) -Isrc \
	      -o $@ tools/appshelf-check.c src/appshelf.c src/appstate.c src/zypack.c
