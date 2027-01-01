CHECKS += check-video-pages
#@ slots: 1
#| MP4's video pages walked on the real launcher (DESIGN.md 11.93): desk mode's dummy window on a card of
#| videos against check-pico8-mp4's stand-in daemon: a show of two seasons and Specials is one card, A opens
#| its page, R1 and L1 turn its seasons, A plays an episode, named by the library in the player, R1 there
#| goes from a season's last episode to the next season's first, and B is the page where the player got to

check-video-pages: native
	@python3 tools/video-pages-check.py
