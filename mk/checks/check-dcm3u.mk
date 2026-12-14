CHECKS += check-dcm3u
#| a multi-disc Dreamcast game on the standalone Flycast, which opens no `.m3u`: on the real host
#| launcher with the shelf's Core on Flycast's script, A on an `.m3u` laid out as Beehive and
#| ZyperOS Installer lay one out (on the shelf, its discs in a hidden folder beside it) writes the
#| request with its first disc as the game, its "#" lines and "|label" left out; an `.m3u` naming
#| no disc, or another `.m3u`, writes none, and says why (builds the host launcher)

.PHONY: check-dcm3u
check-dcm3u: native
	@python3 tools/dcm3u-check.py
