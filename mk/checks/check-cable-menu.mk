CHECKS += check-cable-menu
#@ slots: 1
#| a computer plugged in on the home, with MENU open, over Game Details, on a full page and with Quick
#| Settings up is told of once, on a toast (src/usbdrive_screen.h, usb_computer_say): what was up stays
#| with its cursor, nothing opens, and the handheld only charges. The real launcher in desk mode's
#| dummy window with check-xferopen's stand-in cable

check-cable-menu: native
	@python3 tools/cable-menu-check.py
