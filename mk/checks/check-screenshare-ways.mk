CHECKS += check-screenshare-ways
#| no sign on the screen, no share (`src/shareview_screen.h`, `screenshare_leave`): every place in the
#| source where the launcher leaves the screen or the screen goes dark ends a share by that one
#| function: a restart or a power-off asked of launch.sh, the panel's light turned off, a port, the
#| card handed to a computer, a lid that shuts where one is watched, a capture that hangs and is given up. A new such place, a new file
#| that starts programs, or a share ended past that function fails until it is in the check's lists.
#| And the sign over a game: Diatom's pill and the launcher's, up while somebody watches, the top
#| bar's mark off only while the display itself says that the pill is up, the share ended where the
#| display refuses the pill, and no handheld with the
#| senders whose Diatom port or whose launcher's platform layer has no layer for it, or that has no capture;
#| and a share found where Share Screen was never set up ends too. And a recording that makes
#| way for a share is stopped as a hold stops it, with no step that throws it away. And Wi-Fi off on Quick Settings' tile
#| asks while somebody watches. And whether Immich's
#| backup waits for who watches is asked at each pass of the launcher's screens and of a game. Then the check against
#| itself: each way's call taken out, and a planted light turned off by a variable, a new restart,
#| a program started by system(), popen() or spawn.c's helper, a way out in a header, a share ended
#| past the function, a recording thrown away, each part of the sign gone, and each look at the backup gone, each in a copy of the source, and each must
#| come out red

check-screenshare-ways:
	@python3 tools/screenshare-ways-check.py
	@python3 tools/screenshare-ways-check.py --prove
