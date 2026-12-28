CHECKS += check-wifi-now
#| Wi-Fi as each frame asks for it (`src/wifinow.c`), against a stand-in script, socket and wpa_cli:
#| a turn is on its way from the press until the script has ended, on by the supplicant's socket,
#| and a failure told once, over a new launcher too: a script that fails, one that is killed, the
#| adapter pulled in the middle, an Off that is killed; one that hangs stays on its way and never
#| ends by the time; the boot's own start and another's seen by the lock, the hotspot's radio not
#| taken for Wi-Fi; two that ask at once wait for one another, and an On during an Off comes after
#| it; a system whose script writes no word; and the look: no call waits for wpa_cli, an answer to a
#| question asked before Sync's at a game's start is none to it (a drop in the shelf's two seconds),
#| nor one from an hour ago; the state, the network, the address and the signal together, off at
#| once with no supplicant, an answer that was waited for kept over an older question's, one that
#| never answers ended; whether a drop comes back, asked with nothing waited for (on Linux, where
#| `src/wifi.c` has it), and a game's start while Wi-Fi is being turned on, which waits

check-wifi-now: build-native/wifinow-check
	@./build-native/wifinow-check

build-native/wifinow-check: tools/wifinow-check.c src/wifinow.c src/wifinow.h src/wifi.c src/wifi.h src/spawnread.c \
                            src/spawnread.h src/spawn.c src/spawn.h $(I18N_SRC) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -Dclock_gettime=held_clock -O1 -g \
	      -o $@ tools/wifinow-check.c src/wifinow.c src/wifi.c src/spawnread.c src/spawn.c $(I18N_SRC)
