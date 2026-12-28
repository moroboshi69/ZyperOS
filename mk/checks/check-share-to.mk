CHECKS += check-share-to
#| Share Games' Send To, the cursor's row (`src/share_target.h`): the list is built again at every
#| pass, and the cursor stays on its handheld when one leaves or comes over it on this network and
#| when a scan sorts the networks handhelds made of their own; a handheld is its row by the way to
#| it (its address here, its network's BSSID or name), never by its name alone; and the row it was
#| on where its handheld is gone; and nobody found is long from ten seconds on

check-share-to: build-native/sharetarget-check
	@./build-native/sharetarget-check

build-native/sharetarget-check: tools/sharetarget-check.c src/share_target.h src/share.h src/wifi.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/sharetarget-check.c
