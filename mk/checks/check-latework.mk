CHECKS += check-latework
#| work that can wait (`src/latework.h`): none before the home's first frame nor in the ten seconds
#| after it, none from a game's start until ten seconds after its end (the in-game menu open for a
#| minute and a game with no pass of this loop too), a game before the first frame starts nothing,
#| none while the whole screen is recorded nor in the ten seconds after, over a game too; Immich's backup
#| alone held by a share that somebody watches too, and let go by neither while the other goes on; the
#| start's end is said once and for good, and the clock's wrap changes nothing; and a device's own late
#| work (`device_late` in `sd/zyperos/launch.sh`): once a boot, on the launcher's word on a FIFO or when
#| a launcher ends with no home drawn, never twice (a launcher that dies after its word, one that fails
#| again and again, the script run again after USB Drive), and nobody waits when nobody reads

check-latework: build-native/latework-check
	@./build-native/latework-check
	@for f in $$(awk '/^typedef struct/ { on = 1 } /^} latework;/ { on = 0 } on && /;/ { sub(/;.*/, ""); if ($$NF != "over") print $$NF }' src/latework.h); do \
		grep -q "load_n(&g_late.$$f," src/main.c && grep -q "store_n(&g_late.$$f," src/main.c || \
			{ echo "  FAIL src/main.c does not load and store latework's $$f"; exit 1; }; done
	@sh tools/latehook-check.sh

build-native/latework-check: tools/latework-check.c src/latework.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O2 -g \
	      -o $@ tools/latework-check.c
