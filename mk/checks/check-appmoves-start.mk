CHECKS += check-appmoves-start
#@ slots: 1
#| what an app said it moved is followed by the launcher's next start (src/shelfbuild.c's
#| moves_ready): the real launcher in desk mode's dummy window on scratch cards, with the list an
#| app's keeper would have written (tools/appmoves-start-check.py). A renamed folder's songs are at
#| their new place in the playlist by the time the home is drawn; 150 songs renamed one by one, more
#| than one part of a go, follow behind the home, and a loose song that waited for that is then in
#| Singles; 4096 moves, the most of a list, are said in 64 parts behind the home, one a pass, with the
#| times in the log; a list with no end changes nothing and is taken away; a pair on the second card is
#| followed with that card mounted and says nothing with none in; the folder picker and the in-game
#| menu, the launcher over a running app, leave the list byte for byte
.PHONY: check-appmoves-start
check-appmoves-start: native
	@python3 tools/appmoves-start-check.py
