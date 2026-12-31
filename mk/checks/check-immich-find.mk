CHECKS += check-immich-find
#| the search for Immich's server among a private network's devices (src/immichfind.c), each a
#| stand-in on the loopback with its own pace: found at once and after 1, 3, 6 and 10 s and told as
#| each answers; one whose headers are long, as Immich 4's; one with no address yet and a network still on its way up; one that never answers,
#| one that is not Immich and one whose server is on another port; nothing asked that the network does not carry, and with none on no
#| time spent; and the counts the log says
check-immich-find: build-native/immichfind-check
	@./build-native/immichfind-check

build-native/immichfind-check: tools/immichfind-check.c src/immichfind.c src/immichfind.h src/monoclock.h $(IMMICH_PURE) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/immichfind-check.c src/immichfind.c $(IMMICH_PURE) -lpthread
