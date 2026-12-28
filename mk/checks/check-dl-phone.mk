CHECKS += check-dl-phone
#@ slots: 1
#@ handhelds
#| MENU > Downloads online through a phone's USB tethering (`--phone-online`), the real launcher
#| headless as each handheld on a card of music alone, against an LRCLIB of the check's own: A on
#| Download asks once about the phone's data, with Not Now nothing is asked of the server and the
#| page stays as it was, with Download the run goes to its end, and with no phone it asks nothing;
#| a game's Get What's Missing asks too, and Not Now starts nothing (passed over on a machine with no
#| network; needs SDL2)

check-dl-phone: native
	@python3 tools/dl-phone-check.py
