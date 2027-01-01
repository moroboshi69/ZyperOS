CHECKS += check-bootwrite
#| the boot screen's words written on a thread of their own (`src/bootwrite.h`): a card that takes its time
#| does not hold the launcher's thread, the latest words win and no two writes go at once, and the
#| launcher's end waits for the last; only the launcher hands words over, and a POWER in the menu over a port
#| or an app's list of folders writes them; the light's and the language's file and the first picture's colors go
#| the same way, each with its own latest, so a step of the brightness waits for no file; and no file of a device, nor the shelf, MENU or File Transfer, waits
#| for the whole card with sync()

build-native/bootwrite-check: tools/bootwrite-check.c src/bootwrite.c src/bootwrite.h src/boottheme.h
	@mkdir -p build-native
	$(CC) -std=gnu11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g -o $@ tools/bootwrite-check.c src/bootwrite.c -lpthread

check-bootwrite: build-native/bootwrite-check
	@./build-native/bootwrite-check
	@if grep -nE '(^|[^a-zA-Z_>.])sync\(\);' src/device/*.c src/shelf_draw.c src/main.c src/xfer_screen.c src/bootwrite.c; then \
		echo "  FAIL sync() waits for all the card has to take, the launcher with it: safe_rename (src/safemove.h)"; exit 1; \
	else echo "  ok   nothing there waits for the whole card"; fi
	@python3 tools/bootwrite-who.py
