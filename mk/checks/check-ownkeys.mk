CHECKS += check-ownkeys
#| POWER, MENU, the volume keys and the joypad are the handheld's own, whatever is plugged in
#| (`src/device/evown.h`): the launcher's, Diatom's, portkeys's, zyhome's and plastron's own searches
#| for them, cut out of their sources, over a keyboard and two pads that send POWER and are listed
#| first, then last; and `src/device/outdev.c` reading those: a plug, an unplug with a button held,
#| a flush, and the menu over a port; Diatom's reading of them for a game (`diatom/port/usbpad.c`: a tap
#| between two polls, the sticks as sticks, a pad that comes during a game or goes with a button held);
#| and portkeys's over a port (`tools/pkusb.h`): a pad's button the joypad's own code for it, one both
#| hold down once and up with the last, its guide MENU, a keyboard left to the port but for its volume
#| keys, all of it let go of for the launcher's menu and where there is no copy of the joypad,
#| nothing pressed in that menu or held as it closes heard by the port, a pad another program held taken
#| later, and on a handheld with no sticks the copy's own sticks for a pad that was there before the port,
#| whose node the port is not to find

check-ownkeys:
	@python3 tools/ownkeys-check.py
