CHECKS += check-pmzips
#| a port's zip in Roms/Ports goes to PortMaster's own autoinstall as PortMaster starts
#| (`res/portmaster/pm-zips.py`, launch.sh's pm_zips), by a rename; every other zip stays as it was: one
#| cut short, a game's data, a port one folder too deep, one with a path out of its folder, one of a port
#| that is there already on either card, PortMaster's own and its runtimes', one whose name is taken; what
#| cannot be done is left undone with no word, and with no zip there Python is not started

check-pmzips:
	@python3 -I tools/pmzips-check.py
