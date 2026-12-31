CHECKS += check-pmdrop
#| a port's zip in Roms/Ports installs by itself (`res/portmaster/pm-drop.py`), with a stand-in for
#| PortMaster's installer: a port in, on the second card too; one that is there, or a file of it, never
#| written over; one packed inside `ports/` put where it belongs; a zip that is no port, one with no room, one with no PortMaster yet, each said once; an
#| installer that ends in an error, or with 0 and no port, leaves nothing; a power cut halfway, whose
#| half port goes, the player's own files kept, and starts again

check-pmdrop:
	@python3 -I tools/pmdrop-check.py
