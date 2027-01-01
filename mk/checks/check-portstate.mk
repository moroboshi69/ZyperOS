#@ skips: mac linux
CHECKS += check-portstate
#| a port's save states from outside the port (`tools/portstate.c`): the image carries it in
#| `/usr/lib/zyperos` where it has the SDL2 for it (`mk/cross.mk`, plastron's `package/zyperos`); on
#| Linux it and its check's two sides (`tools/portstate-check.c`) build with every warning an error,
#| it ends with its script's exit status, and as root (`sudo -n` where it may), in a process number
#| space of its own, its socket says `no notlisted` to `can` and `save` for a script on no list and
#| leaves no state, reads the two numbers a `save` may carry after a tab and says `no failed` to ones that are
#| none, `none` to `why`, `no gl` to `can` for a listed port with gl32's server in its tree, `back` to `goon` with nothing let go, `no failed` to an unknown
#| word, a port that cannot take its devices back after a save starts again (`lost CODE`, then
#| `back`, and `why` says `started CODE`), a game that runs in its own folder below the port
#| scripts' can be saved and one in any wider folder, in the system's or elsewhere cannot, nor one
#| whose folder a second start script names, a cut load of another port gives this one no folder and
#| its copy is never emptied while it waits, a state with files outside the port's folder leaves no
#| copy, a port's log (`tee`) is open to append while CRIU writes the images and as it was after, a load
#| writes no file anew that is as in the state, and TERM ends the script with it (it says what it skipped on a Mac or without the right; the
#| saves and loads themselves run in the Simulator VM)

check-portstate:
	@sh tools/portstate-check.sh
