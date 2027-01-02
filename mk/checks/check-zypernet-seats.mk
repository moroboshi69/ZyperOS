CHECKS += check-zypernet-seats
#| the launcher's side of ZyperNet for a browser in the game that runs, and who plays player 2
#| (`seats.c`, `browser.c`, `ways.c` and `session.c` in `src/zypernet/launcher`), on fakes for every process, protocol
#| line and way, with ZyperNet's end of its line a real socket: a browser offered on the NES's core (`fceumm`), with its buttons (0x01FD) and two players,
#| and on the Super Nintendo's three (`snes9x2010`,
#| `snes9x_beehive`, `snes9x`), with its buttons (0x0FFF), on every core of a shelf in `config/systems.cfg` that has one of them, on no other core,
#| and only on a device that has it; the cable when a computer is on it, else the Wi-Fi
#| network the handheld has joined, else the hotspot when an adapter is in; the page's address on
#| each link, by number and with the port that ZyperNet says, and none before it serves the page; Diatom's GUEST answer read by its
#| pairs; an ID for each session, the same in Diatom's lines, in ZyperNet's start and in the question
#| about the guests, and nothing of another session taken: an older start's answer, a program whose
#| first line is not this session's, and no session at all without random bytes; on the hotspot `SETGUEST on=1 buttons=0x01FD players=2`, the theme file and the
#| hotspot, and ZyperNet (`--open`) only once the hotspot is up; on the cable the link,
#| zyperos.local (asked again while it would not start) and ZyperNet on the device's own cable
#| address (the Brick's 10.55.0.2 as well as the Pixel 2's 10.42.0.1; none is no start), at once when
#| that address is there and else once it is, the cable looked at in every tick meanwhile and the
#| page waiting with the cable's line, never the hotspot's start (started before the address, it
#| could not bind it), one start, and none after a stop or the game's end that came first, one that
#| will not start then said once over the game; a refusal starts nothing
#| and leaves no link to close, and no answer in time is told `on=0` too; the stop in the reverse
#| order after any end of a game (ZyperNet's SIGTERM, SIGKILL a second later if it stays, `on=0`, the
#| share's file, then zyperos.local and the hotspot or the cable's link), a second stop doing
#| nothing; the game's end saying nothing (no notice and nothing to Diatom from a tick after it,
#| nor when the share goes or ZyperNet ends with 0); a notice as each guest's bit comes and goes, and
#| none for a bit past the system's players; a failure the tick meets (ZyperNet or the hotspot gone)
#| said once and stopping only what stops at once; the theme file again on a theme change; on the
#| network zyperos.local on its address and ZyperNet there with a door, no hotspot and no cable,
#| the stop leaving the Wi-Fi as it is; the key in the code and the PIN beside it, the same after a
#| stop and a start (`--again` and the door's line, which a start that cannot be given it fails on),
#| never on the hotspot, gone with the game and new in the next; the count of wrong PINs kept
#| through a stop and a start, the last one too, and at five no PIN on the page, the code as it was,
#| and a new PIN at the next start; back from the hotspot, ZyperNet once the address comes, looked
#| at four times a second, and the failure after 30 s; the address gone or another one a failure
#| said once; the hotspot instead where it was chosen on that network, and the way last started on
#| each network kept, newest first, 8 at most; the same ways for two handhelds, with no name and no
#| computer on the cable, and the other one's cable that comes out an end; Take Turns offered on exactly its list of systems by tag (NES, SNES, Genesis, Master
#| System, SG-1000, TurboGrafx-16, Atari 2600/5200/7800, ColecoVision, Neo Geo, Arcade, MAME, PS1,
#| Saturn, Sega CD, 32X, 3DO, Neo Geo CD, MSX2, Vectrex, TIC-80), every system in
#| `config/systems.cfg` in that list or in the one it is not offered on; `SETSAME` and its `SAME`
#| answer, an old answer read away first, a refusal and no answer said (and told off); the phone
#| wins: `SETSAME on=0` before `SETGUEST on=1`, Take Turns refused with nothing sent while
#| the phone is on, not back after its stop; off at the game's end; and what is said over the game
#| as it goes on after the menu (the row's words at each change, Take Turns over Off when the
#| phone took it, the notice while the phone waits); and the controller on the USB port as player
#| 2: `SETUSB2` and its `USB2` answer by the same rules, taken with none plugged in too, Take
#| Turns and it taking port 1 from each other, `SETUSB2 on=0` before the phone's start, a
#| controller pulled out and plugged in again said over the game once each and only while it is
#| the choice, off at the game's end, and no RUN key while a pad's default is player 1; and "A friend can play" for Fetch alone, by
#| its file's name and then its cartridge's, so no other game's start reads its file, and only on a
#| core and a device where Multiplayer offers Phone or Computer

check-zypernet-seats: build-native/zn-seats-check
	@./build-native/zn-seats-check

ZN_SEATS := $(addprefix src/zypernet/launcher/,seats.c browser.c ways.c near.c session.c) src/captive.c src/spawn.c
build-native/zn-seats-check: tools/zypernet/seats-check.c $(ZN_SEATS) $(wildcard src/zypernet/launcher/*.h) \
                             src/hotspot.h src/webtheme.h src/zypernet/gameshare.h src/zypernet/door.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
	      -o $@ $< $(ZN_SEATS)
