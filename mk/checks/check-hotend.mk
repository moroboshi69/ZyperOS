CHECKS += check-hotend
#| the hotspot's end (`src/hotend.c`), a program beside the launcher, against stand-ins for hostapd,
#| udhcpd and Wi-Fi's script: the servers end, then the radio goes off where it has an off, then
#| Wi-Fi comes back where it was on, in that order, while every frame says it is turning on; a press
#| on the switch meanwhile comes after it; the supplicant's own stop is waited for first; a hostapd
#| that does not go is killed, and a number that is another program's by now left alone; the
#| launcher gone right after, and the next one, which finds the end at work and keeps a press for
#| after it, also one made before it started and with that end over by then, once; Wi-Fi that does not come back told as any turn's failure

check-hotend: build-native/hotend-check
	@./build-native/hotend-check

build-native/hotend-check: tools/hotend-check.c src/hotend.c src/hotend.h src/wifinow.c src/wifinow.h src/wifi.c \
                           src/wifi.h src/spawnread.c src/spawnread.h src/spawn.c src/spawn.h $(I18N_SRC) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/hotend-check.c src/hotend.c src/wifinow.c src/wifi.c src/spawnread.c src/spawn.c $(I18N_SRC)
