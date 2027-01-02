CHECKS += check-ownnet
#| what two handhelds know each other by (`tools/ownnet-check.c`): a handheld's name
#| (`src/handname.c`), its model from its profile and its adapter's last two bytes (`Pixel 2 7F2A`),
#| with no adapter the end of its name on the cable and never 0000, a model that cannot be one
#| `ZyperOS`, and a network's name read back as one only when it is; the code of a network that one
#| makes for the other (`src/ownnet_code.c`), four digits from the kernel's random (20000 draws
#| even), the WPA2 password made from it alone, a typed code read as four digits or refused, an
#| address on the host's network; and `src/wifi.c`'s reading of wpa_cli: scan results (the Wi-Fi
#| screen's one row a name with its strongest radio, another handheld's networks alone one row a
#| radio, a radio's address read whole or not at all), and its supplicant on its way back after a
#| drop (joining, or scanning while it hears a network it holds and has not turned off; never away
#| from them, never with the network turned off for a wrong key), which a game's start waits for
#| with Sync on

check-ownnet: build-native/ownnet-check
	@./build-native/ownnet-check

build-native/ownnet-check: tools/ownnet-check.c src/handname.c src/handname.h src/ownnet_code.c src/ownnet.h \
                           src/wifi.c src/wifi.h src/wifinow.c src/wifinow.h src/spawnread.c src/spawn.c \
                           src/spawn.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g '-DWLAN_ADDRESS="build-native/ownnet-address"' \
	      -o $@ tools/ownnet-check.c src/handname.c src/ownnet_code.c src/wifi.c src/wifinow.c \
	      src/spawnread.c src/spawn.c
