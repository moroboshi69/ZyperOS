CHECKS += check-link
#| the Link Cable's launcher side (`src/zypernet/launcher/link.c`), on fakes for every process,
#| network and protocol action: offered on a shelf with Gambatte (the Game Boys', on mgba too) and
#| only on a device that has it; the handheld's model from its profile and the adapter's last two
#| bytes as its name (`Pixel 2 7F2A`, `Brick 0C11`, a model that cannot be one `ZyperOS`) and the
#| network's (`ZyperOS-Link-Pixel 2 7F2A`, within WPA2's 32 for the longest model), with no adapter
#| (the cable) the serial's last four digits (`Pixel 2 1C2D`, never 0000), a scan's names read back
#| to hosts, a Pixel 2's and a Brick's (not File Transfer's, a home's, one with no model), another
#| handheld under this one's own name listed and joined (Join stops this one's host before its
#| scan), two hosts under one name two rows, each joined on its own radio (the same radio twice
#| one row, a scan with no radios one row a name), a host heard again keeping its row and a new
#| one after them, the host chosen held while its code is typed (the list scanned again under the
#| pad joins the one chosen, the pad left joins nothing); `src/wifi.c`'s reading of wpa_cli's
#| scan results (the Wi-Fi screen's one row a name with its strongest radio, the Link Cable's
#| networks alone one row a radio, a radio's address read whole or not at all);
#| the host's code four digits from the kernel's random (the real maker's 20000 draws even), new
#| each time it hosts under the same name, the WPA2 password made from it alone, a typed code read
#| as four digits or refused, and a wrong one joining nothing; the host's network before ZyperNet's
#| program, which waits at the link's own address alone, and nothing to the game before the other
#| one is there; the game given the connection before the one notice; the joiner's scan again while
#| it is looked at, its join with the typed code, nothing asked before it has an address on the
#| host's network, and ten seconds for the answer; the other one silent for six seconds, the
#| connection closed or broken, the core's own word of its end, and the hotspot gone each a lost
#| link, said once with the connection cut once and the game's link left on (the core holds its
#| game) until the stop turns it off; each failure (no hotspot, no scan, no join, no answer,
#| another version over there, no program, the game refusing); the game's end quiet, its stop
#| cutting the connection with nothing to Diatom; the USB-C cable (the adapter's Wi-Fi before it,
#| which end gives the power and joins and which is fed and hosts, the other choice refused, no
#| code, no hotspot, the gadget and the wait on the unit's own cable address (another unit's on its
#| own, none refused), that address looked for until it comes and the cable failed after ten
#| seconds without it, the joiner's port the host, its lease and the host as the lease's other end
#| (learned at each join, another unit's too, desk mode's address over it), its wait for the host's
#| Host with no limit until the cable comes out, no hotspot to lose, the cable out at either end
#| the link lost at the next tick and never asked over Wi-Fi, each failure); and `src/wifi.c`'s
#| supplicant on its way back after a drop (joining, or scanning while it hears a network it holds
#| and has not turned off; never away from them, never with the network turned off for a wrong
#| key), which a game's start waits for with Sync on

check-link: build-native/link-check
	@./build-native/link-check

build-native/link-check: tools/link-check.c src/zypernet/launcher/link.c src/zypernet/launcher/link.h \
                         src/ownnet_code.c src/ownnet.h src/hotspot.h src/wifi.c src/wifi.h src/wifinow.c \
                         src/wifinow.h src/spawnread.c src/spawn.c src/spawn.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/link-check.c src/zypernet/launcher/link.c src/ownnet_code.c src/wifi.c src/wifinow.c \
	      src/spawnread.c src/spawn.c
