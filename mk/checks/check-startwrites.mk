CHECKS += check-startwrites
#@ slots: 1
#| the start's own writes (`src/startwrites.h`): none before the home's first frame, then all of them in
#| their order on a thread of their own; a write that the card answers after seconds does not hold the
#| caller; the power-off and the launcher's end get the whole list on the card, also before any first
#| frame; a write after the list began goes on its thread too, and one over its size runs at once; and the "playing" record's
#| file (`src/playrec.h`): a stale record's removal that waits never touches a record written after it
#| was asked for, a plain removal calls it off too, and a power-off before the list ran removes a stale
#| record and never marks it "off"; then two starts of the real launcher in desk mode
#| (`tools/startwrites-walk.py`): with the card answering no removal at all (`tools/slowcard.c`) the home
#| comes up and a press moves its cursor, and in a start straight back into a game the accessory's note goes
#| while the game runs, not at its end

build-native/startwrites-check: tools/startwrites-check.c src/startwrites.c src/startwrites.h src/playrec.c src/playrec.h src/atomic.c
	@mkdir -p build-native
	$(CC) -std=gnu11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g -o $@ tools/startwrites-check.c src/startwrites.c src/playrec.c src/atomic.c -lpthread

check-startwrites: build-native/startwrites-check native
	@./build-native/startwrites-check
	@python3 tools/startwrites-walk.py
