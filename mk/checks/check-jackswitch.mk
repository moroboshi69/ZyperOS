CHECKS += check-jackswitch
#| plastron's jackswitch whole (`package/jackswitch`), run over a handheld's input devices and three
#| sound cards, the RG35XX SP's, the Pixel 2's and an R36S clone's, and started again when it ends, as
#| init does: the speaker off with headphones in the codec's own jack and on without; a headset in a PS5
#| pad's jack or a second sound card's, listed before the codec's or after it, never taken for it; the
#| switch read again after events that were lost; a reading that fails taken for nothing in the jack
#| never; a jack whose place in sysfs cannot be read not taken for the codec's; one output held for
#| good on each card, by the image's file and by `zyaudio=`, which wins; and a change the card refuses
#| ending it at once, for the next start to set

check-jackswitch: build-native/jackswitch-check
	@./build-native/jackswitch-check

build-native/jackswitch-check: tools/jackswitch-check.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -D_GNU_SOURCE -O1 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-variable -Wno-unused-result \
		-Itools/jackswitch -Itools/ownkeys -iquote src -o $@ $<
