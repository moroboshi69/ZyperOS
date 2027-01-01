CHECKS += check-screenshare-tv
#@ handhelds
#| with no `zycast` on the card there is nothing of a TV in Share Screen: one
#| line of the source, `DEV_SHARE_TV` (`src/device/build.h`), decides whether the images with `zystream` have it.
#| One function says whether a TV can be shared to (`screenshare_tv_here`,
#| `src/shareview_screen.c`), and every call of the TV's functions and every word of a TV's is behind
#| it: no row in a menu, no pop-up, no search on the network, no quiet speaker, and no look at the
#| TV's file by the launcher, Diatom or portkeys. No handheld has `zycast` past that line, each
#| written list says what the line says, and no script puts it on a card but by the helpers; `tools/release.sh`
#| makes no final release with the line on before a real TV has shown the picture (`--release`). Then the check
#| against itself: each of those faults planted in a copy of the source, and each must come out red

check-screenshare-tv:
	@python3 tools/screenshare-tv-check.py
	@python3 tools/screenshare-tv-check.py --prove
